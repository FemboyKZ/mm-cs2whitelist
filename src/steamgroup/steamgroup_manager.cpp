#include "steamgroup_manager.h"
#include "utils/http_client.h"
#include "utils/json_doc.h"
#include "utils/log.h"
#include "utils/utils.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <utility>

SteamGroupManager g_SteamGroupManager;

// Reject absurd response bodies before parsing.
static constexpr size_t kMaxBodySize = 4u * 1024u * 1024u;

// Shortest gap between two fetch cycles when the previous one failed.
static constexpr float kRefetchCooldown = 60.0f;

static int ExtractIntTag(const std::string &body, const char *open, const char *close)
{
	size_t pos = body.find(open);
	if (pos == std::string::npos)
	{
		return 0;
	}
	pos += strlen(open);
	size_t end = body.find(close, pos);
	if (end == std::string::npos)
	{
		return 0;
	}
	char *endptr = nullptr;
	long val = std::strtol(body.c_str() + pos, &endptr, 10);
	if (endptr == body.c_str() + pos)
	{
		return 0;
	}
	return static_cast<int>(val);
}

void SteamGroupManager::Init(const SteamGroupsCfg &cfg)
{
	m_cfg = cfg;

	if (!m_cfg.enabled)
	{
		return;
	}
	MMU_LOG_INFO("SteamGroup: initialized (method=%s).\n", m_cfg.method == SteamGroupMethod::API ? "api" : "xml");
	if (m_cfg.method == SteamGroupMethod::API && m_cfg.steamApiKey.empty())
	{
		MMU_LOG_WARN("SteamGroup: Mode is \"api\" but SteamApiKey is empty, group members are not let in.\n");
	}
}

void SteamGroupManager::Shutdown()
{
	CancelXmlFetches();
	m_pendingXml.clear();
	m_pendingApi.clear();
	m_memberSets.clear();
	m_apiMembers.clear();
	m_effectiveGroupIds.clear();
	m_onAnswer = nullptr;
}

void SteamGroupManager::FetchGroups(const std::vector<uint64_t> &fileGroupIds)
{
	std::vector<uint64_t> groupIds;
	std::unordered_set<uint64_t> seen;
	if (m_cfg.enabled)
	{
		for (const std::vector<uint64_t> *source : {&std::as_const(m_cfg.groupIds), &fileGroupIds})
		{
			for (uint64_t gid : *source)
			{
				if (seen.insert(gid).second)
				{
					groupIds.push_back(gid);
				}
			}
		}
	}

	const bool xml = m_cfg.method == SteamGroupMethod::XML;
	// Which group a remembered yes was for is not kept, so any change drops them all.
	if (xml || groupIds != m_effectiveGroupIds)
	{
		m_apiMembers.clear();
	}
	m_effectiveGroupIds = std::move(groupIds);

	// A group no longer asked for loses its list.
	std::erase_if(m_memberSets, [&](const auto &group) { return !xml || !seen.count(group.first); });

	CancelXmlFetches();
	if (m_effectiveGroupIds.empty())
	{
		return;
	}
	if (!xml)
	{
		MMU_LOG_INFO("SteamGroup: effective group IDs loaded (%d), method=api.\n", (int)m_effectiveGroupIds.size());
		return;
	}
	StartXmlFetches();
}

void SteamGroupManager::CancelXmlFetches()
{
	m_generation++;
	m_xmlInFlight = 0;
	m_fetching.clear();
	m_fetchedGroups.clear();
	m_expectedCounts.clear();
	m_fetchFailed = false;
}

void SteamGroupManager::StartXmlFetches()
{
	CancelXmlFetches();
	m_lastFetchStart = std::chrono::steady_clock::now();

	for (uint64_t gid : m_effectiveGroupIds)
	{
		StartXmlFetch(gid, 1);
	}
}

void SteamGroupManager::StartXmlFetch(uint64_t groupId, int page)
{
	char url[300];
	if (page <= 1)
	{
		snprintf(url, sizeof(url), "https://steamcommunity.com/gid/%llu/memberslistxml/?xml=1", (unsigned long long)groupId);
	}
	else
	{
		snprintf(url, sizeof(url), "https://steamcommunity.com/gid/%llu/memberslistxml/?xml=1&p=%d", (unsigned long long)groupId, page);
	}

	m_xmlInFlight++;
	const uint32_t gen = m_generation;
	mmu::http::Get(url,
				   [this, gen, groupId, page](bool ok, std::string body)
				   {
					   mmu::http::QueueMainThread(
						   [this, gen, groupId, page, ok, body = std::move(body)]()
						   {
							   if (gen != m_generation)
							   {
								   return;
							   }
							   OnXmlResponse(groupId, page, ok, body);
						   });
				   });

	MMU_LOG_INFO("SteamGroup: fetching group %llu page %d...\n", (unsigned long long)groupId, page);
}

void SteamGroupManager::StartApiFetch(int slot, uint64_t xuid)
{
	const std::string url =
		"https://api.steampowered.com/ISteamUser/GetUserGroupList/v1/?key=" + m_cfg.steamApiKey + "&steamid=" + std::to_string(xuid);

	m_pendingApi[slot] = {xuid, std::chrono::steady_clock::now()};

	mmu::http::Get(url, [this, slot, xuid](bool ok, std::string body)
				   { mmu::http::QueueMainThread([this, slot, xuid, ok, body = std::move(body)]() { OnApiResponse(slot, xuid, ok, body); }); });

	MMU_LOG_INFO("SteamGroup: API check started for slot=%d xuid=%llu\n", slot, (unsigned long long)xuid);
}

GroupAnswer SteamGroupManager::CheckPlayer(int slot, uint64_t xuid)
{
	if (m_effectiveGroupIds.empty())
	{
		return GroupAnswer::NotMember;
	}

	if (m_cfg.method == SteamGroupMethod::API)
	{
		if (m_cfg.steamApiKey.empty())
		{
			return GroupAnswer::Unknown;
		}
		if (!m_pendingApi.count(slot))
		{
			StartApiFetch(slot, xuid);
		}
		return GroupAnswer::Pending;
	}

	// Nothing else retries a failed cycle, so a joining player drives it, at most once per cooldown.
	const bool retryFailed =
		m_fetchFailed && m_xmlInFlight == 0
		&& std::chrono::duration<float>(std::chrono::steady_clock::now() - m_lastFetchStart) >= std::chrono::duration<float>(kRefetchCooldown);

	if (AllGroupsFetched() && !retryFailed)
	{
		return XmlAnswer(xuid);
	}
	if (m_xmlInFlight == 0)
	{
		MMU_LOG_INFO("SteamGroup: slot=%d triggered deferred XML fetch.\n", slot);
		StartXmlFetches();
	}
	m_pendingXml[slot] = {xuid, std::chrono::steady_clock::now()};
	return GroupAnswer::Pending;
}

void SteamGroupManager::OnXmlResponse(uint64_t groupId, int page, bool ok, const std::string &body)
{
	m_xmlInFlight--;

	if (ok && !body.empty() && body.size() < kMaxBodySize)
	{
		ParseXmlBody(groupId, page, body);
		return;
	}

	MMU_LOG_WARN("SteamGroup: XML fetch failed for group %llu p%d\n", (unsigned long long)groupId, page);
	FailXmlGroup(groupId);
}

void SteamGroupManager::OnApiResponse(int slot, uint64_t xuid, bool ok, const std::string &body)
{
	// Timed out, disconnected, or the slot was reused: drop the late answer.
	auto it = m_pendingApi.find(slot);
	if (it == m_pendingApi.end() || it->second.xuid != xuid)
	{
		return;
	}
	m_pendingApi.erase(it);

	GroupAnswer answer = ok && body.size() < kMaxBodySize ? ParseApiResponse(body) : GroupAnswer::Unknown;
	MMU_LOG_INFO("SteamGroup: API response for slot=%d xuid=%llu: %s (body_len=%u)\n", slot, (unsigned long long)xuid,
				 answer == GroupAnswer::Member      ? "IN GROUP"
				 : answer == GroupAnswer::NotMember ? "NOT IN GROUP"
													: "NO ANSWER",
				 (unsigned)body.size());
	if (answer == GroupAnswer::Member)
	{
		m_apiMembers.insert(xuid);
	}
	else if (answer == GroupAnswer::NotMember)
	{
		m_apiMembers.erase(xuid);
	}
	else if (IsKnownMember(xuid))
	{
		answer = GroupAnswer::Member;
	}
	Answer(slot, xuid, answer);
}

void SteamGroupManager::ParseXmlBody(uint64_t groupId, int page, const std::string &body)
{
	// First page: read expected member count
	if (page == 1)
	{
		int total = ExtractIntTag(body, "<memberCount>", "</memberCount>");
		m_expectedCounts[groupId] = total;
		MMU_LOG_INFO("SteamGroup: group %llu has %d members.\n", (unsigned long long)groupId, total);
	}

	// Parse <members> block
	const size_t membersStart = body.find("<members>");
	const size_t membersEnd = body.find("</members>", membersStart);
	if (membersStart == std::string::npos || membersEnd == std::string::npos)
	{
		// Steam sends the block even for a page past the end, so its absence means the reply was not the member list.
		MMU_LOG_WARN("SteamGroup: the reply for group %llu p%d has no member list, check the group ID.\n", (unsigned long long)groupId, page);
		FailXmlGroup(groupId);
		return;
	}

	static const char *kOpen = "<steamID64>";
	static const char *kClose = "</steamID64>";
	static const size_t kOpenLen = 11;  // strlen("<steamID64>")
	static const size_t kCloseLen = 12; // strlen("</steamID64>")

	auto &members = m_fetching[groupId];
	int count = 0;
	const size_t sizeBefore = members.size();
	size_t pos = membersStart;
	while (true)
	{
		size_t tagStart = body.find(kOpen, pos);
		if (tagStart == std::string::npos || tagStart >= membersEnd)
		{
			break;
		}
		tagStart += kOpenLen;
		size_t tagEnd = body.find(kClose, tagStart);
		if (tagEnd == std::string::npos || tagEnd >= membersEnd)
		{
			break;
		}

		const std::string idStr = body.substr(tagStart, tagEnd - tagStart);
		uint64_t id = std::strtoull(idStr.c_str(), nullptr, 10);
		if (id != 0)
		{
			members.insert(id);
			++count;
		}

		pos = tagEnd + kCloseLen;
	}

	MMU_LOG_INFO("SteamGroup: group %llu p%d: +%d members (%d total in set)\n", (unsigned long long)groupId, page, count, (int)members.size());

	const int expected = m_expectedCounts.count(groupId) ? m_expectedCounts.at(groupId) : 0;
	// Steam answers a page past the end with an empty member list, and memberCount can exceed the IDs it lists
	// (members leaving between pages), so a page that adds nobody ends the fetch instead of paging forever.
	if (expected > 0 && static_cast<int>(members.size()) < expected && members.size() > sizeBefore)
	{
		StartXmlFetch(groupId, page + 1);
		return;
	}
	MMU_LOG_INFO("SteamGroup: group %llu complete (%d members).\n", (unsigned long long)groupId, static_cast<int>(members.size()));
	m_memberSets[groupId] = std::move(members);
	FinishXmlGroup(groupId);
}

void SteamGroupManager::FailXmlGroup(uint64_t groupId)
{
	// Marked done so pending players aren't stuck forever, but flagged so the next joiner can retry the cycle.
	m_fetchFailed = true;
	auto partial = m_fetching.find(groupId);
	if (partial != m_fetching.end())
	{
		// No-op when there is an older list.
		m_memberSets.try_emplace(groupId, std::move(partial->second));
	}
	FinishXmlGroup(groupId);
}

void SteamGroupManager::FinishXmlGroup(uint64_t groupId)
{
	m_fetching.erase(groupId);
	m_fetchedGroups.insert(groupId);
	if (!AllGroupsFetched())
	{
		return;
	}
	// Swapped out first, a kick runs ClientDisconnect synchronously, which erases from m_pendingXml.
	std::unordered_map<int, PendingPlayer> pending;
	pending.swap(m_pendingXml);
	for (const auto &[slot, player] : pending)
	{
		Answer(slot, player.xuid, XmlAnswer(player.xuid));
	}
}

GroupAnswer SteamGroupManager::ParseApiResponse(const std::string &body) const
{
	// Response: {"response":{"success":true,"groups":[{"gid":"42850207"},...]}}
	const nlohmann::json doc = nlohmann::json::parse(body, nullptr, false);
	const nlohmann::json *response = mmu::json::Field(doc, "response");
	// "success":false is Steam saying it could not tell, not that the player is in no group.
	if (!response || !mmu::json::BoolField(*response, "success", false))
	{
		return GroupAnswer::Unknown;
	}
	const nlohmann::json *groups = mmu::json::Field(*response, "groups");
	if (groups && groups->is_array())
	{
		for (const nlohmann::json &group : *groups)
		{
			const uint64_t gid = ParseGroupId(mmu::json::ScalarField(group, "gid"));
			if (gid != 0 && std::find(m_effectiveGroupIds.begin(), m_effectiveGroupIds.end(), gid) != m_effectiveGroupIds.end())
			{
				return GroupAnswer::Member;
			}
		}
	}
	return GroupAnswer::NotMember;
}

bool SteamGroupManager::IsKnownMember(uint64_t xuid) const
{
	return m_apiMembers.count(xuid)
		   || std::any_of(m_memberSets.begin(), m_memberSets.end(), [xuid](const auto &group) { return group.second.count(xuid) > 0; });
}

bool SteamGroupManager::AllGroupsFetched() const
{
	return !m_effectiveGroupIds.empty()
		   && std::all_of(m_effectiveGroupIds.begin(), m_effectiveGroupIds.end(), [this](uint64_t gid) { return m_fetchedGroups.count(gid) > 0; });
}

GroupAnswer SteamGroupManager::XmlAnswer(uint64_t xuid) const
{
	if (IsKnownMember(xuid))
	{
		return GroupAnswer::Member;
	}
	return m_fetchFailed ? GroupAnswer::Unknown : GroupAnswer::NotMember;
}

void SteamGroupManager::Answer(int slot, uint64_t xuid, GroupAnswer answer)
{
	if (answer == GroupAnswer::Member)
	{
		MMU_LOG_INFO("SteamGroup: slot %d allowed via group membership.\n", slot);
	}
	if (m_onAnswer)
	{
		m_onAnswer(slot, xuid, answer);
	}
}

void SteamGroupManager::ExpirePending(std::unordered_map<int, PendingPlayer> &pending, bool obsolete)
{
	const auto now = std::chrono::steady_clock::now();
	const auto timeout = std::chrono::duration<float>(m_cfg.timeout);

	// Collected first, a kick erases from `pending`.
	std::vector<std::pair<int, uint64_t>> expired;
	for (const auto &[slot, player] : pending)
	{
		if (obsolete || now - player.startTime >= timeout)
		{
			expired.emplace_back(slot, player.xuid);
		}
	}
	for (const auto &[slot, xuid] : expired)
	{
		pending.erase(slot);
		if (!obsolete)
		{
			MMU_LOG_WARN("SteamGroup: slot %d timed out waiting for Steam.\n", slot);
		}
		Answer(slot, xuid, IsKnownMember(xuid) ? GroupAnswer::Member : GroupAnswer::Unknown);
	}
}

void SteamGroupManager::OnGameFrame()
{
	const bool none = m_effectiveGroupIds.empty();
	ExpirePending(m_pendingXml, none || m_cfg.method != SteamGroupMethod::XML);
	ExpirePending(m_pendingApi, none || m_cfg.method != SteamGroupMethod::API);
}

void SteamGroupManager::OnPlayerDisconnect(int slot)
{
	m_pendingXml.erase(slot);
	m_pendingApi.erase(slot);
}

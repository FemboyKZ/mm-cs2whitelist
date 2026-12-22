#ifndef _INCLUDE_WL_STEAMGROUP_MANAGER_H_
#define _INCLUDE_WL_STEAMGROUP_MANAGER_H_

#include "config/config.h"

#include <chrono>
#include <cstdint>
#include <functional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

enum class GroupAnswer
{
	Member,
	NotMember,
	Unknown, // no usable answer from Steam
	Pending, // goes to the answer handler later
};

// Steam group whitelisting over the shared mmu::http client.
// HTTP callbacks arrive on a background thread and are marshalled to the game thread via mmu::http::QueueMainThread, drained from the GameFrame hook.
class SteamGroupManager
{
public:
	using AnswerHandler = std::function<void(int slot, uint64_t xuid, GroupAnswer answer)>;

	void Init(const SteamGroupsCfg &cfg);
	void Shutdown();

	// Hears Pending answers. It may kick the player.
	void SetAnswerHandler(AnswerHandler handler)
	{
		m_onAnswer = std::move(handler);
	}

	// Call after Init and whenever the file's groups change.
	void FetchGroups(const std::vector<uint64_t> &fileGroupIds);

	// Check whether this player is whitelisted via a Steam group.
	GroupAnswer CheckPlayer(int slot, uint64_t xuid);

	// Timeout/cleanup tick - call once per game frame.
	void OnGameFrame();

	// Cancel any in-progress check for a disconnecting player.
	void OnPlayerDisconnect(int slot);

	bool IsEnabled() const
	{
		return m_cfg.enabled;
	}

	// By what Steam last said.
	bool IsKnownMember(uint64_t xuid) const;

private:
	struct PendingPlayer
	{
		uint64_t xuid;
		std::chrono::steady_clock::time_point startTime;
	};

	// XML member sets: groupId64 -> set of member steamid64s
	// Kept until a fetch replaces it whole, a failed one must not turn every member away.
	std::unordered_map<uint64_t, std::unordered_set<uint64_t>> m_memberSets;
	// Where the cycle in flight collects a group's pages.
	std::unordered_map<uint64_t, std::unordered_set<uint64_t>> m_fetching;
	// Players the API last said yes for, let in on that while it does not answer.
	std::unordered_set<uint64_t> m_apiMembers;
	// Expected total member count per group (read from first XML page)
	std::unordered_map<uint64_t, int> m_expectedCounts;
	// Groups whose XML fetch is complete
	std::unordered_set<uint64_t> m_fetchedGroups;

	// Players waiting for XML data to finish loading: slot -> info
	std::unordered_map<int, PendingPlayer> m_pendingXml;
	// Players waiting for an API response: slot -> info
	std::unordered_map<int, PendingPlayer> m_pendingApi;

	SteamGroupsCfg m_cfg;
	AnswerHandler m_onAnswer;
	// m_cfg.groupIds plus the whitelist file's, empty while groups are disabled.
	std::vector<uint64_t> m_effectiveGroupIds;

	// Bumped so late XML replies of a previous cycle are dropped.
	uint32_t m_generation = 0;
	// XML fetches currently in flight (drives the deferred-fetch trigger).
	int m_xmlInFlight = 0;
	// A group's member set is an older one or incomplete.
	bool m_fetchFailed = false;
	// Start of the last cycle, so retries after a failure are spread out instead of one per joining player.
	std::chrono::steady_clock::time_point m_lastFetchStart;

	void CancelXmlFetches();
	void StartXmlFetches();
	void StartXmlFetch(uint64_t groupId, int page);
	void StartApiFetch(int slot, uint64_t xuid);

	// Main-thread continuations for completed requests.
	void OnXmlResponse(uint64_t groupId, int page, bool ok, const std::string &body);
	void OnApiResponse(int slot, uint64_t xuid, bool ok, const std::string &body);

	void ParseXmlBody(uint64_t groupId, int page, const std::string &body);
	GroupAnswer ParseApiResponse(const std::string &body) const;

	void FailXmlGroup(uint64_t groupId);
	void FinishXmlGroup(uint64_t groupId);
	bool AllGroupsFetched() const;
	GroupAnswer XmlAnswer(uint64_t xuid) const;

	// Everyone when `obsolete`, else those past the timeout.
	void ExpirePending(std::unordered_map<int, PendingPlayer> &pending, bool obsolete);
	void Answer(int slot, uint64_t xuid, GroupAnswer answer);
};

extern SteamGroupManager g_SteamGroupManager;

#endif // _INCLUDE_WL_STEAMGROUP_MANAGER_H_

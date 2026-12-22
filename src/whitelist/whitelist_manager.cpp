#include "whitelist_manager.h"
#include "common.h"
#include "config/convars.h"
#include "db/wl_database.h"
#include "steamgroup/steamgroup_manager.h"
#include "utils/log.h"
#include "utils/steamid.h"
#include "utils/str.h"
#include "utils/utils.h"

#include <algorithm>
#include <filesystem>
#include <fstream>

WLManager g_WLManager;

static constexpr int kListPageSize = 50;

static const char *const kNotSaved = "The whitelist file could not be written.";
static const char *const kDbOffline = "The database is offline. This is written once it is back, and lost if the server restarts before that.";

static std::string GetWhitelistFilePath()
{
	std::string name = cv_filename.Get().Get();
	name = name.substr(name.find_last_of("/\\") + 1);
	if (name.empty() || name == "." || name == "..")
	{
		name = "whitelist.txt";
	}
	return std::string(g_SMAPI->GetBaseDir()) + "/cfg/cs2whitelist/" + name;
}

// A line naming a Steam group, written either as GROUP:<id> or as a bare all-digit ID.
// Returns 0 for anything else.
static uint64_t ParseGroupEntry(const std::string &line)
{
	const bool prefixed = str::ToLower(line.substr(0, 6)) == "group:";
	return ParseGroupId(prefixed ? str::Trim(line.substr(6)) : line);
}

enum class LineKind
{
	Blank,
	Group,
	Entry,
	Invalid,
};

static LineKind ParseLine(const std::string &line, uint64_t &groupId, std::string &entry)
{
	// Some Windows editors lead the file with a UTF-8 byte-order mark.
	std::string text = line.compare(0, 3, "\xEF\xBB\xBF") == 0 ? line.substr(3) : line;
	text = str::Trim(text.substr(0, std::min(text.find_first_of(";#"), text.find("//"))));
	if (text.empty())
	{
		return LineKind::Blank;
	}
	groupId = ParseGroupEntry(text);
	if (groupId != 0)
	{
		return LineKind::Group;
	}
	entry = NormalizeEntry(text.c_str());
	return entry.empty() ? LineKind::Invalid : LineKind::Entry;
}

static bool CloseWritten(std::ofstream &file, const std::string &path)
{
	file.close();
	if (file.fail())
	{
		MMU_LOG_WARN("Could not write whitelist file: %s\n", path.c_str());
		return false;
	}
	return true;
}

// Appended, so the lines already there keep their comments and order.
static bool AppendLine(const std::string &path, const std::string &text)
{
	// A last line without a newline would run into this one.
	bool endsInNewline = true;
	{
		std::ifstream existing(path, std::ios::binary | std::ios::ate);
		if (existing.is_open() && existing.tellg() > 0)
		{
			existing.seekg(-1, std::ios::end);
			endsInNewline = existing.get() == '\n';
		}
	}

	std::ofstream file(path, std::ios::app);
	file << (endsInNewline ? "" : "\n") << text << "\n";
	return CloseWritten(file, path);
}

// Drops the lines holding `groupId`, or `entry` when it is 0.
static bool RemoveLines(const std::string &path, uint64_t groupId, const std::string &entry)
{
	// Binary, so a line keeps the ending it has.
	std::ifstream in(path, std::ios::binary);
	if (!in.is_open())
	{
		return false;
	}

	std::string kept;
	std::string line;
	while (std::getline(in, line))
	{
		uint64_t lineGroup = 0;
		std::string lineEntry;
		const LineKind kind = ParseLine(line, lineGroup, lineEntry);
		const bool removed = groupId != 0 ? (kind == LineKind::Group && lineGroup == groupId) : (kind == LineKind::Entry && lineEntry == entry);
		if (!removed)
		{
			kept += line + "\n";
		}
	}
	// Half read, writing it back would lose the rest.
	if (in.bad())
	{
		return false;
	}
	in.close();

	// In place: a rename over it would swap a symlinked file for a copy, and fails on one mounted into a container.
	std::ofstream out(path, std::ios::binary | std::ios::trunc);
	out << kept;
	return CloseWritten(out, path);
}

bool WLManager::LoadFile()
{
	ClearBlacklistCache();
	ClearWhitelistCache();

	const std::string path = GetWhitelistFilePath();
	if (path != m_path)
	{
		m_path = path;
		m_fileEntries.clear();
		m_fileGroupIds.clear();
		MergeEntries();
	}

	// Linux opens a directory too.
	std::error_code ec;
	std::ifstream file;
	if (std::filesystem::is_regular_file(path, ec))
	{
		file.open(path);
	}

	std::unordered_set<std::string> entries;
	std::vector<uint64_t> groupIds;
	int lineNumber = 0;
	std::string line;
	while (file.is_open() && std::getline(file, line))
	{
		lineNumber++;
		uint64_t groupId = 0;
		std::string entry;
		switch (ParseLine(line, groupId, entry))
		{
			case LineKind::Group:
				if (std::find(groupIds.begin(), groupIds.end(), groupId) == groupIds.end())
				{
					groupIds.push_back(groupId);
				}
				break;
			case LineKind::Entry:
				entries.insert(entry);
				break;
			case LineKind::Invalid:
				MMU_LOG_WARN("Line %d of %s is not a SteamID, an IPv4 address or a group, skipped.\n", lineNumber, path.c_str());
				break;
			case LineKind::Blank:
				break;
		}
	}
	if (!file.is_open() || file.bad())
	{
		MMU_LOG_WARN("Could not read whitelist file: %s (one SteamID, IP or Steam group per line). %d entries stay from its last load.\n",
					 path.c_str(), GetFileEntryCount());
		return false;
	}

	m_fileEntries = std::move(entries);
	m_fileGroupIds = std::move(groupIds);
	MergeEntries();
	MMU_LOG_INFO("Loaded %d entries and %d Steam groups from %s.\n", GetFileEntryCount(), static_cast<int>(m_fileGroupIds.size()), path.c_str());
	return true;
}

void WLManager::MergeEntries()
{
	m_whitelist = m_fileEntries;
	m_whitelist.insert(m_dbEntries.begin(), m_dbEntries.end());
}

bool WLManager::AddEntry(const char *entry, const char **problem)
{
	const std::string text = str::Trim(entry ? entry : "");

	// A group belongs in the file's group list, not the entry set, and its members only match once they are fetched.
	uint64_t groupId = ParseGroupEntry(text);
	if (groupId != 0)
	{
		if (std::find(m_fileGroupIds.begin(), m_fileGroupIds.end(), groupId) != m_fileGroupIds.end())
		{
			return false;
		}
		m_fileGroupIds.push_back(groupId);
		const bool saved = AppendLine(m_path, "GROUP:" + std::to_string(groupId));
		if (problem && !saved)
		{
			*problem = kNotSaved;
		}
		else if (problem && !g_SteamGroupManager.IsEnabled())
		{
			*problem = "Steam groups are disabled in core.cfg, so this group lets nobody in.";
		}
		g_SteamGroupManager.FetchGroups(m_fileGroupIds);
		ClearBlacklistCache();
		return true;
	}

	std::string normalized = NormalizeEntry(text.c_str());
	if (normalized.empty() || !m_whitelist.insert(normalized).second)
	{
		return false;
	}
	if (g_WLDatabase.IsEnabled())
	{
		// Not in the file too, a removal on another server would not reach it there.
		m_dbRemovals.erase(normalized);
		m_dbEntries.insert(normalized);
		m_dbAdds.insert(normalized);
		if (g_WLDatabase.IsConnected())
		{
			SendDbAdd(normalized);
		}
		else if (problem)
		{
			*problem = kDbOffline;
		}
		return true;
	}
	m_fileEntries.insert(normalized);
	if (!AppendLine(m_path, normalized) && problem)
	{
		*problem = kNotSaved;
	}
	return true;
}

bool WLManager::RemoveEntry(const char *entry, const char **problem)
{
	const std::string text = str::Trim(entry ? entry : "");

	uint64_t groupId = ParseGroupEntry(text);
	if (groupId != 0)
	{
		auto removed = std::find(m_fileGroupIds.begin(), m_fileGroupIds.end(), groupId);
		if (removed == m_fileGroupIds.end())
		{
			return false;
		}
		m_fileGroupIds.erase(removed);
		if (!RemoveLines(m_path, groupId, "") && problem)
		{
			*problem = kNotSaved;
		}
		g_SteamGroupManager.FetchGroups(m_fileGroupIds);
		// Otherwise members let in by that group stay let in until the map changes.
		ClearWhitelistCache();
		return true;
	}

	std::string normalized = NormalizeEntry(text.c_str());
	if (normalized.empty() || m_whitelist.erase(normalized) == 0)
	{
		return false;
	}
	const bool saved = m_fileEntries.erase(normalized) == 0 || RemoveLines(m_path, 0, normalized);
	// Or LoadFile would bring it back from the last database load.
	m_dbEntries.erase(normalized);
	m_dbAdds.erase(normalized);
	// Its rows are deleted by a load, which sees how they are written. With no connection, by the next one.
	if (g_WLDatabase.IsEnabled())
	{
		m_dbRemovals.insert(normalized);
	}
	if (g_WLDatabase.IsConnected())
	{
		LoadDbEntries();
	}
	else if (g_WLDatabase.IsEnabled() && problem)
	{
		*problem = kDbOffline;
	}
	if (!saved && problem)
	{
		*problem = kNotSaved;
	}
	// Otherwise a removed player stays let in by the whitelist cache until the map changes.
	ClearWhitelistCache();
	return true;
}

void WLManager::SendDbAdd(const std::string &entry)
{
	g_WLDatabase.AddEntry(entry,
						  [this, entry](bool ok)
						  {
							  if (ok)
							  {
								  m_dbAdds.erase(entry);
								  return;
							  }
							  MMU_LOG_WARN("%s could not be written to the database, tried again at its next load.\n", entry.c_str());
						  });
}

void WLManager::LoadDbEntries(std::function<void(int count)> done)
{
	g_WLDatabase.LoadEntries(
		[this, done](bool ok, const std::unordered_set<std::string> &rows)
		{
			if (ok)
			{
				SetDbEntries(rows);
				MMU_LOG_INFO("Loaded %d entries from the database.\n", static_cast<int>(m_dbEntries.size()));
			}
			else
			{
				MMU_LOG_WARN("The database's entries could not be read, those of the last load stay in place.\n");
			}
			if (done)
			{
				done(ok ? static_cast<int>(m_dbEntries.size()) : -1);
			}
		});
}

void WLManager::SetDbEntries(const std::unordered_set<std::string> &rows)
{
	const std::unordered_set<std::string> before = std::move(m_whitelist);
	m_dbEntries.clear();
	int invalid = 0;
	std::unordered_set<std::string> stillThere;
	for (const std::string &row : rows)
	{
		std::string normalized = NormalizeEntry(row.c_str());
		if (normalized.empty())
		{
			invalid++;
		}
		else if (m_dbRemovals.count(normalized))
		{
			// Kept only until the delete is confirmed, another server may add the row again.
			g_WLDatabase.RemoveEntry(row,
									 [this, normalized](bool ok)
									 {
										 if (ok)
										 {
											 m_dbRemovals.erase(normalized);
											 return;
										 }
										 MMU_LOG_WARN("%s could not be deleted from the database, tried again at its next load.\n",
													  normalized.c_str());
									 });
			stillThere.insert(std::move(normalized));
		}
		else
		{
			m_dbEntries.insert(std::move(normalized));
		}
	}
	m_dbRemovals = std::move(stillThere);
	if (invalid > 0)
	{
		MMU_LOG_WARN("%d rows of the database are not a SteamID or an IPv4 address, skipped.\n", invalid);
	}

	for (const std::string &entry : m_dbAdds)
	{
		if (m_dbEntries.insert(entry).second)
		{
			SendDbAdd(entry);
		}
	}

	// Rebuilt rather than added to, a row deleted from the database has to stop granting access.
	MergeEntries();

	// A player let in by a row that is gone now is still in the whitelist cache.
	if (std::any_of(before.begin(), before.end(), [this](const std::string &entry) { return !m_whitelist.count(entry); }))
	{
		ClearWhitelistCache();
	}
}

bool WLManager::IsPlayerWhitelisted(int slot) const
{
	const mmu::Player *p = g_WLPlayers.Get(slot);
	if (!p)
	{
		return false;
	}

	if (!p->ip.empty() && m_whitelist.count(p->ip))
	{
		return true;
	}

	// Until Steam confirms it, the SteamID is only what the client claimed.
	return p->authenticated && p->steamid64 != 0 && m_whitelist.count(SteamID64ToAuthId(p->steamid64)) > 0;
}

bool WLManager::IsEntryWhitelisted(const char *entry) const
{
	const uint64_t groupId = ParseGroupEntry(str::Trim(entry ? entry : ""));
	if (groupId != 0)
	{
		return std::find(m_fileGroupIds.begin(), m_fileGroupIds.end(), groupId) != m_fileGroupIds.end();
	}
	return m_whitelist.count(NormalizeEntry(entry)) > 0;
}

std::vector<std::string> WLManager::GetSortedEntries() const
{
	std::vector<std::string> lines(m_whitelist.begin(), m_whitelist.end());
	for (uint64_t groupId : m_fileGroupIds)
	{
		lines.push_back("GROUP:" + std::to_string(groupId));
	}
	std::sort(lines.begin(), lines.end());
	return lines;
}

void WLManager::PrintList(int slot, int page) const
{
	const std::vector<std::string> lines = GetSortedEntries();
	const int count = static_cast<int>(lines.size());
	const int pages = std::max(1, (count + kListPageSize - 1) / kListPageSize);
	page = std::clamp(page, 1, pages);
	ReplyToSlotT(slot, "%d entries, page %d of %d, listed in the console:", count, page, pages);
	for (int i = (page - 1) * kListPageSize; i < std::min(count, page * kListPageSize); i++)
	{
		ReplyToSlot(slot, "  %s\n", lines[i].c_str());
	}
}

bool WLManager::IsBlacklisted(uint64_t xuid) const
{
	return xuid != 0 && m_blacklistCache.count(xuid) > 0;
}

void WLManager::AddToBlacklistCache(uint64_t xuid)
{
	if (xuid != 0)
	{
		m_blacklistCache.insert(xuid);
	}
}

void WLManager::ClearBlacklistCache()
{
	m_blacklistCache.clear();
}

bool WLManager::IsWhitelistCached(uint64_t xuid) const
{
	return xuid != 0 && m_whitelistCache.count(xuid) > 0;
}

void WLManager::AddToWhitelistCache(uint64_t xuid)
{
	if (xuid != 0)
	{
		m_whitelistCache.insert(xuid);
	}
}

void WLManager::ClearWhitelistCache()
{
	m_whitelistCache.clear();
}

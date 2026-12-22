#ifndef _INCLUDE_WL_WHITELIST_MANAGER_H_
#define _INCLUDE_WL_WHITELIST_MANAGER_H_

#include <functional>
#include <string>
#include <vector>
#include <unordered_set>
#include <cstdint>

class WLManager
{
public:
	// False when it could not be read, its last read entries then stay.
	bool LoadFile();

	// With the database on, entries go there instead of the file. Groups always go to the file.
	// `problem` gets a phrase to pass on when a change was made but did not fully take.
	bool AddEntry(const char *entry, const char **problem = nullptr);
	bool RemoveEntry(const char *entry, const char **problem = nullptr);

	bool IsPlayerWhitelisted(int slot) const;
	bool IsEntryWhitelisted(const char *entry) const;

	int GetEntryCount() const
	{
		return static_cast<int>(m_whitelist.size());
	}

	// Without the database's, an entry can be in both.
	int GetFileEntryCount() const
	{
		return static_cast<int>(m_fileEntries.size());
	}

	std::string GetFileName() const
	{
		return m_path.substr(m_path.find_last_of('/') + 1);
	}

	// The file's Steam groups too, as GROUP:<id>.
	std::vector<std::string> GetSortedEntries() const;

	// To the slot's console. `page` counts from 1.
	void PrintList(int slot, int page) const;

	// Blacklist cache: tracks xuids rejected this map to skip checking repeatedly on reconnects.
	bool IsBlacklisted(uint64_t xuid) const;
	void AddToBlacklistCache(uint64_t xuid);
	void ClearBlacklistCache();

	int GetBlacklistCacheCount() const
	{
		return static_cast<int>(m_blacklistCache.size());
	}

	// Whitelist cache: tracks xuids let in this map.
	bool IsWhitelistCached(uint64_t xuid) const;
	void AddToWhitelistCache(uint64_t xuid);
	void ClearWhitelistCache();

	int GetWhitelistCacheCount() const
	{
		return static_cast<int>(m_whitelistCache.size());
	}

	// `done` hears how many there are, or -1 when they could not be read and the last load's stay.
	void LoadDbEntries(std::function<void(int count)> done = nullptr);

	// Group IDs found in the whitelist file
	const std::vector<uint64_t> &GetFileGroupIds() const
	{
		return m_fileGroupIds;
	}

private:
	// Normalizes the rows, other tools write them too.
	void SetDbEntries(const std::unordered_set<std::string> &rows);
	void SendDbAdd(const std::string &entry);
	void MergeEntries();

	// The file last loaded, the convar can already name another.
	std::string m_path;

	// Everything that grants access, the file's entries plus whatever the DB merged in.
	std::unordered_set<std::string> m_whitelist;
	// The file's own, kept apart so a database load can replace the database's and leave these.
	std::unordered_set<std::string> m_fileEntries;
	// Rows of the last finished database load, re-applied by LoadFile so a file reload does not drop DB only entries.
	std::unordered_set<std::string> m_dbEntries;
	// Not confirmed by the database yet, sent again after each load.
	std::unordered_set<std::string> m_dbAdds;
	// Entries removed whose rows the database may still hold.
	std::unordered_set<std::string> m_dbRemovals;
	std::unordered_set<uint64_t> m_blacklistCache;
	std::unordered_set<uint64_t> m_whitelistCache;
	std::vector<uint64_t> m_fileGroupIds;
};

extern WLManager g_WLManager;

#endif // _INCLUDE_WL_WHITELIST_MANAGER_H_

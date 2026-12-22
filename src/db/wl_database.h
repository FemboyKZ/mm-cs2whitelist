#ifndef _INCLUDE_WL_DATABASE_H_
#define _INCLUDE_WL_DATABASE_H_

#include "utils/sql.h"
#include "config/config.h"

#include <functional>
#include <string>
#include <unordered_set>

class WLDatabase
{
public:
	static bool DriverLoaded();

	// Acquire sql_mm interface via MetaFactory. Call in AllPluginsLoaded() or later.
	// Returns false if sql_mm is not loaded or database is disabled in config.
	bool Init(const WLConfig &cfg);

	// Async connect. Callback fires on the main thread with success flag.
	void Connect(std::function<void(bool)> callback);

	// Gracefully destroy the connection.
	void Shutdown();

	void Refresh()
	{
		m_conn.Refresh();
	}

	bool IsConnected() const
	{
		return m_conn.IsConnected();
	}

	bool IsEnabled() const
	{
		return m_enabled;
	}

	// Asynchronously read every row. `ok` false means they could not be read, not that there are none.
	void LoadEntries(std::function<void(bool ok, const std::unordered_set<std::string> &rows)> callback);

	// persist an add/remove to the DB.
	void AddEntry(const std::string &authid, std::function<void(bool ok)> done);
	// `row` as LoadEntries gave it, not every row is written the way AddEntry writes one.
	void RemoveEntry(const std::string &row, std::function<void(bool ok)> done);

	// Call every frame to have a failed connect retried.
	void RunFrame(double now)
	{
		m_conn.RunFrame(now);
	}

	// From a successful Init until the first LoadEntries has answered or the connect has failed.
	bool StartupLoadPending() const
	{
		return m_startupLoadPending;
	}

private:
	// Create schema tables if they don't exist.
	void CreateSchema();

	mmu::sql::Connection m_conn;
	mmu::sql::ConnectParams m_params;

	bool m_enabled = false;
	bool m_startupLoadPending = false;
	// Quoted, SQLite takes MySQL's backticks too.
	std::string m_table;
};

extern WLDatabase g_WLDatabase;

#endif // _INCLUDE_WL_DATABASE_H_

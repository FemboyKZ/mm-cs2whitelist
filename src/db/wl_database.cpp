#include "wl_database.h"
#include "utils/log.h"
#include "common.h"

#include "interfaces/sql_mm/sql_mm.h"

#include <ctime>

WLDatabase g_WLDatabase;

bool WLDatabase::DriverLoaded()
{
	return g_SMAPI->MetaFactory(SQLMM_INTERFACE, nullptr, nullptr) != nullptr;
}

bool WLDatabase::Init(const WLConfig &cfg)
{
	if (!cfg.databaseEnabled)
	{
		MMU_LOG_INFO("Database disabled (Database > Enabled is 0 in core.cfg).\n");
		return false;
	}

	if (!m_conn.Init(cfg.database.DbType()))
	{
		return false;
	}
	m_table = "`" + cfg.database.prefix + "_whitelist`";
	m_conn.SetSchemaHook([this] { CreateSchema(); });

	m_params = cfg.database.ToConnectParams(g_SMAPI->GetBaseDir());

	m_enabled = true;
	m_startupLoadPending = true;
	MMU_LOG_INFO("Database initialized (type=%s).\n", m_conn.IsMySQL() ? "mysql" : "sqlite");
	return true;
}

void WLDatabase::Connect(std::function<void(bool)> callback)
{
	if (!m_enabled)
	{
		if (callback)
		{
			callback(false);
		}
		return;
	}
	m_conn.Connect(m_params,
				   [this, callback](bool success)
				   {
					   if (!success)
					   {
						   m_startupLoadPending = false;
					   }
					   if (callback)
					   {
						   callback(success);
					   }
				   });
}

void WLDatabase::Shutdown()
{
	m_conn.Shutdown();
	m_enabled = false;
	m_startupLoadPending = false;
}

void WLDatabase::CreateSchema()
{
	const char *schema = m_conn.IsMySQL() ? "CREATE TABLE IF NOT EXISTS %s ("
											"`id` INT UNSIGNED NOT NULL AUTO_INCREMENT, "
											"`authid` VARCHAR(64) NOT NULL, "
											"`created_at` INT UNSIGNED NOT NULL DEFAULT 0, "
											"`note` VARCHAR(255) DEFAULT NULL, "
											"PRIMARY KEY (`id`), "
											"UNIQUE KEY `uk_authid` (`authid`)"
											") ENGINE=InnoDB DEFAULT CHARSET=utf8mb4"
										  : "CREATE TABLE IF NOT EXISTS %s ("
											"id INTEGER PRIMARY KEY AUTOINCREMENT, "
											"authid TEXT NOT NULL UNIQUE, "
											"created_at INTEGER NOT NULL DEFAULT 0, "
											"note TEXT DEFAULT NULL"
											")";
	// Logged from the query callback, which only fires once the statement actually round-trips.
	m_conn.QueryFmt(
		[](ISQLQuery *result)
		{
			if (result)
			{
				MMU_LOG_INFO("Whitelist schema created/verified.\n");
			}
			else
			{
				MMU_LOG_WARN("Whitelist schema creation failed, table may be missing.\n");
			}
		},
		schema, m_table.c_str());
}

void WLDatabase::LoadEntries(std::function<void(bool ok, const std::unordered_set<std::string> &rows)> callback)
{
	m_conn.QueryFmt(
		[this, callback](ISQLQuery *query)
		{
			m_startupLoadPending = false;

			std::unordered_set<std::string> rows;
			const bool ok = mmu::sql::ForEachRow(query,
												 [&rows](ISQLResult *row)
												 {
													 const char *authid = row->GetString(0);
													 if (authid && authid[0])
													 {
														 rows.insert(authid);
													 }
												 });
			callback(ok, rows);
		},
		"SELECT `authid` FROM %s", m_table.c_str());
}

void WLDatabase::AddEntry(const std::string &authid, std::function<void(bool ok)> done)
{
	m_conn.QueryFmt([done](ISQLQuery *result) { done(result != nullptr); }, "INSERT %s INTO %s (`authid`, `created_at`) VALUES ('%s', %lld)",
					m_conn.IsMySQL() ? "IGNORE" : "OR IGNORE", m_table.c_str(), m_conn.Escape(authid.c_str()).c_str(),
					static_cast<long long>(std::time(nullptr)));
}

void WLDatabase::RemoveEntry(const std::string &row, std::function<void(bool ok)> done)
{
	m_conn.QueryFmt([done](ISQLQuery *result) { done(result != nullptr); }, "DELETE FROM %s WHERE `authid` = '%s'", m_table.c_str(),
					m_conn.Escape(row.c_str()).c_str());
}

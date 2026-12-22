#include "commands.h"
#include "common.h"
#include "cs2whitelist.h"
#include "config/config.h"
#include "config/convars.h"
#include "whitelist/whitelist_manager.h"
#include "db/wl_database.h"
#include "menu/menu.h"
#include "utils/utils.h"
#include "interfaces/cs2admin/ics2admin.h"
#include "utils/command_args.h"
#include "utils/log.h"

// False after replying with what was wrong.
static bool ReadArg(int slot, const std::string &argLine, const char *key, std::string &value)
{
	mmu::Args parsed;
	std::string what;
	const mmu::ArgError error = mmu::ParseArgs(argLine, {{{key}}, key}, parsed, &what);
	if (error == mmu::ArgError::UnknownKey)
	{
		ReplyToSlotT(slot, "Unknown key %s=.", what.c_str());
		return false;
	}
	if (error == mmu::ArgError::OpenQuote)
	{
		ReplyToSlotT(slot, "A quote is left open.");
		return false;
	}
	value = error == mmu::ArgError::None ? parsed.GetOr(key, "") : "";
	return true;
}

static void ReplyUsage(int slot, const char *command)
{
	const std::string prefix = slot < 0 ? "mm_" : std::string(1, g_WLConfig.general.HintPrefix());
	ReplyToSlotT(slot, "Usage: %s <steamid|ip|group>", (prefix + command).c_str());
}

// Bare or as entry=, cs2kz's key=value style. Empty after replying with the usage.
static std::string EntryArg(int slot, const std::string &argLine, const char *command)
{
	std::string entry;
	if (!ReadArg(slot, argLine, "entry", entry) || entry.empty())
	{
		ReplyUsage(slot, command);
		return "";
	}
	return entry;
}

static void CmdStatus(int slot, const std::string &)
{
	ReplyToSlotT(slot, "enabled=%s | entries=%d | wl_cache=%d | bl_cache=%d | file=%s", cv_enable.Get() ? "yes" : "no", g_WLManager.GetEntryCount(),
				 g_WLManager.GetWhitelistCacheCount(), g_WLManager.GetBlacklistCacheCount(), g_WLManager.GetFileName().c_str());
}

static void CmdMenu(int slot, const std::string &)
{
	if (!g_WLMenu.ShowMain(slot))
	{
		CmdStatus(slot, "");
	}
}

static void CmdReload(int slot, const std::string &)
{
	if (!g_ThisPlugin.LoadConfig())
	{
		ReplyToSlotT(slot, "core.cfg could not be read, the current settings stay.");
	}
	const bool loaded = g_ThisPlugin.ReloadFile();
	if (!loaded)
	{
		ReplyToSlotT(slot, "Failed to reload whitelist file (check server log).");
	}
	if (!g_WLDatabase.IsEnabled())
	{
		if (loaded)
		{
			ReplyToSlotT(slot, "Reloaded %d entries from disk.", g_WLManager.GetFileEntryCount());
		}
		return;
	}

	const mmu::Player *caller = g_WLPlayers.Get(slot);
	const uint64_t xuid = caller ? caller->steamid64 : 0;
	g_WLManager.LoadDbEntries(
		[slot, xuid](int count)
		{
			// The slot may have changed hands while the query ran.
			const mmu::Player *p = g_WLPlayers.Get(slot);
			if (slot >= 0 && (!p || p->steamid64 != xuid))
			{
				return;
			}
			if (count < 0)
			{
				ReplyToSlotT(slot, "%d entries from disk, the database could not be read.", g_WLManager.GetFileEntryCount());
				return;
			}
			ReplyToSlotT(slot, "%d entries from disk + %d from database.", g_WLManager.GetFileEntryCount(), count);
		});
}

static void CmdList(int slot, const std::string &argLine)
{
	std::string page;
	if (ReadArg(slot, argLine, "page", page))
	{
		int number = 1;
		mmu::ParseInt(page, number);
		g_WLManager.PrintList(slot, number);
	}
}

static void CmdAdd(int slot, const std::string &argLine)
{
	if (argLine.empty() && g_WLMenu.ShowAdd(slot))
	{
		return;
	}
	const std::string entry = EntryArg(slot, argLine, "whitelist_add");
	if (entry.empty())
	{
		return;
	}

	const char *problem = nullptr;
	if (g_WLManager.AddEntry(entry.c_str(), &problem))
	{
		ReplyToSlotT(slot, "Added '%s'.", entry.c_str());
		if (problem)
		{
			ReplyPhrase(slot, problem);
		}
	}
	else
	{
		ReplyToSlotT(slot, "'%s' is already in the whitelist (or is invalid).", entry.c_str());
	}
}

static void CmdRemove(int slot, const std::string &argLine)
{
	if (argLine.empty() && g_WLMenu.ShowRemove(slot))
	{
		return;
	}
	const std::string entry = EntryArg(slot, argLine, "whitelist_remove");
	if (entry.empty())
	{
		return;
	}

	const char *problem = nullptr;
	if (g_WLManager.RemoveEntry(entry.c_str(), &problem))
	{
		ReplyToSlotT(slot, "Removed '%s'.", entry.c_str());
		if (problem)
		{
			ReplyPhrase(slot, problem);
		}
	}
	else
	{
		ReplyToSlotT(slot, "'%s' was not found in the whitelist.", entry.c_str());
	}
}

static void CmdExist(int slot, const std::string &argLine)
{
	const std::string entry = EntryArg(slot, argLine, "whitelist_exist");
	if (entry.empty())
	{
		return;
	}
	if (g_WLManager.IsEntryWhitelisted(entry.c_str()))
	{
		ReplyToSlotT(slot, "'%s' IS in the whitelist.", entry.c_str());
	}
	else
	{
		ReplyToSlotT(slot, "'%s' is NOT in the whitelist.", entry.c_str());
	}
}

static void CmdCacheClear(int slot, const std::string &)
{
	g_WLManager.ClearBlacklistCache();
	g_WLManager.ClearWhitelistCache();
	ReplyToSlotT(slot, "Cache cleared.");
}

struct WLCommand
{
	const char *name;
	uint32_t defaultFlag;
	void (*run)(int slot, const std::string &argLine);
};

// clang-format off
static const WLCommand s_commands[] = {
	{"whitelist", CS2ADMIN_FLAG_GENERIC, CmdMenu},
	{"whitelist_status", CS2ADMIN_FLAG_GENERIC, CmdStatus},
	{"whitelist_list", CS2ADMIN_FLAG_GENERIC, CmdList},
	{"whitelist_exist", CS2ADMIN_FLAG_GENERIC, CmdExist},
	{"whitelist_add", CS2ADMIN_FLAG_UNBAN, CmdAdd},
	{"whitelist_remove", CS2ADMIN_FLAG_UNBAN, CmdRemove},
	{"whitelist_reload", CS2ADMIN_FLAG_CONVARS, CmdReload},
	{"whitelist_cache_clear", CS2ADMIN_FLAG_CONVARS, CmdCacheClear},
};
// clang-format on

static const WLCommand *FindCommand(const std::string &name)
{
	const std::string full = name == "wl" || name.rfind("wl_", 0) == 0 ? "whitelist" + name.substr(2) : name;
	for (const WLCommand &command : s_commands)
	{
		if (full == command.name)
		{
			return &command;
		}
	}
	return nullptr;
}

bool WL_RunCommand(int slot, const std::string &name, const std::string &argLine)
{
	const WLCommand *command = FindCommand(name);
	if (!command)
	{
		return false;
	}
	if (HasAdminAccess(slot, command->name, command->defaultFlag))
	{
		command->run(slot, argLine);
	}
	return true;
}

bool WL_CanRunCommand(int slot, const std::string &name)
{
	const WLCommand *command = FindCommand(name);
	return command && (slot < 0 || (g_CS2Admin.Available() && g_CS2Admin.CanUseCommand(slot, command->name, command->defaultFlag)));
}

static void RunFromConsole(const CCommandContext &context, const CCommand &args, const char *name)
{
	const int slot = context.GetPlayerSlot().Get();
	const mmu::Player *caller = g_WLPlayers.Get(slot);
	// Clients can send commands before they are put in server.
	if (slot < 0 || (caller && caller->inGame))
	{
		// ArgS(), the engine tokenizer would cut a SteamID apart at its colons.
		WL_RunCommand(slot, name, args.ArgS());
	}
}

CON_COMMAND_F(mm_whitelist, "Open the whitelist menu. From the server console, show the status.", FCVAR_RELEASE | FCVAR_CLIENT_CAN_EXECUTE)
{
	RunFromConsole(context, args, "whitelist");
}

CON_COMMAND_F(mm_whitelist_status, "Show whitelist status (enabled, entry count, file name).", FCVAR_RELEASE | FCVAR_CLIENT_CAN_EXECUTE)
{
	RunFromConsole(context, args, "whitelist_status");
}

CON_COMMAND_F(mm_whitelist_list, "List the entries of the currently loaded whitelist, 50 to a page. Usage: mm_whitelist_list [page]",
			  FCVAR_RELEASE | FCVAR_CLIENT_CAN_EXECUTE)
{
	RunFromConsole(context, args, "whitelist_list");
}

CON_COMMAND_F(mm_whitelist_exist,
			  "Check whether a SteamID, IP or Steam group ID is in the currently loaded whitelist. "
			  "Usage: mm_whitelist_exist <steamid|ip|group>",
			  FCVAR_RELEASE | FCVAR_CLIENT_CAN_EXECUTE)
{
	RunFromConsole(context, args, "whitelist_exist");
}

CON_COMMAND_F(mm_whitelist_add,
			  "Add a SteamID (STEAM_0:X:Y or SteamID64), IP address or Steam group ID to the whitelist. "
			  "Usage: mm_whitelist_add <steamid|ip|group>",
			  FCVAR_RELEASE | FCVAR_CLIENT_CAN_EXECUTE)
{
	RunFromConsole(context, args, "whitelist_add");
}

CON_COMMAND_F(mm_whitelist_remove,
			  "Remove a SteamID, IP address or Steam group ID from the whitelist. "
			  "Usage: mm_whitelist_remove <steamid|ip|group>",
			  FCVAR_RELEASE | FCVAR_CLIENT_CAN_EXECUTE)
{
	RunFromConsole(context, args, "whitelist_remove");
}

CON_COMMAND_F(mm_whitelist_reload, "Reload core.cfg, the whitelist file and the database's entries.", FCVAR_RELEASE | FCVAR_CLIENT_CAN_EXECUTE)
{
	RunFromConsole(context, args, "whitelist_reload");
}

CON_COMMAND_F(mm_whitelist_cache_clear,
			  "Clear both the per-map whitelist cache (confirmed-allowed) and rejection cache (confirmed-rejected). "
			  "Forces all players to re-run the full whitelist check on next connect.",
			  FCVAR_RELEASE | FCVAR_CLIENT_CAN_EXECUTE)
{
	RunFromConsole(context, args, "whitelist_cache_clear");
}

CON_COMMAND_F(mm_whitelist_version, "Print the plugin version.", FCVAR_RELEASE)
{
	if (context.GetPlayerSlot().Get() >= 0)
	{
		return;
	}
	MMU_LOG_INFO("Plugin version %s, interface %s.\n", PLUGIN_FULL_VERSION, CS2WHITELIST_INTERFACE);
}

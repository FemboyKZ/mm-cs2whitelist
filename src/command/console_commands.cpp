#include "common.h"
#include "cs2whitelist.h"
#include "config/convars.h"
#include "whitelist/whitelist_manager.h"
#include "db/wl_database.h"
#include "utils/utils.h"
#include "interfaces/cs2admin/ics2admin.h"
#include "utils/command_args.h"
#include "utils/log.h"

// Replies with what was wrong. From ArgS(), since the engine tokenizer would cut a SteamID apart at its colons.
static bool ReadArg(int slot, const CCommand &args, const char *key, std::string &value)
{
	mmu::Args parsed;
	std::string what;
	const mmu::ArgError error = mmu::ParseArgs(args.ArgS(), {{{key}}, key}, parsed, &what);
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

// Bare or as entry=, cs2kz's key=value style.
// Empty after replying with what was wrong.
static std::string EntryArg(int slot, const CCommand &args, const char *usage)
{
	std::string entry;
	if (!ReadArg(slot, args, "entry", entry) || entry.empty())
	{
		ReplyPhrase(slot, usage);
		return "";
	}
	return entry;
}

CON_COMMAND_F(mm_whitelist_status, "Show whitelist status (enabled, entry count, file name).", FCVAR_GAMEDLL | FCVAR_RELEASE)
{
	int slot = context.GetPlayerSlot().Get();
	if (!HasAdminAccess(slot, "whitelist_status", CS2ADMIN_FLAG_GENERIC))
	{
		return;
	}

	ReplyToSlotT(slot, "enabled=%s | entries=%d | wl_cache=%d | bl_cache=%d | file=%s", cv_enable.Get() ? "yes" : "no", g_WLManager.GetEntryCount(),
				 g_WLManager.GetWhitelistCacheCount(), g_WLManager.GetBlacklistCacheCount(), g_WLManager.GetFileName().c_str());
}

CON_COMMAND_F(mm_whitelist_version, "Print the plugin version.", FCVAR_GAMEDLL | FCVAR_RELEASE)
{
	if (context.GetPlayerSlot().Get() >= 0)
	{
		return;
	}
	MMU_LOG_INFO("Plugin version %s, interface %s.\n", PLUGIN_FULL_VERSION, CS2WHITELIST_INTERFACE);
}

CON_COMMAND_F(mm_whitelist_reload, "Reload core.cfg, the whitelist file and the database's entries.", FCVAR_GAMEDLL | FCVAR_RELEASE)
{
	int slot = context.GetPlayerSlot().Get();
	if (!HasAdminAccess(slot, "whitelist_reload", CS2ADMIN_FLAG_CONVARS))
	{
		return;
	}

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

CON_COMMAND_F(mm_whitelist_list, "List the entries of the currently loaded whitelist, 50 to a page. Usage: mm_whitelist_list [page]",
			  FCVAR_GAMEDLL | FCVAR_RELEASE)
{
	int slot = context.GetPlayerSlot().Get();
	if (!HasAdminAccess(slot, "whitelist_list", CS2ADMIN_FLAG_GENERIC))
	{
		return;
	}

	std::string page;
	if (ReadArg(slot, args, "page", page))
	{
		int number = 1;
		mmu::ParseInt(page, number);
		g_WLManager.PrintList(slot, number);
	}
}

CON_COMMAND_F(mm_whitelist_add,
			  "Add a SteamID (STEAM_0:X:Y or SteamID64), IP address or Steam group ID to the whitelist. "
			  "Usage: mm_whitelist_add <steamid|ip|group>",
			  FCVAR_GAMEDLL | FCVAR_RELEASE)
{
	int slot = context.GetPlayerSlot().Get();
	if (!HasAdminAccess(slot, "whitelist_add", CS2ADMIN_FLAG_UNBAN))
	{
		return;
	}

	const std::string arg = EntryArg(slot, args, "Usage: mm_whitelist_add <steamid|ip|group>");
	if (arg.empty())
	{
		return;
	}

	const char *entry = arg.c_str();
	const char *problem = nullptr;
	if (g_WLManager.AddEntry(entry, &problem))
	{
		ReplyToSlotT(slot, "Added '%s'.", entry);
		if (problem)
		{
			ReplyPhrase(slot, problem);
		}
	}
	else
	{
		ReplyToSlotT(slot, "'%s' is already in the whitelist (or is invalid).", entry);
	}
}

CON_COMMAND_F(mm_whitelist_remove,
			  "Remove a SteamID, IP address or Steam group ID from the whitelist. "
			  "Usage: mm_whitelist_remove <steamid|ip|group>",
			  FCVAR_GAMEDLL | FCVAR_RELEASE)
{
	int slot = context.GetPlayerSlot().Get();
	if (!HasAdminAccess(slot, "whitelist_remove", CS2ADMIN_FLAG_UNBAN))
	{
		return;
	}

	const std::string arg = EntryArg(slot, args, "Usage: mm_whitelist_remove <steamid|ip|group>");
	if (arg.empty())
	{
		return;
	}

	const char *entry = arg.c_str();
	const char *problem = nullptr;
	if (g_WLManager.RemoveEntry(entry, &problem))
	{
		ReplyToSlotT(slot, "Removed '%s'.", entry);
		if (problem)
		{
			ReplyPhrase(slot, problem);
		}
	}
	else
	{
		ReplyToSlotT(slot, "'%s' was not found in the whitelist.", entry);
	}
}

CON_COMMAND_F(mm_whitelist_exist,
			  "Check whether a SteamID, IP or Steam group ID is in the currently loaded whitelist. "
			  "Usage: mm_whitelist_exist <steamid|ip|group>",
			  FCVAR_GAMEDLL | FCVAR_RELEASE)
{
	int slot = context.GetPlayerSlot().Get();
	if (!HasAdminAccess(slot, "whitelist_exist", CS2ADMIN_FLAG_GENERIC))
	{
		return;
	}

	const std::string arg = EntryArg(slot, args, "Usage: mm_whitelist_exist <steamid|ip|group>");
	if (arg.empty())
	{
		return;
	}

	const char *entry = arg.c_str();
	if (g_WLManager.IsEntryWhitelisted(entry))
	{
		ReplyToSlotT(slot, "'%s' IS in the whitelist.", entry);
	}
	else
	{
		ReplyToSlotT(slot, "'%s' is NOT in the whitelist.", entry);
	}
}

CON_COMMAND_F(mm_whitelist_cache_clear,
			  "Clear both the per-map whitelist cache (confirmed-allowed) and rejection cache (confirmed-rejected). "
			  "Forces all players to re-run the full whitelist check on next connect.",
			  FCVAR_GAMEDLL | FCVAR_RELEASE)
{
	int slot = context.GetPlayerSlot().Get();
	if (!HasAdminAccess(slot, "whitelist_cache_clear", CS2ADMIN_FLAG_CONVARS))
	{
		return;
	}

	g_WLManager.ClearBlacklistCache();
	g_WLManager.ClearWhitelistCache();
	ReplyToSlotT(slot, "Cache cleared.");
}

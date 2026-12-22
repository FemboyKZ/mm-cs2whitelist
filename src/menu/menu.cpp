#include "menu.h"
#include "admission/admission.h"
#include "command/commands.h"
#include "common.h"
#include "config/convars.h"
#include "lang/translations.h"
#include "utils/log.h"
#include "utils/steamid.h"
#include "whitelist/whitelist_manager.h"

#include <algorithm>
#include <unordered_map>

WLMenu g_WLMenu;

void WLMenu::Refresh()
{
	switch (m_menus.Refresh())
	{
		case mmu::BridgeChange::Loaded:
			MMU_LOG_INFO("mm-cs2menus found - menus enabled.\n");
			break;
		case mmu::BridgeChange::Unloaded:
			MMU_LOG_INFO("mm-cs2menus unloaded - menus disabled.\n");
			break;
		case mmu::BridgeChange::Unchanged:
			break;
	}
}

void WLMenu::Shutdown()
{
	m_menus.Shutdown();
}

bool WLMenu::Show(int slot, MenuSpec spec, MenuShow how)
{
	if (!m_menus || !mmu::ValidSlot(slot))
	{
		return false;
	}
	spec.keepOpen = true;
	return m_menus.Show(slot, std::move(spec), how) != kInvalidMenuHandle;
}

// On top of our own menu, so Back returns to it.
MenuShow WLMenu::StepOf(int slot, bool replace)
{
	const bool onOurs = m_menus && m_menus.Owns(slot, m_menus->GetActiveMenu(slot));
	return !onOurs ? MenuShow::Display : replace ? MenuShow::Replace : MenuShow::Push;
}

bool WLMenu::ShowMain(int slot, bool replace)
{
	MenuSpec spec;
	spec.title = WL_Translate(slot, "Whitelist");

	auto readout = [&](const char *label, const std::string &value, MenuTone tone)
	{
		MenuItem item;
		item.kind = MenuItemKind::Readout;
		item.sub = WL_Translate(slot, label);
		item.text = value;
		item.tone = tone;
		spec.items.push_back(std::move(item));
	};
	const bool enabled = cv_enable.Get();
	readout("Status", WL_Translate(slot, enabled ? "Enabled" : "Disabled"), enabled ? MenuTone::Ok : MenuTone::Bad);
	readout("Entries", std::to_string(g_WLManager.GetEntryCount()), MenuTone::Default);

	auto command = [&](const char *name, const char *label)
	{
		MenuItem item;
		item.id = name;
		item.text = WL_Translate(slot, label);
		item.disabled = !WL_CanRunCommand(slot, name);
		spec.items.push_back(std::move(item));
	};
	command("whitelist_add", "Add a player");
	command("whitelist_remove", "Remove an entry");
	command("whitelist_reload", "Reload");
	command("whitelist_cache_clear", "Clear the cache");

	spec.onSelect = [](MenuHandle, int s, int, const std::string &id) { WL_RunCommand(s, id, ""); };
	spec.onRefresh = [this](MenuHandle, int s) { ShowMain(s, true); };
	return Show(slot, std::move(spec), replace ? MenuShow::Replace : MenuShow::Display);
}

bool WLMenu::ShowAdd(int slot, bool replace)
{
	MenuSpec spec;
	spec.title = WL_Translate(slot, "Add a player");
	spec.emptyTitle = WL_Translate(slot, "Nobody to add");

	auto add = [&](const char *section, const std::string &name, uint64_t steamid64)
	{
		const std::string authid = SteamID64ToAuthId(steamid64);
		const bool listed = std::any_of(spec.items.begin(), spec.items.end(), [&authid](const MenuItem &item) { return item.id == authid; });
		if (listed || g_WLManager.IsEntryWhitelisted(authid.c_str()))
		{
			return;
		}
		MenuItem item;
		item.id = authid;
		item.text = name;
		item.sub = authid;
		item.section = WL_Translate(slot, section);
		spec.items.push_back(std::move(item));
	};
	for (const WLAdmission::KickedPlayer &kicked : g_WLAdmission.GetKickedPlayers())
	{
		add("Turned away this map", kicked.name, kicked.steamid64);
	}
	for (int i = 0; i < MAXPLAYERS; i++)
	{
		const mmu::Player *p = g_WLPlayers.Get(i);
		if (p && p->authenticated)
		{
			add("On the server", p->name, p->steamid64);
		}
	}

	spec.onSelect = [this](MenuHandle, int s, int, const std::string &id)
	{
		WL_RunCommand(s, "whitelist_add", id);
		ShowAdd(s, true);
	};
	spec.onRefresh = [this](MenuHandle, int s) { ShowAdd(s, true); };
	return Show(slot, std::move(spec), StepOf(slot, replace));
}

bool WLMenu::ShowRemove(int slot, bool replace)
{
	std::unordered_map<std::string, std::string> names;
	for (int i = 0; i < MAXPLAYERS; i++)
	{
		const mmu::Player *p = g_WLPlayers.Get(i);
		if (!p || p->fakePlayer)
		{
			continue;
		}
		names[p->ip] = p->name;
		if (p->authenticated)
		{
			names[SteamID64ToAuthId(p->steamid64)] = p->name;
		}
	}

	MenuSpec spec;
	spec.title = WL_Translate(slot, "Remove an entry");
	spec.emptyTitle = WL_Translate(slot, "The whitelist is empty");
	for (const std::string &entry : g_WLManager.GetSortedEntries())
	{
		MenuItem item;
		item.id = entry;
		item.text = entry;
		auto name = names.find(entry);
		item.sub = name != names.end() ? name->second : "";
		spec.items.push_back(std::move(item));
	}

	spec.onSelect = [this](MenuHandle, int s, int, const std::string &id)
	{
		m_menus->ShowConfirm(s, WL_Translate(s, "Remove an entry").c_str(), id.c_str(), WL_Translate(s, "Cancel").c_str(),
							 WL_Translate(s, "Remove").c_str(), true,
							 [this, id](int s2, bool confirmed)
							 {
								 if (confirmed)
								 {
									 WL_RunCommand(s2, "whitelist_remove", id);
									 ShowRemove(s2, true);
								 }
							 });
	};
	spec.onRefresh = [this](MenuHandle, int s) { ShowRemove(s, true); };
	return Show(slot, std::move(spec), StepOf(slot, replace));
}

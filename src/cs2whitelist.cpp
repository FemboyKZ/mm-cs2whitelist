#include <cstring>

#include "cs2whitelist.h"
#include "admission/admission.h"
#include "command/commands.h"
#include "config/config.h"
#include "config/convars.h"
#include "db/wl_database.h"
#include "lang/translations.h"
#include "menu/menu.h"
#include "steamgroup/steamgroup_manager.h"
#include "whitelist/whitelist_manager.h"

#include "game/cvarquery.h"
#include "game/say.h"
#include "utils/chat_command.h"
#include "utils/http_client.h"
#include "utils/log.h"

#include <engine2/isource2server.h>
#include <engine2/ivengineserver2.h>
#include <engine2/igameeventsystem.h>
#include <interfaces/interfaces.h>
#include <tier0/icvar.h>
#include <networksystem/inetworkmessages.h>

CS2WhitelistPlugin g_ThisPlugin;
PLUGIN_EXPOSE(CS2WhitelistPlugin, g_ThisPlugin);

PLUGIN_GLOBALVARS();
IVEngineServer *g_pEngine = nullptr;
IServerGameClients *g_pGameClients = nullptr;
IServerGameDLL *g_pServerGameDLL = nullptr;
ICvar *g_pICvar = nullptr;
mmu::AdminAccess g_CS2Admin("whitelist");
mmu::Players<> g_WLPlayers;
IGameEventSystem *g_pGameEventSystem = nullptr;

CS2WhitelistPlugin::CS2WhitelistPlugin()
	: m_OnClientConnected(&IServerGameClients::OnClientConnected, this, &CS2WhitelistPlugin::Hook_OnClientConnected, nullptr),
	  m_ClientPutInServer(&IServerGameClients::ClientPutInServer, this, nullptr, &CS2WhitelistPlugin::Hook_ClientPutInServer),
	  m_ClientDisconnect(&IServerGameClients::ClientDisconnect, this, nullptr, &CS2WhitelistPlugin::Hook_ClientDisconnect),
	  m_GameFrame(&IServerGameDLL::GameFrame, this, &CS2WhitelistPlugin::Hook_GameFrame, nullptr),
	  m_DispatchConCommand(&ICvar::DispatchConCommand, this, &CS2WhitelistPlugin::Hook_DispatchConCommand, nullptr)
{
}

bool CS2WhitelistPlugin::Load(PluginId id, ISmmAPI *ismm, char *error, size_t maxlen, bool late)
{
	PLUGIN_SAVEVARS();

	mmu::log::Init("CS2Whitelist", "cs2whitelist");

	mmu::http::SetUserAgent((std::string("CS2Whitelist/") + PLUGIN_FULL_VERSION).c_str());
	mmu::http::ResetShutdownLatch();

	MMU_GET_CORE_INTERFACES();

	m_bSkipLevelInitReload = !late;
	g_SMAPI->AddListener(this, this);

	// Non fatal, translations fall back to the default language.
	mmu::cvarquery::Init(g_pEngine);

	if (late)
	{
		g_WLPlayers.OnLateLoad();
		for (int slot = 0; slot < MAXPLAYERS; slot++)
		{
			if (mmu::Player *p = g_WLPlayers.Get(slot))
			{
				const char *name = g_pEngine->GetClientConVarValue(CPlayerSlot(slot), "name");
				p->name = name ? name : "";
				mmu::cvarquery::OnClientConnected(slot, false);
			}
		}
		g_WLAdmission.OnLateLoad();
	}

	m_OnClientConnected.Add(g_pGameClients);
	m_ClientPutInServer.Add(g_pGameClients);
	m_ClientDisconnect.Add(g_pGameClients);
	m_GameFrame.Add(g_pServerGameDLL);
	m_DispatchConCommand.Add(g_pICvar);

	g_pCVar = g_pICvar;
	META_CONVAR_REGISTER(FCVAR_RELEASE | FCVAR_GAMEDLL);

	g_SteamGroupManager.SetAnswerHandler([](int slot, uint64_t xuid, GroupAnswer answer) { g_WLAdmission.OnGroupAnswer(slot, xuid, answer); });

	// core.cfg names the whitelist file, so it is read before the file rather than from AllPluginsLoaded,
	// which would leave the whitelist empty for anything querying us in between.
	// Nothing here depends on another plugin.
	LoadConfig();
	g_WLManager.LoadFile();

	MMU_LOG_INFO("Plugin loaded (v%s)%s.\n", PLUGIN_FULL_VERSION, late ? " [late]" : "");
	return true;
}

bool CS2WhitelistPlugin::LoadConfig()
{
	const std::string path = std::string(g_SMAPI->GetBaseDir()) + "/cfg/cs2whitelist/core.cfg";

	const bool loaded = WL_LoadConfig(path.c_str(), g_WLConfig);
	if (loaded)
	{
		cv_enable.Set(g_WLConfig.general.enabled);
		cv_immunity.Set(g_WLConfig.general.immunity);
		cv_filename.Set(CUtlString(g_WLConfig.general.filename.c_str()));
		cv_log.Set(g_WLConfig.general.logRejects);
		MMU_LOG_INFO("Loaded core.cfg.\n");
	}
	else
	{
		MMU_LOG_WARN("%s could not be read, the current settings stay.\n", path.c_str());
	}

	WL_LoadTranslations();
	g_SteamGroupManager.Init(g_WLConfig.steamGroups);
	return loaded;
}

bool CS2WhitelistPlugin::Unload(char *error, size_t maxlen)
{
	ConVar_Unregister();
	m_OnClientConnected.Remove(g_pGameClients);
	m_ClientPutInServer.Remove(g_pGameClients);
	m_ClientDisconnect.Remove(g_pGameClients);
	m_GameFrame.Remove(g_pServerGameDLL);
	m_DispatchConCommand.Remove(g_pICvar);

	// Drops pending callbacks pointing into this DLL.
	mmu::cvarquery::Shutdown();

	g_CS2Admin.Shutdown();
	g_WLMenu.Shutdown();
	g_WLAdmission.Shutdown();
	g_SteamGroupManager.Shutdown();
	g_WLDatabase.Shutdown();

	// Join the HTTP worker, then drop any callbacks it queued for the game thread.
	mmu::http::Shutdown();
	mmu::http::ClearMainQueue();

	MMU_LOG_INFO("Plugin unloaded.\n");

	mmu::log::Shutdown();
	return true;
}

void CS2WhitelistPlugin::OnPluginLoad(PluginId id)
{
	if (g_CS2Admin.Refresh() == mmu::BridgeChange::Loaded)
	{
		MMU_LOG_INFO("mm-cs2admin interface acquired (late load).\n");
	}
	g_WLMenu.Refresh();
	g_WLDatabase.Refresh();
	// sql_mm loaded after AllPluginsLoaded.
	if (m_bAllPluginsLoaded && !g_WLDatabase.IsEnabled() && WLDatabase::DriverLoaded())
	{
		StartDatabase();
	}
}

void CS2WhitelistPlugin::OnPluginUnload(PluginId id)
{
	g_WLMenu.Refresh();
	g_WLDatabase.Refresh();
	// Its code is already unmapped, so they are only forgotten.
	g_WLAdmission.RemoveListenersOf(id);
	if (g_CS2Admin.Refresh() == mmu::BridgeChange::Unloaded)
	{
		MMU_LOG_INFO("mm-cs2admin unloaded - admin commands restricted to server console.\n");
	}
}

void CS2WhitelistPlugin::AllPluginsLoaded()
{
	g_CS2Admin.Refresh();

	if (g_CS2Admin.Available())
	{
		MMU_LOG_INFO("mm-cs2admin interface acquired! Admin immunity and in-game commands enabled.\n");
	}
	else
	{
		MMU_LOG_INFO("mm-cs2admin not loaded. Admin commands restricted to server console.\n");
	}

	g_WLMenu.Refresh();
	g_SteamGroupManager.FetchGroups(g_WLManager.GetFileGroupIds());

	m_bAllPluginsLoaded = true;
	StartDatabase();
}

void CS2WhitelistPlugin::StartDatabase()
{
	if (g_WLDatabase.Init(g_WLConfig))
	{
		// Runs again when a retried connect gets through.
		g_WLDatabase.Connect(
			[](bool success)
			{
				if (success)
				{
					g_WLManager.LoadDbEntries();
				}
			});
	}
}

void CS2WhitelistPlugin::OnLevelInit(char const *pMapName, char const *pMapEntities, char const *pOldLevel, char const *pLandmarkName, bool loadGame,
									 bool background)
{
	g_WLManager.ClearBlacklistCache();
	g_WLManager.ClearWhitelistCache();
	g_WLAdmission.OnLevelInit();

	// Redoing the startup load here would fire a second round of group fetches,
	// and StartXmlFetches throws away the first round's replies.
	if (m_bSkipLevelInitReload)
	{
		m_bSkipLevelInitReload = false;
		return;
	}

	LoadConfig();
	ReloadFile();

	if (g_WLDatabase.IsConnected())
	{
		g_WLManager.LoadDbEntries();
	}
}

void *CS2WhitelistPlugin::OnMetamodQuery(const char *iface, int *ret)
{
	if (!strcmp(iface, CS2WHITELIST_INTERFACE))
	{
		if (ret)
		{
			*ret = META_IFACE_OK;
		}
		return static_cast<ICS2Whitelist *>(this);
	}
	if (ret)
	{
		*ret = META_IFACE_FAILED;
	}
	return nullptr;
}

KHook::Return<void> CS2WhitelistPlugin::Hook_OnClientConnected(IServerGameClients *, CPlayerSlot slot, const char *pszName, uint64 xuid,
															   const char *pszNetworkID, const char *pszAddress, bool bFakePlayer)
{
	g_WLPlayers.OnClientConnected(slot.Get(), pszName, xuid, pszAddress, bFakePlayer);
	mmu::cvarquery::OnClientConnected(slot.Get(), bFakePlayer);
	return {KHook::Action::Ignore};
}

KHook::Return<void> CS2WhitelistPlugin::Hook_ClientPutInServer(IServerGameClients *, CPlayerSlot slot, char const *pszName,
															   ClientPutInServerType_t type, uint64 xuid)
{
	g_WLPlayers.OnClientPutInServer(slot.Get());
	g_WLAdmission.OnClientPutInServer(slot.Get());
	return {KHook::Action::Ignore};
}

KHook::Return<void> CS2WhitelistPlugin::Hook_ClientDisconnect(IServerGameClients *, CPlayerSlot slot, ENetworkDisconnectionReason reason,
															  const char *pszName, uint64 xuid, const char *pszNetworkID)
{
	const int idx = slot.Get();
	g_SteamGroupManager.OnPlayerDisconnect(idx);
	g_WLPlayers.OnClientDisconnect(idx);
	g_WLAdmission.OnClientDisconnect(idx);
	mmu::cvarquery::OnClientDisconnect(idx);
	return {KHook::Action::Ignore};
}

KHook::Return<void> CS2WhitelistPlugin::Hook_GameFrame(IServerGameDLL *, bool simulating, bool bFirstTick, bool bLastTick)
{
	// Run HTTP continuations queued by the mmu::http worker (steam group checks).
	mmu::http::DrainMainThread();
	g_SteamGroupManager.OnGameFrame();

	const double now = Plat_FloatTime();
	g_WLDatabase.RunFrame(now);
	g_WLAdmission.RunFrame(now);
	return {KHook::Action::Ignore};
}

KHook::Return<void> CS2WhitelistPlugin::Hook_DispatchConCommand(ICvar *, ConCommandRef cmd, const CCommandContext &ctx, const CCommand &args)
{
	const int slot = mmu::SaySlot(cmd, ctx);
	const mmu::Player *p = g_WLPlayers.Get(slot);
	if (!p || !p->inGame)
	{
		return {KHook::Action::Ignore};
	}

	mmu::ChatCommand command;
	if (!mmu::ParseChatCommand(mmu::StripSayQuotes(args.ArgS()), g_WLConfig.general.commandPrefix, g_WLConfig.general.silentCommandPrefix, command)
		|| !WL_RunCommand(slot, command.name, command.argLine))
	{
		return {KHook::Action::Ignore};
	}
	return {command.silent ? KHook::Action::Supersede : KHook::Action::Ignore};
}

bool CS2WhitelistPlugin::IsPlayerWhitelisted(int slot) const
{
	return g_WLAdmission.IsAllowed(slot);
}

bool CS2WhitelistPlugin::IsEntryWhitelisted(const char *entry) const
{
	return g_WLManager.IsEntryWhitelisted(entry);
}

int CS2WhitelistPlugin::GetEntryCount() const
{
	return g_WLManager.GetEntryCount();
}

bool CS2WhitelistPlugin::IsPlayerWhitelistCached(int slot) const
{
	const mmu::Player *p = g_WLPlayers.Get(slot);
	return p && p->authenticated && g_WLManager.IsWhitelistCached(p->steamid64);
}

int CS2WhitelistPlugin::GetWhitelistCacheCount() const
{
	return g_WLManager.GetWhitelistCacheCount();
}

bool CS2WhitelistPlugin::IsPlayerBlacklisted(int slot) const
{
	const mmu::Player *p = g_WLPlayers.Get(slot);
	return p && p->authenticated && g_WLManager.IsBlacklisted(p->steamid64);
}

int CS2WhitelistPlugin::GetBlacklistCacheCount() const
{
	return g_WLManager.GetBlacklistCacheCount();
}

bool CS2WhitelistPlugin::ReloadFile()
{
	const bool loaded = g_WLManager.LoadFile();
	g_SteamGroupManager.FetchGroups(g_WLManager.GetFileGroupIds());
	return loaded;
}

bool CS2WhitelistPlugin::AddEntry(const char *entry)
{
	return g_WLManager.AddEntry(entry);
}

bool CS2WhitelistPlugin::RemoveEntry(const char *entry)
{
	return g_WLManager.RemoveEntry(entry);
}

void CS2WhitelistPlugin::AddListener(PluginId owner, ICS2WhitelistListener *listener)
{
	g_WLAdmission.AddListener(owner, listener);
}

void CS2WhitelistPlugin::RemoveListener(ICS2WhitelistListener *listener)
{
	g_WLAdmission.RemoveListener(listener);
}

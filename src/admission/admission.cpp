#include "admission.h"
#include "config/convars.h"
#include "db/wl_database.h"
#include "lang/translations.h"
#include "utils/log.h"
#include "utils/steamid.h"
#include "utils/utils.h"
#include "whitelist/whitelist_manager.h"

#include <algorithm>

WLAdmission g_WLAdmission;

static constexpr double kAuthWaitSeconds = 10.0;
static constexpr double kLateHoldSeconds = 15.0;

void WLAdmission::OnLateLoad()
{
	const double now = Plat_FloatTime();
	m_lateHoldUntil = now + kLateHoldSeconds;
	for (int slot = 0; slot < MAXPLAYERS; slot++)
	{
		if (g_WLPlayers.Get(slot))
		{
			m_authDeadline[slot] = now + kAuthWaitSeconds;
		}
	}
}

void WLAdmission::OnLevelInit()
{
	m_kickedThisMap.clear();
}

void WLAdmission::Shutdown()
{
	*this = WLAdmission();
}

void WLAdmission::OnClientPutInServer(int slot)
{
	const mmu::Player *p = g_WLPlayers.Get(slot);
	if (!p || p->fakePlayer)
	{
		return;
	}

	if (p->authenticated)
	{
		QueueCheck(slot);
	}
	else
	{
		m_authDeadline[slot] = Plat_FloatTime() + kAuthWaitSeconds;
	}
}

void WLAdmission::OnClientDisconnect(int slot)
{
	if (mmu::ValidSlot(slot))
	{
		m_authDeadline[slot] = 0.0;
	}
}

void WLAdmission::QueueCheck(int slot)
{
	const mmu::Player *p = g_WLPlayers.Get(slot);
	if (!p || p->fakePlayer || !p->inGame)
	{
		return;
	}
	m_authDeadline[slot] = 0.0;
	m_pendingChecks.push_back({slot, p->steamid64});
}

void WLAdmission::RunFrame(double now)
{
	if (!m_pendingChecks.empty())
	{
		// Swapped out first, a kick below re-enters the client hooks.
		std::vector<PendingCheck> checks;
		checks.swap(m_pendingChecks);
		for (const PendingCheck &check : checks)
		{
			// The slot may have emptied or been reused since it was queued.
			const mmu::Player *p = g_WLPlayers.Get(check.slot);
			if (p && !p->fakePlayer && p->steamid64 == check.xuid)
			{
				CheckPlayer(check.slot);
			}
		}
	}

	if (now < m_lateHoldUntil && g_WLDatabase.StartupLoadPending())
	{
		return;
	}

	// After the checks: one queued here runs next frame, once mm-cs2admin has seen the same confirmation.
	g_WLPlayers.RunFrame([this](int slot) { QueueCheck(slot); });
	for (int slot = 0; slot < MAXPLAYERS; slot++)
	{
		if (m_authDeadline[slot] > 0.0 && now >= m_authDeadline[slot])
		{
			m_authDeadline[slot] = 0.0;
			QueueCheck(slot);
		}
	}
}

bool WLAdmission::HasImmunity(int slot) const
{
	return cv_immunity.Get() && g_CS2Admin.IsAdmin(slot);
}

bool WLAdmission::PassesWithoutGroups(int slot, const mmu::Player &player) const
{
	// The SteamID is only claimed, the IP is real.
	if (!player.authenticated)
	{
		return g_WLManager.IsPlayerWhitelisted(slot);
	}
	return g_WLManager.IsWhitelistCached(player.steamid64) || HasImmunity(slot) || g_WLManager.IsPlayerWhitelisted(slot);
}

bool WLAdmission::IsAllowed(int slot) const
{
	const mmu::Player *p = g_WLPlayers.Get(slot);
	if (!cv_enable.Get() || !p || p->fakePlayer || PassesWithoutGroups(slot, *p))
	{
		return true;
	}
	return p->authenticated && !g_WLManager.IsBlacklisted(p->steamid64) && g_SteamGroupManager.IsKnownMember(p->steamid64);
}

void WLAdmission::CheckPlayer(int slot)
{
	const mmu::Player *p = g_WLPlayers.Get(slot);
	if (!p || !cv_enable.Get())
	{
		return;
	}

	// Ahead of the blacklist cache, which is by SteamID: an entry can be an IP the player was not on when kicked.
	if (PassesWithoutGroups(slot, *p))
	{
		if (!p->authenticated || g_WLManager.IsWhitelistCached(p->steamid64))
		{
			return;
		}
		if (HasImmunity(slot))
		{
			MMU_LOG_INFO("Slot %d (%s) has admin immunity.\n", slot, p->name.c_str());
		}
		g_WLManager.AddToWhitelistCache(p->steamid64);
		return;
	}
	if (!p->authenticated)
	{
		Reject(slot, false);
		return;
	}
	if (g_WLManager.IsBlacklisted(p->steamid64))
	{
		Kick(slot, *p);
		return;
	}

	const GroupAnswer answer = g_SteamGroupManager.CheckPlayer(slot, p->steamid64);
	if (answer != GroupAnswer::Pending)
	{
		OnGroupAnswer(slot, p->steamid64, answer);
	}
}

void WLAdmission::OnGroupAnswer(int slot, uint64_t xuid, GroupAnswer answer)
{
	const mmu::Player *p = g_WLPlayers.Get(slot);
	if (!p || p->steamid64 != xuid || !cv_enable.Get())
	{
		return;
	}
	// The player can have been added while Steam was asked.
	if (answer == GroupAnswer::Member || PassesWithoutGroups(slot, *p))
	{
		g_WLManager.AddToWhitelistCache(xuid);
		return;
	}
	Reject(slot, answer == GroupAnswer::NotMember);
}

void WLAdmission::Reject(int slot, bool cacheReject)
{
	const mmu::Player *p = g_WLPlayers.Get(slot);
	if (!p)
	{
		return;
	}

	const uint64_t xuid = p->steamid64;
	// A copy, a listener may remove one from inside the call.
	for (const Listener &l : std::vector<Listener>(m_listeners))
	{
		if (std::none_of(m_listeners.begin(), m_listeners.end(), [&l](const Listener &current) { return current.listener == l.listener; }))
		{
			continue;
		}
		const bool blocked = l.listener->OnWhitelistKickPre(slot) == WLKickResult::Block;
		// The listener may have kicked the player.
		p = g_WLPlayers.Get(slot);
		if (!p || p->steamid64 != xuid)
		{
			return;
		}
		if (blocked)
		{
			if (p->authenticated)
			{
				g_WLManager.AddToWhitelistCache(xuid);
			}
			return;
		}
	}

	if (cacheReject)
	{
		g_WLManager.AddToBlacklistCache(xuid);
	}
	Kick(slot, *p);
}

void WLAdmission::Kick(int slot, const mmu::Player &player)
{
	const auto [kicked, first] = m_kickedThisMap.try_emplace(player.steamid64);
	kicked->second.name = player.name;
	kicked->second.confirmed |= player.authenticated;
	LogKick(player, first);

	const std::string msg = WL_Translate(slot, "You are not whitelisted on this server.");
	ReplyToSlot(slot, "[WHITELIST] %s\n", msg.c_str());
	g_pEngine->DisconnectClient(CPlayerSlot(slot), NETWORK_DISCONNECT_KICKED, msg.c_str());
}

void WLAdmission::LogKick(const mmu::Player &player, bool first)
{
	const int mode = cv_log.Get();
	if (mode == 0 || (mode == 2 && !first))
	{
		return;
	}
	MMU_LOG_INFO("Kick: \"%s\" xuid=%llu authid=%s%s ip=%s\n", player.name.c_str(), static_cast<unsigned long long>(player.steamid64),
				 SteamID64ToAuthId(player.steamid64).c_str(), player.authenticated ? "" : " (unconfirmed by Steam)", player.ip.c_str());
}

std::vector<WLAdmission::KickedPlayer> WLAdmission::GetKickedPlayers() const
{
	std::vector<KickedPlayer> players;
	for (const auto &[steamid64, kicked] : m_kickedThisMap)
	{
		if (kicked.confirmed)
		{
			players.push_back({steamid64, kicked.name});
		}
	}
	std::sort(players.begin(), players.end(), [](const KickedPlayer &a, const KickedPlayer &b) { return a.name < b.name; });
	return players;
}

void WLAdmission::AddListener(PluginId owner, ICS2WhitelistListener *listener)
{
	if (listener)
	{
		m_listeners.push_back({owner, listener});
	}
}

void WLAdmission::RemoveListener(ICS2WhitelistListener *listener)
{
	std::erase_if(m_listeners, [listener](const Listener &l) { return l.listener == listener; });
}

void WLAdmission::RemoveListenersOf(PluginId owner)
{
	std::erase_if(m_listeners, [owner](const Listener &l) { return l.owner == owner; });
}

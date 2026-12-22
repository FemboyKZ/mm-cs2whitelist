#ifndef _INCLUDE_WL_ADMISSION_H_
#define _INCLUDE_WL_ADMISSION_H_

#include "common.h"
#include "interfaces/cs2whitelist/ics2whitelist.h"
#include "steamgroup/steamgroup_manager.h"

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

class WLAdmission
{
public:
	void OnLateLoad();
	void OnLevelInit();
	void Shutdown();

	void OnClientPutInServer(int slot);
	void OnClientDisconnect(int slot);
	void RunFrame(double now);

	void OnGroupAnswer(int slot, uint64_t xuid, GroupAnswer answer);

	// Without asking Steam or the listeners.
	bool IsAllowed(int slot) const;

	struct KickedPlayer
	{
		uint64_t steamid64;
		std::string name;
	};

	// This map's, by name. Only SteamIDs Steam confirmed.
	std::vector<KickedPlayer> GetKickedPlayers() const;

	void AddListener(PluginId owner, ICS2WhitelistListener *listener);
	void RemoveListener(ICS2WhitelistListener *listener);
	void RemoveListenersOf(PluginId owner);

private:
	// A no-op until the player is in game.
	void QueueCheck(int slot);
	void CheckPlayer(int slot);
	bool HasImmunity(int slot) const;
	bool PassesWithoutGroups(int slot, const mmu::Player &player) const;

	// Listeners can still let the player in. cacheReject=false when only data is missing.
	void Reject(int slot, bool cacheReject);
	void Kick(int slot, const mmu::Player &player);
	void LogKick(const mmu::Player &player, bool first);

	struct Listener
	{
		PluginId owner;
		ICS2WhitelistListener *listener;
	};

	std::vector<Listener> m_listeners;

	struct PendingCheck
	{
		int slot;
		uint64_t xuid;
	};

	// Decided a GameFrame after the player is put in server and confirmed by Steam.
	// mm-cs2admin assigns admin flags on the same events, and hook order between plugins is not enforced.
	std::vector<PendingCheck> m_pendingChecks;

	// When an unconfirmed player is checked anyway, by IP alone. 0 for none. Steam being unreachable must not stop the checks.
	double m_authDeadline[MAXPLAYERS] = {};

	// After a late load, how long checks wait for the database's entries: players listed only there would be kicked.
	double m_lateHoldUntil = 0.0;

	struct Kicked
	{
		std::string name;
		bool confirmed = false;
	};

	std::unordered_map<uint64_t, Kicked> m_kickedThisMap;
};

extern WLAdmission g_WLAdmission;

#endif // _INCLUDE_WL_ADMISSION_H_

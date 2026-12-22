#ifndef _INCLUDE_WL_CONFIG_H_
#define _INCLUDE_WL_CONFIG_H_

#include "utils/config_blocks.h"

#include <cstdint>
#include <string>
#include <vector>

struct GeneralCfg : mmu::config::GeneralBlock
{
	std::string chatPrefix = "\x07[Whitelist]\x01 "; // red "[Whitelist]" + default
	bool enabled = true;
	bool immunity = true;
	std::string filename = "whitelist.txt";
	int logRejects = 0; // 0=off  1=always  2=once per player per map

	// Each prefix is a set of trigger characters. The one usage texts name.
	char HintPrefix() const
	{
		return !commandPrefix.empty() ? commandPrefix[0] : !silentCommandPrefix.empty() ? silentCommandPrefix[0] : '!';
	}
};

enum class SteamGroupMethod
{
	XML, // Pre-fetch full member list via public XML endpoint (no API key)
	API, // Per-player check via Steam Web API (requires API key)
};

struct SteamGroupsCfg
{
	bool enabled = false;
	SteamGroupMethod method = SteamGroupMethod::XML;
	std::string steamApiKey;
	float timeout = 5.0f;
	std::vector<uint64_t> groupIds;
};

struct WLConfig
{
	GeneralCfg general;
	SteamGroupsCfg steamGroups;

	bool databaseEnabled = false;
	mmu::config::DatabaseBlock database =
		mmu::config::DatabaseBlock::Defaults("cs2whitelist", "addons/cs2whitelist/data/cs2whitelist.db", "cs2wl", "addons/cs2whitelist/whitelist.db");
	mmu::config::LogBlock log;
};

// Parse cfg/cs2whitelist/core.cfg into out.
// Returns true if the file was successfully opened and parsed.
bool WL_LoadConfig(const char *filePath, WLConfig &out);

extern WLConfig g_WLConfig;

#endif // _INCLUDE_WL_CONFIG_H_

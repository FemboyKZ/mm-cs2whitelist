#include "config.h"

#include <algorithm>
#include <string>
#include <utility>

#include "utils/chat_colors.h"
#include "utils/str.h"
#include "utils/kv_parser.h"
#include "utils/log.h"
#include "utils/utils.h"

WLConfig g_WLConfig;

static void ApplySteamGroupsKey(SteamGroupsCfg &groups, const std::string &key, const std::string &value, bool &known)
{
	if (key == "enabled")
	{
		mmu::config::ApplyBoolValue(key, value, groups.enabled);
	}
	else if (key == "mode" || key == "method")
	{
		const std::string mode = str::ToLower(str::Trim(value));
		groups.method = mode == "api" ? SteamGroupMethod::API : SteamGroupMethod::XML;
		if (mode != "api" && mode != "xml")
		{
			MMU_LOG_WARN("Unknown Steam group mode '%s' (expected xml or api), using xml.\n", value.c_str());
		}
	}
	else if (key == "steamapikey" || key == "apikey")
	{
		groups.steamApiKey = str::Trim(value);
	}
	else if (key == "timeout")
	{
		double seconds = 0.0;
		if (mmu::ParseNumber(str::Trim(value), seconds) && seconds > 0.0)
		{
			groups.timeout = static_cast<float>(seconds);
		}
		else
		{
			MMU_LOG_WARN("Steam group timeout '%s' isn't a number above 0.\n", value.c_str());
		}
	}
	else
	{
		known = false;
	}
}

static void OnKV(const std::string &section, const std::string &key, const std::string &value, void *userdata)
{
	WLConfig *cfg = static_cast<WLConfig *>(userdata);
	std::string sec = str::ToLower(section);
	std::string k = str::ToLower(key);
	bool known = true;

	// "config" and "enable" are the old names.
	if (sec == "general" || sec == "config")
	{
		if (k == "enabled" || k == "enable")
		{
			mmu::config::ApplyBoolValue(key, value, cfg->general.enabled);
		}
		else if (k == "immunity")
		{
			mmu::config::ApplyBoolValue(key, value, cfg->general.immunity);
		}
		else if (k == "chatprefix")
		{
			cfg->general.chatPrefix = mmu::ResolveColorTags(value);
		}
		else if (k == "filename")
		{
			cfg->general.filename = value;
		}
		else if (k == "logrejects" || k == "log")
		{
			mmu::config::ApplyIntValue(key, value, cfg->general.logRejects);
			cfg->general.logRejects = std::clamp(cfg->general.logRejects, 0, 2);
		}
		else if (mmu::config::ApplyLogKey(cfg->log, k, value))
		{
			// consumed
		}
		else
		{
			known = mmu::config::ApplyGeneralKey(cfg->general, k, value);
		}
	}
	else if (sec == "steamgroups")
	{
		ApplySteamGroupsKey(cfg->steamGroups, k, value, known);
	}
	else if (sec == "groups")
	{
		const uint64_t groupId = ParseGroupId(str::Trim(value));
		if (groupId != 0)
		{
			cfg->steamGroups.groupIds.push_back(groupId);
		}
		else
		{
			MMU_LOG_WARN("'%s' isn't a Steam group ID, skipped.\n", value.c_str());
		}
	}
	else if (sec == "database")
	{
		known = mmu::config::ApplyOptionalDatabaseKey(cfg->database, cfg->databaseEnabled, k, value);
	}
	else
	{
		known = false;
	}
	if (!known)
	{
		mmu::config::WarnUnknownKey(section, key);
	}
}

bool WL_LoadConfig(const char *filePath, WLConfig &out)
{
	// Fresh, so removed keys and groups go away.
	WLConfig fresh;
	if (!kv::LoadFile(filePath, OnKV, &fresh))
	{
		return false;
	}
	out = std::move(fresh);

	mmu::config::ApplyLogBlock(out.log);
	return true;
}

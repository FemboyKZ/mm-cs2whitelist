#include "utils.h"
#include "common.h"
#include "lang/translations.h"
#include "utils/steamid.h"
#include "utils/str.h"

#include <cstdarg>
#include <cstdio>
#include <cstdlib>

std::string NormalizeEntry(const char *input)
{
	if (!input || !input[0])
	{
		return {};
	}

	const std::string s = str::Trim(input);

	std::string authid = NormalizeAuthId(s);
	if (!authid.empty())
	{
		return authid;
	}

	unsigned int octets[4];
	int end = 0;
	// sscanf's %u would also take a sign or spaces.
	if (s.find_first_not_of("0123456789.") != std::string::npos
		|| sscanf(s.c_str(), "%3u.%3u.%3u.%3u%n", &octets[0], &octets[1], &octets[2], &octets[3], &end) != 4 || end != static_cast<int>(s.size())
		|| octets[0] > 255 || octets[1] > 255 || octets[2] > 255 || octets[3] > 255)
	{
		return {};
	}
	// Written back out, a leading zero would never match a player's address.
	char ip[16];
	snprintf(ip, sizeof(ip), "%u.%u.%u.%u", octets[0], octets[1], octets[2], octets[3]);
	return ip;
}

uint64_t ParseGroupId(const std::string &text)
{
	if (text.empty() || text.find_first_not_of("0123456789") != std::string::npos)
	{
		return 0;
	}
	constexpr uint64_t kPublicClan = 0x01700000;
	uint64_t id = std::strtoull(text.c_str(), nullptr, 10);
	if ((id >> 32) == 0)
	{
		id |= kPublicClan << 32;
	}
	return (id >> 32) == kPublicClan && static_cast<uint32_t>(id) != 0 ? id : 0;
}

void ReplyToSlot(int slot, const char *fmt, ...)
{
	char buf[512];
	va_list args;
	va_start(args, fmt);
	vsnprintf(buf, sizeof(buf), fmt, args);
	va_end(args);

	if (slot < 0)
	{
		META_CONPRINTF("%s", buf);
	}
	else if (g_pEngine)
	{
		g_pEngine->ClientPrintf(CPlayerSlot(slot), buf);
	}
}

void ReplyToSlotT(int slot, const char *phrase, ...)
{
	std::string fmt = WL_Translate(slot, phrase);

	char buf[512];
	va_list args;
	va_start(args, phrase);
	vsnprintf(buf, sizeof(buf), fmt.c_str(), args);
	va_end(args);

	ReplyToSlot(slot, "[WHITELIST] %s\n", buf);
}

void ReplyPhrase(int slot, const char *phrase)
{
	ReplyToSlot(slot, "[WHITELIST] %s\n", WL_Translate(slot, phrase).c_str());
}

bool HasAdminAccess(int slot, const char *commandName, uint32_t defaultFlag)
{
	if (slot < 0)
	{
		return true;
	}

	// Stricter than AdminAccess. Console-only without mm-cs2admin, even for defaultFlag 0.
	if (!g_CS2Admin.Available())
	{
		ReplyToSlotT(slot, "mm-cs2admin is not loaded; this command can only be used from the server console.");
		return false;
	}

	if (g_CS2Admin.CanUseCommand(slot, commandName, defaultFlag))
	{
		return true;
	}

	ReplyToSlotT(slot, "You do not have permission to use this command.");
	return false;
}

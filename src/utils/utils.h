#ifndef _INCLUDE_WL_UTILS_H_
#define _INCLUDE_WL_UTILS_H_

#include <string>
#include <cstdint>

#if defined(__GNUC__) || defined(__clang__)
#define WL_PRINTF_FORMAT __attribute__((format(printf, 2, 3)))
#else
#define WL_PRINTF_FORMAT
#endif

// A whitelist line or command argument in the one form entries are kept in:
// STEAM_0:Y:Z for a SteamID however it was written, the dotted quad for an IPv4 address. Empty for anything else.
std::string NormalizeEntry(const char *input);

// A Steam group's ID64, from that or the 32-bit clan ID. 0 for anything else.
uint64_t ParseGroupId(const std::string &text);

// Printf-style reply to a player slot or the server console (slot < 0).
WL_PRINTF_FORMAT void ReplyToSlot(int slot, const char *fmt, ...);

// Translated reply. `phrase` is resolved to the slot's language, then formatted.
// Output is prefixed with [WHITELIST] and newline-terminated.
WL_PRINTF_FORMAT void ReplyToSlotT(int slot, const char *phrase, ...);

// For a non-literal phrase without arguments.
void ReplyPhrase(int slot, const char *phrase);

// Check whether slot may run commandName via cs2admin's override chain.
// defaultFlag is the required flag when no override applies. Group "whitelist".
// Server console (slot < 0) always passes.
// Prints a denial message to the player if access is refused.
bool HasAdminAccess(int slot, const char *commandName, uint32_t defaultFlag);

#endif // _INCLUDE_WL_UTILS_H_

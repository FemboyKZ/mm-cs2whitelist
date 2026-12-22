#ifndef _INCLUDE_WL_COMMANDS_H_
#define _INCLUDE_WL_COMMANDS_H_

#include <string>

// `name` is the chat name without its prefix, "whitelist_add" or "wl_add". False when it isn't one of ours.
bool WL_RunCommand(int slot, const std::string &name, const std::string &argLine);

// Whether WL_RunCommand would let the slot run it, without telling them.
bool WL_CanRunCommand(int slot, const std::string &name);

#endif // _INCLUDE_WL_COMMANDS_H_

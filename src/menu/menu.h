#ifndef _INCLUDE_WL_MENU_H_
#define _INCLUDE_WL_MENU_H_

#include "interfaces/cs2menus/menus_client.h"

// The whitelist menus, through mm-cs2menus. Picks run the chat commands, which check access.
class WLMenu
{
public:
	// Call from AllPluginsLoaded, OnPluginLoad and OnPluginUnload.
	void Refresh();
	void Shutdown();

	// False when no menu was shown: no mm-cs2menus, the server console, or refused by it.
	bool ShowMain(int slot, bool replace = false);
	bool ShowAdd(int slot, bool replace = false);
	bool ShowRemove(int slot, bool replace = false);

private:
	bool Show(int slot, MenuSpec spec, MenuShow how);
	MenuShow StepOf(int slot, bool replace);

	CS2MenusClient m_menus;
};

extern WLMenu g_WLMenu;

#endif // _INCLUDE_WL_MENU_H_

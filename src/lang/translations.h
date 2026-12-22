#ifndef _INCLUDE_WL_TRANSLATIONS_H_
#define _INCLUDE_WL_TRANSLATIONS_H_

#include <string>

// Reloads phrase tables. Call after (re)loading the plugin config.
void WL_LoadTranslations();

// Translate `phrase` into the language of the client in `slot`.
std::string WL_Translate(int slot, const char *phrase);

#endif // _INCLUDE_WL_TRANSLATIONS_H_

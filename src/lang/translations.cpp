#include "translations.h"
#include "common.h"
#include "config/config.h"

#include "game/cvarquery.h"
#include "utils/translations.h"

// SourceMod-style phrase tables for the whitelist's console and kick text, resolved per client language.
static mmu::Translations g_WLTranslations;

void WL_LoadTranslations()
{
	// Phrases render in consoles and on the disconnect screen, never in chat.
	g_WLTranslations.SetResolveColorTags(false);
	g_WLTranslations.Load(g_SMAPI->GetBaseDir(), "cs2whitelist");
	g_WLTranslations.SetDefaultLanguage(g_WLConfig.general.defaultLanguage);
}

std::string WL_Translate(int slot, const char *phrase)
{
	return mmu::cvarquery::Translate(g_WLTranslations, slot, phrase);
}

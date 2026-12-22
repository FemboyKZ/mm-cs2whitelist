#include "convars.h"

CConVar<bool> cv_enable("mm_whitelist_enabled", FCVAR_RELEASE | FCVAR_GAMEDLL, "Enable the server whitelist (1) or disable it (0).", true);

CConVar<bool> cv_immunity("mm_whitelist_immunity", FCVAR_RELEASE | FCVAR_GAMEDLL,
						  "Skip the whitelist check for every cs2admin admin "
						  "(requires mm-cs2admin).",
						  true);

CConVar<CUtlString> cv_filename("mm_whitelist_filename", FCVAR_RELEASE | FCVAR_GAMEDLL,
								"Whitelist file name in <game>/cfg/cs2whitelist/, a folder in front of it is dropped. "
								"Read when the file is loaded, and set from core.cfg just before that.",
								"whitelist.txt");

CConVar<int> cv_log("mm_whitelist_log_rejects", FCVAR_RELEASE | FCVAR_GAMEDLL,
					"Log failed join attempts to the plugin's log. "
					"0=off  1=always  2=once per player per map.",
					0, true, 0, true, 2);

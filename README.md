# CS2 Whitelist

![Downloads](https://img.shields.io/github/downloads/FemboyKZ/mm-cs2whitelist/total?style=flat-square) ![Last commit](https://img.shields.io/github/last-commit/FemboyKZ/mm-cs2whitelist?style=flat-square) ![Open issues](https://img.shields.io/github/issues/FemboyKZ/mm-cs2whitelist?style=flat-square) ![Closed issues](https://img.shields.io/github/issues-closed/FemboyKZ/mm-cs2whitelist?style=flat-square) ![Size](https://img.shields.io/github/repo-size/FemboyKZ/mm-cs2whitelist?style=flat-square) ![GitHub Workflow Status](https://img.shields.io/github/actions/workflow/status/FemboyKZ/mm-cs2whitelist/build.yml?style=flat-square)

Metamod: Source plugin for CS2 server whitelisting.

Restricts server access to a list of Steam Group members, SteamIDs and IP addresses defined in a text file or in a database.

## Usage

### Requirements

- Dedicated CS2 Server. (Recommended to use SteamRT3 Docker)
- Metamod: Source 2.0.
- (Optional) [sql_mm](https://github.com/zer0k-z/sql_mm) plugin.
  - (Optional) MySQL Database.
- (Optional) [mm-cs2admin](https://github.com/FemboyKZ/mm-cs2admin) plugin.
- (Optional) [mm-cs2menus](https://github.com/FemboyKZ/mm-cs2menus) plugin, for the `!whitelist` menu.

### Installation

1. Install the dependencies.
2. Download the [latest release](https://github.com/FemboyKZ/mm-cs2whitelist/releases/latest) and extract it in your server's root folder (`~/game/csgo/`)
3. Configure the core config file in `/cfg/cs2whitelist/core.cfg`.
4. Create a new file or rename `whitelist.example.txt` to `whitelist.txt` and add your selection of user's IDs/IPs to the file.
   (Alternatively) Configure your whitelist via the commands, or by directly modifying the database.

When updating, keep your own `core.cfg`.

### Configuration

`cfg/cs2whitelist/whitelist.txt` - one entry per line:

Supported entry types:

| Format           | Example              |
| ---------------- | -------------------- |
| Steam2 SteamID   | `STEAM_0:1:12345678` |
| Steam3 SteamID   | `[U:1:24691357]`     |
| SteamID64        | `76561198012345678`  |
| IPv4 address     | `192.168.1.100`      |
| Steam group ID64 | `103582791429521408` |
| Steam group ID32 | `42850207`           |

Groups need `SteamGroups` > `Enabled` in `core.cfg`.

With the database on, `mm_whitelist_add` writes SteamIDs and IPs there instead of the file. Groups stay in the file.

Players are checked on joining and on map change. Without Steam's confirmation within 10 seconds, only a whitelisted IP gets in.

### ConVars

Reset from `core.cfg` on every map change and `mm_whitelist_reload`.

| ConVar                     | Default         | Description                                                                                                                                                                         |
| -------------------------- | --------------- | ----------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| `mm_whitelist_enabled`     | `1`             | Enable (1) or disable (0) the whitelist.                                                                                                                                            |
| `mm_whitelist_immunity`    | `1`             | Skip the check for every mm-cs2admin admin, even one with no flags.                                                                                                                 |
| `mm_whitelist_filename`    | `whitelist.txt` | File name inside `cfg/cs2whitelist/`.                                                                                                                                               |
| `mm_whitelist_log_rejects` | `0`             | Log failed join attempts. `0` = off, `1` = always, `2` = once per player per map. Logs to console and, with `LogToFile` on, `addons/cs2whitelist/logs/cs2whitelist_YYYY-MM-DD.log`. |

### Admin commands

All commands require [mm-cs2admin](https://github.com/FemboyKZ/mm-cs2admin) for in-game use.
Without it, commands can only be issued from the **server console**.

See [COMMANDS](./COMMANDS.md) for more.

## Build

See [BUILDING](BUILDING.md)

## Credits

- [ServerWhitelistAdvanced](https://forums.alliedmods.net/showthread.php?p=1830686)
- [SourceMod](https://github.com/alliedmodders/sourcemod)
- [zer0.k's MetaMod Sample plugin fork](https://github.com/zer0k-z/mm_misc_plugins)
- [sql_mm plugin](https://github.com/zer0k-z/sql_mm)
- [cs2kz-metamod](https://github.com/KZGlobalTeam/cs2kz-metamod)

## Contributing

Feel free to create PRs or issues regarding anything, but keep in mind that this is very much just for fkz and I won't spend time adding features I won't use.

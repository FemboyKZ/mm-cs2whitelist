# cs2whitelist Commands

All commands are console commands (server console or client console). There are no chat aliases.
The server console always has full access.

## Permissions

**Permission check order:**

1. Group overrides (`admin_groups.cfg`).
2. Global overrides (`cfg/cs2admin/admin_overrides.cfg`).
3. Default flag (below).

**If mm-cs2admin is not loaded:**

- Every command is restricted to the server console.

## Commands

| Console                       | Default flag | Description                                                    |
| ----------------------------- | ------------ | -------------------------------------------------------------- |
| `mm_whitelist_status`         | `b` generic  | Show whitelist status (enabled, counts, file)                  |
| `mm_whitelist_list [page]`    | `b` generic  | List the whitelist entries, 50 to a page                       |
| `mm_whitelist_exist <entry>`  | `b` generic  | Check if a SteamID/IP/Steam group is whitelisted               |
| `mm_whitelist_add <entry>`    | `e` unban    | Add a SteamID/IP/Steam group to the whitelist                  |
| `mm_whitelist_remove <entry>` | `e` unban    | Remove a SteamID/IP/Steam group from the whitelist             |
| `mm_whitelist_reload`         | `h` convars  | Reload core.cfg, the whitelist file and the database's entries |
| `mm_whitelist_cache_clear`    | `h` convars  | Clear the per-map whitelist/rejection cache                    |
| `mm_whitelist_version`        | console only | Print the plugin version                                       |

`list`, `exist`, `add` and `remove` don't cover the Steam groups set in `core.cfg`.

## admin_overrides.cfg examples

```json
"Overrides"
{
    "whitelist_add"        "d"      // require ban flag to edit the whitelist
    "mm_whitelist_remove"  "d"
    "@whitelist"           "b"      // gate every whitelist command at the group level
}
```

## Flag reference

- `a` reservation
- `b` generic
- `c` kick
- `d` ban
- `e` unban
- `f` slay
- `g` changemap
- `h` convars
- `i` config
- `j` chat
- `k` vote
- `l` password
- `m` rcon
- `n` cheats
- `o`-`t` custom 1–6
- `z` root (all access)

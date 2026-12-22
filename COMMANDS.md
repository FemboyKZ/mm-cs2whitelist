# cs2whitelist Commands

Every command can be typed in chat (`!cmd`, or `/cmd` to hide the message) or run from the console as `mm_cmd`.
`wl` is short for `whitelist`: `!wl`, `!wl_add`.
The server console always has full access.

## Permissions

**Permission check order:**

1. Group overrides (`admin_groups.cfg`).
2. Global overrides (`cfg/cs2admin/admin_overrides.cfg`).
3. Default flag (below).

**If mm-cs2admin is not loaded:**

- Every command is restricted to the server console.

## Commands

| Chat                        | Console                    | Default flag | Description                                                                    |
| --------------------------- | -------------------------- | ------------ | ------------------------------------------------------------------------------ |
| `!whitelist`                | `mm_whitelist`             | `b` generic  | Open the menu. Shows the status without mm-cs2menus or from the server console |
| `!whitelist_status`         | `mm_whitelist_status`      | `b` generic  | Show whitelist status (enabled, counts, file)                                  |
| `!whitelist_list [page]`    | `mm_whitelist_list`        | `b` generic  | List the whitelist entries in the console, 50 to a page                        |
| `!whitelist_exist <entry>`  | `mm_whitelist_exist`       | `b` generic  | Check if a SteamID/IP/Steam group is whitelisted                               |
| `!whitelist_add [entry]`    | `mm_whitelist_add`         | `e` unban    | Add a SteamID/IP/Steam group to the whitelist                                  |
| `!whitelist_remove [entry]` | `mm_whitelist_remove`      | `e` unban    | Remove a SteamID/IP/Steam group from the whitelist                             |
| `!whitelist_reload`         | `mm_whitelist_reload`      | `h` convars  | Reload core.cfg, the whitelist file and the database's entries                 |
| `!whitelist_cache_clear`    | `mm_whitelist_cache_clear` | `h` convars  | Clear the per-map whitelist/rejection cache                                    |
| -                           | `mm_whitelist_version`     | console only | Print the plugin version                                                       |

With mm-cs2menus, `!whitelist_add` without an entry lists the players turned away this map and those on the server, and `!whitelist_remove` lists the entries.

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

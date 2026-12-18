# Admins, Bans, and Whitelist

NextGenM recognizes player identifiers:

- `account:<id>` - central or local account ID
- `name:<name>` - case-insensitive player name
- `ip:<address>` - network address

Account and name identifiers are protected by authentication. IP identifiers may represent shared networks.

## Configure admins

```toml
admins = ["account:12", "name:Benni", "ip:203.0.113.5"]
admin_password = "at-least-eight"
```

A player may use:

```text
/login at-least-eight
```

Admin login and subsequent session traffic are encrypted.

Temporary admins can be set from the server console:

```text
admin <player-id>
```

This permission lasts until the player leaves.

## Commands

| Command | Action |
|---|---|
| `kick <id\|name> [reason]` | Remove one player |
| `ban <id> [30m\|2h\|7d\|perm] [reason]` | Ban name and address of that player |
| `ban name:X ...` | Ban an exact name, including offline |
| `ban ip:... ...` | Ban an exact address, including offline |
| `unban <ip:...\|name:...\|#n>` | Remove a ban |
| `bans` | List active bans |
| `whitelist add\|remove <id\|identifier>` | Change the whitelist |
| `whitelist list` | List entries |
| `whitelist on\|off` | Enable or disable for this process lifetime |

## Persistent whitelist

```toml
whitelist = true
```

Whitelist entries persist in `data_dir/whitelist.json`. Admins remain allowed even when whitelist is enabled.

## Restricted resource commands

```lua
RegisterCommand('restartall', function(source)
    ExecuteCommand('restart *')
end, true)
```

The `true` argument allows the command only for admins and the server console.

## Persistence

| File | Content |
|---|---|
| `bans.json` | Active bans and expirations |
| `whitelist.json` | Whitelist identifiers |
| `accounts.json` | Local accounts |

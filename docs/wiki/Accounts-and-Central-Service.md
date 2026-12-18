# Accounts and Central Service

There are three account modes:

| Value | Behavior |
|---|---|
| `"central"` | Account managed centrally; server verifies a signed ticket |
| `"local"` or `true` | Account managed by the individual server |
| `"off"` or `false` | No account required |

## Central accounts

A central account is the same account across participating servers. The central store keeps account names and Argon2id password hashes. Game servers receive a signed ticket rather than a server password.

The login flow is:

1. The client derives a 32-byte key from the password with PBKDF2-HMAC-SHA256.
2. The central service verifies it against an Argon2id hash.
3. The central service issues an Ed25519-signed ticket.
4. The game server verifies the ticket with `central_key`.

The website sends the derived key, not the plain password. The central store never keeps the plain password.

## Local server accounts

With `accounts = "local"`, accounts are kept in `data_dir/accounts.json`.

- names contain 3–24 letters, digits, `_` or `-`,
- passwords are not stored,
- account IDs remain stable for saves and scripts,
- account names become player names,
- logging in twice ends the older session.

Modded central servers can set `character_names = true` so central account holders choose a first and last name for gameplay.

## Accounts disabled

`accounts = "off"` bypasses login. Scripts receive no stable account ID, and `account:` identifiers are unavailable. IP and name identifiers remain usable.

## Brute-force protection

- five login failures end the connection,
- ten wrong passwords in a row trigger a lock,
- the first lock lasts 30 seconds and later locks grow,
- central web sessions end when a password changes.

## Running `ngm-central`

See `deploy/central/README.md`.

The central service:

1. Stores accounts and server entries.
2. Uses UDP `27460` for console/game tickets.
3. Uses HTTP only for the website API.
4. Prints an Ed25519 `ticket_key` at startup.
5. Needs the public key in `OFFICIAL_CENTRAL_KEY` and game-server `central_key`.

Back up:

- `/var/lib/ngm-central/central.json`
- the signing private key or key file,
- nginx/TLS configuration.

If the signing key is lost, existing tickets become invalid and game servers need the new public key.

## Official server list

An owner account may add up to five server entries. Entries contain an ID, owner ID, public name, host, port and modded flag. Entries are administrative records; clients still send `QUERY` to verify a server is reachable.

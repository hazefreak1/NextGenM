# Security

## Principles

- Never log plain passwords or private keys.
- Encrypt every post-handshake session packet.
- Validate every packet and script input.
- Run resources only from trusted authors.
- Keep file paths inside resource boundaries.
- Limit UDP request rates and response sizes.

## Encryption

Session traffic uses X25519, HMAC-SHA256 and ChaCha20-Poly1305. Protected traffic includes:

- account login,
- chat,
- admin passwords,
- positions,
- net events,
- authentication proofs.

Observers can still see timing, size and that a client communicates with a server.

## Server key pinning

The server key is stored in `data_dir/server_key`. Loss or replacement warns clients. Compare a changed fingerprint with the server operator or server log before trusting it.

Back up:

```text
/var/lib/nextgenm/server_key
```

## Accounts

Plaintext passwords are never stored. Central accounts use Argon2id hashes of derived keys. Local accounts use server-side derived account keys and login challenges.

Brute-force limits include:

- connection failure after five wrong attempts,
- lockout after ten wrong attempts,
- growing lock duration.

## UDP validation

The server checks:

- magic,
- protocol version,
- session token,
- packet length,
- sequence,
- finite values,
- coordinate and speed ranges,
- replay counters,
- sender address for session packets.

Unauthenticated HELLO/QUERY traffic is limited per IP. HELLO and logo fetches are padded or restricted to prevent amplification.

## File security

Files require SHA-256 verification. One file is limited to 64 MiB. Download counts and per-player transfer speeds are limited.

Resource paths cannot escape their resource folder or configured storage.

## Lua security

Server Lua runs with server process privileges. Resources receive no direct socket API. Scripts stop after 2 seconds and have memory and event limits.

Client Lua is sandboxed without `io`, `os`, `require`, `dofile`, `loadfile`, network sockets or precompiled bytecode. It still receives local process privileges and should come only from trusted servers.

## Deployment

The systemd unit disables new privileges, namespace access, kernel access, writable executable memory and unrelated address families where configured.

Do not run as root. Restrict and back up account, ban, whitelist and server-key files.

## Reporting

Do not publish exploit details or credentials in a public issue. Follow `SECURITY.md` and the GitHub private security reporting flow.

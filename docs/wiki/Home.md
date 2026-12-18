# NextGenM Wiki

Welcome to the NextGenM documentation. This project is an open, FiveM-style multiplayer platform for GTA VI. It supports independent game servers, Lua resources, encrypted UDP networking, central or local accounts, a server list, and an in-progress PS5 launcher and payload.

> [!CAUTION]
> NextGenM is an unofficial fan project and is not affiliated with, endorsed by, sponsored by, or approved by Rockstar Games or Take-Two Interactive. Use only your own legally purchased copy of GTA VI. This repository contains no game files or game assets. Do not use the project with Rockstar Online services, to cheat, or to harm others.

## Start here

- [Quick Start](Quick-Start) - join a server or start your first server
- [Server Installation](Server-Installation) - Ubuntu/Debian, Docker, and manual installs
- [Server Configuration](Server-Configuration) - every server.toml option
- [Accounts and Central Service](Accounts-and-Central-Service) - central and local account modes
- [Admins, Bans, and Whitelist](Admins-Bans-and-Whitelist)
- [Server Scripting](Server-Scripting) - Lua resources and APIs
- [Client Scripting](Client-Scripting) - Lua that runs on players' clients
- [Network Protocol](Network-Protocol) - protocol v6, encryption, and file transfer
- [Architecture](Architecture) - components and boundaries
- [PS5](PS5) - launcher, payload, and current console support
- [Developing and Testing](Developing-and-Testing) - builds, CI, and contributions
- [Troubleshooting](Troubleshooting) - common failures
- [Security](Security) - threat model and reporting
- [FAQ](FAQ)

## What is implemented

| Area | Current state |
|---|---|
| Servers | Standard and modded server modes |
| Networking | UDP, protocol v6, reliable messages, encrypted sessions |
| Player sync | Position, facing, movement, vehicles, health, armour, weapon and aim state where supported |
| Server scripting | Lua 5.4 resources, events, commands, threads, exports and persistent KVP data |
| File delivery | Logos and resource files with SHA-256 checks, cache, packet-loss retries and download limits |
| Accounts | Official central accounts or accounts local to a server |
| Administration | Admins, kicks, bans, whitelist and server console |
| Official server list | Central account/server service and static website |
| PS5 | Launcher, payload, walking characters, vehicles and file support |
| Xbox/PC | Prepared through the shared C client; platform/game integration remains |

Server and client versions must generally be updated together when the protocol changes. Protocol v6 is not compatible with older v5 or earlier clients.

## Server types

**Standard servers** are one shared world. They do not execute resources and do not distribute resource files.

**Modded servers** include FiveM-like Lua resources, server and client scripts, data files and optional streamed content. Clients download and verify these files before joining the world.

## PS5 flow

The current PS5 entry point is the separate NextGenM launcher app:

1. The launcher loads or detects the NextGenM payload.
2. The player chooses a central/local account or continues without one.
3. The player selects a listed server or enters a server address.
4. The payload joins and downloads resources.
5. GTA VI starts in the selected server.

Starting GTA VI normally from the PS5 home screen remains single player.

## Repository layout

```text
protocol/       Protocol, reliable transport, encryption and tickets
server/         ngm-server and Lua scripting
central/        Central accounts and official server-list service
client/core/    Platform-neutral C99 client
client/platforms/  Desktop simulator, PS5 payload and PS5 launcher
deploy/         Installers, Docker, systemd units and example resources
docs/           Technical documentation and research
tools/          PS5 probing, redeployment and automation helpers
site/           Static GitHub Pages website
```

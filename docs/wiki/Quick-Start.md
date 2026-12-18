# Quick Start

## Join a server on PS5

1. Install the `PPSA99450` NextGenM launcher package.
2. Open the NextGenM tile on the PS5 home screen.
3. Sign in to a central account or continue without one.
4. Select a listed server or choose **+ Add server**.
5. Enter an IP address or domain and an optional port.
6. Complete the server account prompt if the server requires it.
7. Wait for "Preparing assets and scripts".
8. GTA VI starts after the payload has joined and prepared files.

Starting GTA VI normally remains plain single player.

## Install a standard server

Ubuntu/Debian with systemd:

```bash
curl -fsSL https://raw.githubusercontent.com/skbenni/NextGenM/main/deploy/install-standard.sh | sudo bash
```

This installs:

- `/opt/nextgenm/ngm-server`
- `/etc/nextgenm/server.toml`
- `/var/lib/nextgenm`
- the `nextgenm` systemd service

Open UDP port `27450` and forward it if your server is behind NAT:

```bash
sudo ufw allow 27450/udp
sudo nano /etc/nextgenm/server.toml
sudo systemctl restart nextgenm
journalctl -u nextgenm -f
```

## Install a modded server

```bash
curl -fsSL https://raw.githubusercontent.com/skbenni/NextGenM/main/deploy/install-modded.sh | sudo bash
```

Resources are stored under `/var/lib/nextgenm/resources`. A minimal resource has:

```lua
-- resources/example/fxmanifest.lua
fx_version 'cerulean'
game 'gta6'
server_script 'server.lua'
client_script 'client.lua'
files { 'data/*.json' }
```

```lua
-- resources/example/server.lua
RegisterCommand('hello', function(source)
    SendChatMessage(source, 'Server', 'Hello from NextGenM!')
end)
```

## Docker

Standard:

```bash
docker build -t nextgenm .
docker run -d --name nextgenm --restart unless-stopped \
  -p 27450:27450/udp \
  -v nextgenm-data:/var/lib/nextgenm \
  nextgenm
```

Modded:

```bash
docker build -t nextgenm-modded --build-arg NGM_MODE=modded .
docker run -d --name nextgenm --restart unless-stopped \
  -p 27450:27450/udp \
  -v nextgenm-data:/var/lib/nextgenm \
  nextgenm-modded
```

## Manual build

```bash
cargo build --release -p ngm-server
./target/release/ngm-server --print-config > server.toml
./target/release/ngm-server --config server.toml
```

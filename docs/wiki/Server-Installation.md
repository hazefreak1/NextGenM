# Server Installation

NextGenM game servers run on Linux and listen with UDP on port `27450` by default.

## Ubuntu/Debian installer

Standard:

```bash
curl -fsSL https://raw.githubusercontent.com/skbenni/NextGenM/main/deploy/install-standard.sh | sudo bash
```

Modded:

```bash
curl -fsSL https://raw.githubusercontent.com/skbenni/NextGenM/main/deploy/install-modded.sh | sudo bash
```

The installers:

- install `ngm-server` to `/opt/nextgenm`,
- create `/etc/nextgenm/server.toml`,
- create `/var/lib/nextgenm`,
- set up the `nextgenm` systemd service,
- open UDP `27450` in active ufw,
- switch an existing config between standard and modded modes.

To install a released version or build from source:

```bash
NGM_VERSION=v2.1.0 sudo -E bash deploy/install-standard.sh
NGM_FROM_SOURCE=1 sudo -E bash deploy/install-modded.sh
```

## Manual source build

```bash
cargo build --release -p ngm-server
./target/release/ngm-server --print-config > server.toml
# or:
./target/release/ngm-server --print-config-modded > server-modded.toml
./target/release/ngm-server --config server.toml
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

Mount a custom configuration with:

```bash
-v "$PWD/server.toml:/etc/nextgenm/server.toml:ro"
```

## Network

The server listens on `0.0.0.0:27450/udp` by default. IPv6 can be enabled with `bind = "::"`.

```bash
sudo ufw allow 27450/udp
```

Behind NAT, forward UDP port `27450` to the server's private address.

## systemd

```bash
sudo systemctl enable --now nextgenm
sudo systemctl status nextgenm
sudo systemctl restart nextgenm
journalctl -u nextgenm -f
```

The unit runs `/opt/nextgenm/ngm-server --config /etc/nextgenm/server.toml` as the `nextgenm` system user.

## Persisted files

Back up `/var/lib/nextgenm`, especially:

- `server_key`
- `accounts.json`
- `bans.json`
- `whitelist.json`
- `kvp/*.json`

Keeping `server_key` across migrations prevents all existing clients from seeing a changed server identity. Back up before changing or reinstalling the server.

## Updating

Server and PS5 payload should be updated together after protocol changes:

```bash
NGM_VERSION=vX.Y.Z sudo -E bash deploy/install-standard.sh
```

The server exposes a clear rejection for incompatible protocol, game, platform or account requirements.

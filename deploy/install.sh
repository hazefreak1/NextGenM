#!/usr/bin/env bash
# NextGenM server – install on Ubuntu/Debian (systemd).
#
# Two kinds of server, each with its own script:
#
#   STANDARD – everyone in one world, no scripts, nothing to download:
#     curl -fsSL https://raw.githubusercontent.com/skbenni/NextGenM/main/deploy/install-standard.sh | sudo bash
#
#   MODDED – Lua resources (like a FiveM server) and files clients download:
#     curl -fsSL https://raw.githubusercontent.com/skbenni/NextGenM/main/deploy/install-modded.sh | sudo bash
#
# This file does the work for both (NGM_MODE=standard|modded, default standard).
# From a cloned repo:  sudo ./deploy/install-standard.sh  or  sudo ./deploy/install-modded.sh
#
# Options (environment variables):
#   NGM_VERSION=v2.0.0   a specific release instead of the latest
#   NGM_FROM_SOURCE=1    build from source (installs Rust if needed)
set -euo pipefail

REPO="skbenni/NextGenM"
PREFIX=/opt/nextgenm
CONF_DIR=/etc/nextgenm
STATE_DIR=/var/lib/nextgenm
RES_DIR="$STATE_DIR/resources"
SERVICE=/etc/systemd/system/nextgenm.service
MODE="${NGM_MODE:-standard}"

die() { echo "Error: $*" >&2; exit 1; }
info() { echo "==> $*"; }

case "$MODE" in
  standard|modded) ;;
  *) die "NGM_MODE must be 'standard' or 'modded' (is '$MODE')" ;;
esac
[ "$(id -u)" -eq 0 ] || die "please run with sudo"
command -v systemctl >/dev/null || die "systemd is required"

# Run from a cloned repo? (When piped through bash there is no script file.)
SRC_ROOT=""
if [ -n "${BASH_SOURCE[0]:-}" ] && [ -f "${BASH_SOURCE[0]}" ]; then
  SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
  if [ -f "$SCRIPT_DIR/../Cargo.toml" ] && [ -d "$SCRIPT_DIR/../server" ]; then SRC_ROOT="$(cd "$SCRIPT_DIR/.." && pwd)"; fi
fi

TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT

BIN=""
EXAMPLES=""

get_binary() {
  local arch target url
  arch="$(uname -m)"
  case "$arch" in
    x86_64) target="x86_64-unknown-linux-gnu" ;;
    aarch64|arm64) target="aarch64-unknown-linux-gnu" ;;
    *) die "no ready-made package for architecture $arch – use NGM_FROM_SOURCE=1" ;;
  esac
  if [ -n "${NGM_VERSION:-}" ]; then
    url="https://github.com/$REPO/releases/download/$NGM_VERSION/ngm-server-$target.tar.gz"
  else
    url="https://github.com/$REPO/releases/latest/download/ngm-server-$target.tar.gz"
  fi
  info "downloading $url"
  curl -fsSL "$url" -o "$TMP/ngm.tar.gz" || return 1
  curl -fsSL "$url.sha256" -o "$TMP/ngm.tar.gz.sha256" || die "checksum missing in the release"
  (cd "$TMP" && echo "$(cut -d' ' -f1 ngm.tar.gz.sha256)  ngm.tar.gz" | sha256sum -c --quiet) || die "checksum does not match"
  tar -xzf "$TMP/ngm.tar.gz" -C "$TMP"
  [ -x "$TMP/ngm-server" ] || die "archive contains no ngm-server"
  BIN="$TMP/ngm-server"
  [ -d "$TMP/resources" ] && EXAMPLES="$TMP/resources"
  return 0
}

build_from_source() {
  local root="$SRC_ROOT"
  if [ -z "$root" ]; then
    command -v git >/dev/null || { apt-get update -q && apt-get install -yq git; }
    git clone --depth 1 "https://github.com/$REPO.git" "$TMP/src"
    root="$TMP/src"
  fi
  if ! command -v cargo >/dev/null; then
    info "installing build tools and Rust"
    apt-get update -q && apt-get install -yq build-essential curl
    curl -fsSL https://sh.rustup.rs | sh -s -- -y --profile minimal
    # shellcheck disable=SC1091
    . "$HOME/.cargo/env"
  fi
  info "building ngm-server (may take a few minutes)"
  (cd "$root" && cargo build --release -p ngm-server)
  BIN="$root/target/release/ngm-server"
  EXAMPLES="$root/deploy/resources"
}

if [ "${NGM_FROM_SOURCE:-0}" = "1" ]; then
  build_from_source
elif ! get_binary; then
  info "no ready-made release found – building from source"
  build_from_source
fi
if [ -z "$EXAMPLES" ] && [ -n "$SRC_ROOT" ]; then EXAMPLES="$SRC_ROOT/deploy/resources"; fi

info "installing a $MODE server to $PREFIX"
id nextgenm >/dev/null 2>&1 || useradd --system --no-create-home --shell /usr/sbin/nologin nextgenm
install -d -m 0755 "$PREFIX" "$CONF_DIR"
install -d -m 0755 -o nextgenm -g nextgenm "$STATE_DIR"
install -m 0755 "$BIN" "$PREFIX/ngm-server"

CONF="$CONF_DIR/server.toml"
if [ ! -f "$CONF" ]; then
  if [ "$MODE" = "modded" ]; then
    "$PREFIX/ngm-server" --print-config-modded > "$CONF"
    # resources live where the service may write (SaveResourceFile)
    sed -i "s|^resources_dir[[:space:]]*=.*|resources_dir = \"$RES_DIR\"|" "$CONF"
  else
    "$PREFIX/ngm-server" --print-config > "$CONF"
  fi
  info "config created: $CONF"
else
  current="$(sed -n 's/^[[:space:]]*mode[[:space:]]*=[[:space:]]*"\([a-z]*\)".*/\1/p' "$CONF" | head -1)"
  current="${current:-standard}"
  if [ "$current" != "$MODE" ]; then
    info "switching the existing config from $current to $MODE"
    if grep -q '^[[:space:]]*mode[[:space:]]*=' "$CONF"; then
      sed -i "s/^[[:space:]]*mode[[:space:]]*=.*/mode = \"$MODE\"/" "$CONF"
    else
      sed -i "1i mode = \"$MODE\"" "$CONF"
    fi
  else
    info "keeping existing config: $CONF"
  fi
  if [ "$MODE" = "modded" ] && ! grep -q '^[[:space:]]*resources_dir[[:space:]]*=' "$CONF"; then
    sed -i "1a resources_dir = \"$RES_DIR\"" "$CONF"
  fi
fi
chmod 0644 "$CONF"

if [ "$MODE" = "modded" ]; then
  install -d -m 0755 -o nextgenm -g nextgenm "$RES_DIR"
  if [ -z "$(ls -A "$RES_DIR" 2>/dev/null)" ] && [ -n "$EXAMPLES" ] && [ -d "$EXAMPLES" ]; then
    info "adding the example resources to $RES_DIR"
    cp -r "$EXAMPLES"/. "$RES_DIR"/
    chown -R nextgenm:nextgenm "$RES_DIR"
  fi
fi

if [ -n "$SRC_ROOT" ] && [ -f "$SRC_ROOT/deploy/nextgenm.service" ]; then
  install -m 0644 "$SRC_ROOT/deploy/nextgenm.service" "$SERVICE"
else
  curl -fsSL "https://raw.githubusercontent.com/$REPO/main/deploy/nextgenm.service" -o "$SERVICE"
  chmod 0644 "$SERVICE"
fi

PORT="$(sed -n 's/^[[:space:]]*port[[:space:]]*=[[:space:]]*\([0-9]\+\).*/\1/p' "$CONF" | head -1)"
PORT="${PORT:-27450}"
if command -v ufw >/dev/null && ufw status 2>/dev/null | grep -q "Status: active"; then
  info "opening UDP port $PORT in ufw"
  ufw allow "$PORT/udp" >/dev/null
fi

systemctl daemon-reload
systemctl enable --now nextgenm.service
systemctl restart nextgenm.service
sleep 1
systemctl --no-pager --lines=5 status nextgenm.service || true

cat <<MSG

NextGenM $MODE server running on UDP port $PORT.
  Config:   $CONF   (then: sudo systemctl restart nextgenm)
  Logo:     put a PNG next to the config and set logo = "logo.png"
  Logs:     journalctl -u nextgenm -f
  PS5:      open NextGenM on the home screen → + Add server → <IP-or-domain>:$PORT
Behind a router, forward UDP $PORT to this server.
MSG
if [ "$MODE" = "modded" ]; then
  cat <<MSG
  Resources: $RES_DIR  (one folder per resource with an fxmanifest.lua;
             guide: https://github.com/$REPO/blob/main/docs/SCRIPTING.md)
MSG
fi

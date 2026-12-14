#!/usr/bin/env bash
# NextGenM – install a MODDED server: Lua resources (scripts, like a FiveM server) and files clients download.
#
#   curl -fsSL https://raw.githubusercontent.com/skbenni/NextGenM/main/deploy/install-modded.sh | sudo bash
#
# or from a cloned repo:  sudo ./deploy/install-modded.sh
# Options: NGM_VERSION=v2.0.0 (a specific release), NGM_FROM_SOURCE=1 (build it).
# Running it on a server installed as the other kind switches the config over.
set -euo pipefail
export NGM_MODE=modded
if [ -n "${BASH_SOURCE[0]:-}" ] && [ -f "${BASH_SOURCE[0]}" ]; then
  dir="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
  if [ -f "$dir/install.sh" ]; then exec bash "$dir/install.sh"; fi
fi
curl -fsSL "https://raw.githubusercontent.com/skbenni/NextGenM/${NGM_REF:-main}/deploy/install.sh" | bash

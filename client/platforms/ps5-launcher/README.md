# NextGenM launcher (PS5 app)

A small PS5 app, title `PPSA99450`, that is the way into NextGenM Online.
Starting GTA VI from the home screen stays plain single player.

1. Open **NextGenM** on the home screen.
2. If the NextGenM payload is not running yet, the app sends its bundled
   `nextgenm.elf` to the ELF loader on port 9021.
3. If prompted, log in to or create a central account, or continue without
   one. Pick a server already in the list, or choose **+ Add server** and
   enter an IP address or domain (with an optional port). A server may ask
   for its own account after you connect. The list and login come from the
   payload (`ngm_menu`); the app draws them and passes the buttons on
   (protocol: `client/core/include/ngm_ipc.h`, port 27461 on 127.0.0.1).
4. "Preparing assets and scripts" shows the server's file download. When
   every file is there, the payload closes the app and starts GTA VI, which
   joins the server.

The app contains no game files. Server logos are downloaded and cached but
are not currently drawn by the launcher.

## Install

Needs: kstuff, an ELF loader on port 9021 and ShadowMountPlus.

1. Download `ps5-launcher-PPSA99450` from the release (or a CI run).
2. Copy the `PPSA99450` folder to `/data/homebrew/` on the console (FTP).
3. ShadowMountPlus registers it; the NextGenM tile appears on the home screen.

## Build

CI builds it (`ps5-launcher` job in `.github/workflows/ci.yml`):
`prepare.sh <nextgenm.elf>` fetches drakmor/ps5-native-app-boilerplate
(GPL-3.0) and patches it the same way skbenni/yapfast-ps5 does, then
`make app`.

`preview/preview.sh <dir>` renders the screens to BMP files on a Linux PC
against `preview/fake_payload.py`, without a console.

## Credits

The renderer, font data (Inter, SIL OFL 1.1), pad and memory code come from
skbenni/yapfast-ps5. The app frame is drakmor/ps5-native-app-boilerplate.

## Known issue

**Opening the app previously went straight back to the home screen and started
GTA VI** (seen on the console, 2026-12-14) if the payload had already joined a
server through `autoconnect.txt`. The fix in 2793d44 makes opening the app drop
that old connection; only a server selected after opening can start GTA VI.
This fix is **not yet tested on the console**. The normal launcher flow does
not require `autoconnect.txt`; it remains an optional direct-payload setting.

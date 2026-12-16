# NextGenM PC Launcher

The PC launcher is a native Windows desktop app built with Tauri 2. Its
frontend is the interactive server browser in `site/launcher.html`; the Rust
shell and updater live in `client/platforms/desktop/src-tauri/`. The web page
can also be opened in a regular browser as a UI fallback, but GitHub Releases
provide the installable app.

The interface uses a restrained dark palette, subtle violet accents, compact
server rows, a server details pane, and responsive layouts. Login and account
management use the same visual system. The public website uses matching
surfaces and typography without changing its server, release, or setup data.

## What works

- Login, registration, account status, and logout use the central account API
  and the same browser-side PBKDF2 key derivation as `site/account.html`. The
  password is never sent; the session token is held in the app's webview
  `sessionStorage`.
- The official server list is loaded from `ngm-central` (`GET /api/servers`).
  Refresh, search, server selection, Standard/Modded labels, and details work.
- Direct server entries and saved-server stars are stored in the app's
  `localStorage`. They are local to this Windows user and are not published or
  synced to other devices.
- Account settings and public server-list management open `site/account.html`.
- On launch, the native app checks the signed update manifest in the latest
  GitHub Release. If a newer version is available, Tauri downloads and installs
  it, then restarts the app. “Auf Updates prüfen” also runs a manual check.
- Once the signing key is configured, a tag release builds a Windows NSIS
  setup executable, signs its updater bundle, and uploads both the installer
  and `latest.json` to the GitHub Release. Until then the PC installer job is
  skipped, while the existing server and PS5 release assets continue to build.

The central HTTP list currently provides only `id`, `name`, `host`, `port`, and
`mode`; it does not report whether a game server is reachable. The UI displays
descriptions, icons, status, player counts, and ping only when those fields are
present in the server data. It does not probe the UDP game protocol or invent
missing server information.

## Intentionally not implemented

- Joining a game or starting GTA VI is unavailable. The launch control is
  disabled; the launcher does not search for or start game executables and
  includes no game files.
- There is no Vodka integration.
- There is no UDP server query or in-game connection.

The PC launcher is separate from the existing PS5 launcher.

## Build and run locally

Install Node.js 22+ and Rust stable, then from the launcher directory:

```sh
cd client/platforms/desktop
npm ci
npm run tauri -- icon src-tauri/icons/nextgenm.svg
npm run tauri dev
```

To build the Windows setup file on Windows:

```sh
npm run tauri build -- --bundles nsis
```

The NSIS `.exe` setup is produced on Windows. The installer uses a per-user
install and does not require administrator privileges. On Linux, Tauri's
WebKitGTK and system build prerequisites are also required to run the app; use
`npm run tauri build -- --no-bundle` there for a local binary check.

The **Windows Installer** GitHub Actions workflow can also be started manually
from the Actions tab. It builds the NSIS setup on a Windows runner and uploads
the `.exe` as the `NextGenM-Windows-Installer` workflow artifact for 30 days.
This standalone build does not publish a GitHub Release. Automatic updates
require the signed Release workflow and its configured Tauri signing key.

The static browser fallback can be served from the repository root with:

```sh
python3 -m http.server 8092 -d site
```

Open `http://localhost:8092/launcher.html`. It provides the same server and
account UI, but automatic updates are available only in the native desktop
app.

## Enable signed GitHub updates

Tauri verifies update signatures against the public key embedded in
`src-tauri/tauri.conf.json`; the corresponding private key must stay in GitHub
Actions secrets and must never be committed. Before publishing the first
launcher release:

1. Generate a signing key once and keep it safe:

   ```sh
   cd client/platforms/desktop
   npm run tauri signer generate -- -w ~/.tauri/nextgenm.key
   ```

2. Replace `REPLACE_WITH_TAURI_SIGNER_PUBLIC_KEY` in
   `src-tauri/tauri.conf.json` with the generated public key.
3. Add the private key to the repository's Actions secrets:

   ```sh
   gh secret set TAURI_SIGNING_PRIVATE_KEY < ~/.tauri/nextgenm.key
   gh secret set TAURI_SIGNING_PRIVATE_KEY_PASSWORD
   ```

   Enter the password used when generating the key. If the key has no password,
   the password secret can be omitted.
4. Commit the public-key change before tagging a release. The release workflow
   warns and skips the PC installer job if either signing value is missing;
   server and PS5 release assets can still publish.

The same signing key must be retained for all future releases. Rotating it
without first shipping an app that trusts the new public key will prevent
existing installations from accepting updates.

Keep the version in `src-tauri/tauri.conf.json`, `src-tauri/Cargo.toml`, and
`package.json` aligned with the release tag (for example `2.0.1` for `v2.0.1`).
The updater only installs a strictly newer semantic version. To rebuild an
existing tag after setting the signing key, run the **Release** workflow
manually and select that tag.

The updater reads:

```text
https://github.com/skbenni/NextGenM/releases/latest/download/latest.json
```

It accepts only Tauri-signed update bundles. The public website uses `config.js`
for the central account API; the desktop app bundles that same configuration.
For local account development, point the API to a service whose CORS allowlist
includes the browser origin.

## Project files

- `client/platforms/desktop/src-tauri/`: Tauri app, native update command,
  Windows bundle settings, and GitHub updater endpoint.
- `client/platforms/desktop/package.json`: local Tauri CLI.
- `.github/workflows/release.yml`: signed Windows setup and update-manifest
  publication for version tags.
- `.github/workflows/windows-installer.yml`: manually triggered Windows setup
  build artifact, independent of release signing.
- `site/launcher.html`, `site/launcher.css`, and `site/launcher.js`: shared
  launcher UI and behavior.
- `site/account.html`, `site/account.css`, and `site/account.js`: account,
  authentication, and public server management.
- `site/index.html` and `site/style.css`: public server directory, downloads,
  setup instructions, and release notes.
- `site/common.js` and `site/config.js`: shared account API/key derivation and
  API origin.

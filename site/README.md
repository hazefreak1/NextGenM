# Website

Static site for GitHub Pages (`.github/workflows/pages.yml` publishes this
folder on every push to `main`). Downloads and changelogs come live from the
GitHub releases. Accounts and the official list come from `ngm-central`:
put its HTTPS address into `config.js` (`api`) once it runs. Until then the
account page says that accounts aren't open yet.

The interactive PC launcher is `launcher.html`, embedded in the native Tauri
app and also available as a browser fallback. It uses the same central account
API as `account.html`; manually added servers and favorites are stored locally.
Windows installers and signed update manifests are published with tagged
GitHub releases. Starting GTA VI and Vodka integration are not implemented;
see [PC launcher documentation](../docs/PC-LAUNCHER.md).

Test locally: `python3 -m http.server 8092 -d site`, then start
`ngm-central --http 127.0.0.1:8091 --origin http://localhost:8092` and set
`api` to `http://127.0.0.1:8091`.

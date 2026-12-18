# NextGenM Wiki Sources

These files are the English documentation source for the NextGenM GitHub Wiki.

## Enable and publish the Wiki

The repository Wiki feature is enabled, but GitHub does not create its Wiki Git repository until the first page exists.

1. Open the repository **Settings → General → Features** and make sure **Wikis** is enabled.
2. Open the **Wiki** tab and create a first page named `Home`. It can contain placeholder text; the sync workflow will replace it.
3. Create a classic personal access token with repository access that includes Wiki write access, then add it under **Settings → Secrets and variables → Actions** as `WIKI_TOKEN`.
4. Run the **Synchronize GitHub Wiki** workflow from **Actions**, or push a later change to `docs/wiki/`.

The workflow publishes these Markdown files to `https://github.com/skbenni/NextGenM/wiki`. `README.md` in this folder is only setup documentation and is not published as a Wiki page.

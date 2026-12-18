# Contributing to NextGenM

Thank you for helping improve NextGenM. Bug fixes, tests, documentation,
platform ports, protocol work, server features, and PS5 development are all
welcome.

Please follow the [Code of Conduct](CODE_OF_CONDUCT.md). For security issues,
use the private reporting process in [SECURITY.md](SECURITY.md), not a public
issue.

Please keep in mind that NextGenM is an unofficial fan project. Do not add
game files, extracted game assets, copyrighted source, secrets, keys, or
instructions for obtaining GTA VI illegally. Use legally obtained game copies
and test only with systems and servers you are authorized to use.

## Before you start

Read:

- [README.md](README.md) for the project and build overview
- [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) for component boundaries
- [docs/PROTOCOL.md](docs/PROTOCOL.md) before changing network packets
- [docs/SCRIPTING.md](docs/SCRIPTING.md) before changing Lua resources or APIs
- [CHANGELOG.md](CHANGELOG.md) for the current and previous behavior

For a significant protocol, security, cross-platform, or public API change,
open an issue before implementation so the design and compatibility impact can
be discussed.

## Development setup

The primary host development environment is Linux or another POSIX system.

Prerequisites for the Rust and C parts:

- Rust stable, with `rustfmt` and `clippy`
- CMake 3.16 or newer
- A C99 compiler such as GCC or Clang
- Python 3 for test and helper scripts
- `curl` for the end-to-end test and helper downloads

Optional tools:

- `shellcheck` for shell scripts
- `make` and the PS5 payload SDK for PS5 payload builds
- `.NET 8 SDK`, `clang`, `lld`, and `llvm` for the launcher build

Install the Rust components if needed:

```sh
rustup toolchain install stable
rustup component add rustfmt clippy --toolchain stable
```

## Repository layout

- `protocol/` - versioned Rust protocol implementation
- `server/` - `ngm-server` and server Lua scripting
- `central/` - central account and server-list service
- `client/core/` - portable C99 client code
- `client/platforms/desktop-sim/` - desktop test client
- `client/platforms/ps5/` - PS5 payload
- `client/platforms/ps5-launcher/` - native PS5 launcher
- `deploy/` - server installation scripts and example resources
- `docs/` - architecture, protocol, scripting, and research documentation
- `scripts/` - interoperability and network test helpers
- `tools/` - local PS5 and debugging utilities

The server and protocol are in Rust; the shared game-facing client is in C.
Platform code belongs outside `client/core` whenever it depends on a console,
game API, socket implementation, or platform SDK.

## Building and testing

Run the smallest relevant checks while developing, then run the full host suite
before submitting a pull request.

### Rust

```sh
cargo fmt --all -- --check
cargo clippy --all-targets -- -D warnings
cargo test --all
cargo build --release -p ngm-server -p ngm-central
```

Fix all warnings from `cargo clippy --all-targets -- -D warnings`; do not
suppress a warning unless it is specific to existing or externally generated
code.

### C client

```sh
cmake -S client -B client/build -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_C_FLAGS="-Werror"
cmake --build client/build
ctest --test-dir client/build --output-on-failure
```

For a normal host build, omit `-Werror` only if the project is not yet under
the CI compiler settings:

```sh
cmake -S client -B client/build
cmake --build client/build
```

### Interoperability test

The interoperability script exercises Rust and C together, including standard
and modded servers, encrypted sessions, downloads with 20 percent packet loss,
accounts, and the central account server.

```sh
scripts/interop-test.sh target/release/ngm-server \
  client/build/ngm-sim target/release/ngm-central
```

Always use the script from the repository root.

### Shell scripts

```sh
shellcheck deploy/install.sh deploy/install-standard.sh \
  deploy/install-modded.sh scripts/interop-test.sh
```

### PS5 sources

To syntax-check the PS5 C sources against the host compiler:

```sh
gcc -std=c99 -D_DEFAULT_SOURCE -Wall -Werror -fsyntax-only \
  -Iclient/core/include client/platforms/ps5/*.c
```

The payload and launcher may require proprietary or external SDK components.
Do not commit SDK files or downloaded third-party source to this repository.
The CI build also fetches the PS5 payload SDK and relevant third-party tools;
use the workflow only as a build reference where those dependencies are
required.

## Making a change

1. Create a branch from `main`.
2. Keep the change focused. Separate unrelated cleanup from behavior changes.
3. Follow the existing Rust, C, Lua, shell, and documentation conventions.
4. Add or update tests for behavior that is fixed or newly introduced.
5. Update directly related documentation and the `Unreleased` section of
   `CHANGELOG.md` when user-visible behavior changes.
6. Run the relevant checks and inspect the final diff before opening a PR.

Suggested commit format:

```text
component: short imperative summary

Optional detail about why the change is needed.
```

Examples:

```text
protocol: reject mismatched packet versions
ps5: retry character creation after game restart
server: validate resource download paths
docs: clarify central account setup
```

## Code expectations

- Keep protocol changes backward compatibility and versioning in mind.
- Every packet, packet field, and server/client assumption should be validated
  for length, range, state, and type.
- Preserve platform-neutral behavior in `client/core`; keep game offsets and
  native calls in platform implementations.
- Keep Lua resource code sandboxed and avoid exposing direct network access.
- Do not log passwords, account keys, tickets, server secrets, or private data.
- Check that file and resource paths cannot escape their configured directory.
- Do not make network changes "only in one implementation"; Rust and C protocol
  behavior must stay interoperable.
- Add tests where loss, replay, encryption, malformed input, or state changes
  could otherwise hide regressions.

## Protocol changes

Protocol changes require special review.

- Document the packet or state change in `docs/PROTOCOL.md`.
- Update both Rust and C implementations when they share the behavior.
- Add interoperability coverage under `scripts/interop-test.sh` or the
  relevant unit tests.
- Increase the protocol version when a change makes old clients or servers
  unable to exchange packets safely.
- Update `CHANGELOG.md` and the status documentation if release compatibility
  changes.

Do not weaken encryption or authentication to make a test or platform pass.

## Documentation and research changes

- Keep documentation factual and identify unverified claims as hypotheses.
- Use current code paths and exact file names in examples.
- Record evidence, source, and test status for console or game-research notes.
- Keep third-party licensing and attribution accurate.
- Do not commit raw dumps, proprietary SDK artifacts, or game assets.

## Pull requests

Before submitting:

- Fill in the issue or bug context, intended behavior, and test coverage.
- Link related issues with `Fixes #123` or `Closes #123` only when the PR fully
  resolves the issue.
- Include screenshots or logs for UI or console behavior when useful.
- State which checks you ran and whether a real PS5 test is pending.
- Keep generated files and build directories out of the diff.

Pull requests are more likely to be accepted when they include focused tests,
document compatibility impact, and do not introduce unrelated behavior.

## Reporting bugs

Use the bug report issue template and include:

- Component and build/release version
- Platform and game/build version
- Configuration that is safe to share
- Exact steps to reproduce
- Expected and actual behavior
- Relevant logs, with passwords and secrets removed

## Security issues

Do not publish secrets or exploitable details in a public issue. Report security
bugs privately to the maintainers through GitHub's security reporting if
available for the repository. Include a minimal reproduction and affected
component, version, and configuration. Never include live credentials or other
users' data in a report.

## License

By contributing, you agree that your contribution is licensed under the
repository's [MIT License](LICENSE), subject to the additional third-party
conditions documented in `README.md`. Only submit code and assets you have the
right to distribute.

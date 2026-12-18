# Developing and Testing

## Prerequisites

- Rust stable with rustfmt and clippy
- C99 compiler
- CMake 3.16+
- Python 3
- curl

Optional:

- PS5 payload SDK
- clang/lld/LLVM
- .NET 8 for the launcher
- shellcheck

## Rust

```bash
cargo fmt --all -- --check
cargo clippy --all-targets -- -D warnings
cargo test --all
cargo build --release -p ngm-server -p ngm-central
```

## C client

```bash
cmake -S client -B client/build \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_C_FLAGS="-Werror"
cmake --build client/build
ctest --test-dir client/build --output-on-failure
```

## Interop test

```bash
scripts/interop-test.sh target/release/ngm-server \
  client/build/ngm-sim target/release/ngm-central
```

The test covers standard/modded servers, central accounts, encryption, file transfer with 20 percent packet loss, and interop between Rust and C.

## Desktop simulator

```bash
./client/build/ngm-sim menu 127.0.0.1 Tester
./client/build/ngm-sim join 127.0.0.1 Lucia --platform ps5
./client/build/ngm-sim query play.example.com --logo logo.png
./client/build/ngm-sim join 127.0.0.1 Lucia --cache ./cache \
  --chat "/players" --chat "Hi" \
  --event assets-demo:hello "Hello"
```

## PS5 source syntax

```bash
gcc -std=c99 -D_DEFAULT_SOURCE -Wall -Werror -fsyntax-only \
  -Iclient/core/include client/platforms/ps5/*.c
```

## CI

CI runs:

- Rust formatting and clippy
- Rust tests
- CMake build and C tests
- end-to-end interop
- PS5 C syntax checks
- shellcheck
- PS5 payload build
- launcher and UI preview build

## Pull requests

Before opening a pull request:

1. Create a focused branch.
2. Add or update tests.
3. Update `CHANGELOG.md` for user-visible behavior.
4. Document protocol changes in `docs/PROTOCOL.md`.
5. Do not commit secrets, game files or SDK artifacts.
6. Run relevant checks and inspect the final diff.

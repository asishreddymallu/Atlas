# Running Tests

Atlas uses [GoogleTest](https://github.com/google/googletest) for unit testing, integrated with CMake/CTest. Two test targets are available:

- **`atlas_test`** — plain test build, no instrumentation. Use this for everyday local testing.
- **`atlas_test_cov`** — same test suite, built with coverage instrumentation (`--coverage`), plus a `coverage` target that generates an HTML report via [`gcovr`](https://gcovr.com/).

Both targets are produced from a single configure step; you choose which one to build/run afterward.

## Prerequisites

- CMake 3.24+
- Ninja
- A GCC- or Clang-style compiler (coverage instrumentation requires this — see [Notes](#notes))
- [`gcovr`](https://gcovr.com/) on your `PATH` (only required if configuring with `ENABLE_COVERAGE=ON`)

## Configure

Both test targets live under the same configure preset:

```sh
cmake --preset test
```

## Running tests (no coverage)

```sh
cmake --build --preset test-only
ctest --preset test-only
```

This builds and runs `atlas_test` only — the fast path for everyday local test runs.

## Run ctest serially

Run the suite one test at a time (plain `ctest`, no `-j`). The suite has 4,363 tests and
takes about 10 minutes serially (608 s on final/metrics); all of them pass.

Under `ctest -j` the GUI tests flake (`Pipelines/TimingGridGui.*`, `Models/TimingGridJump.*` and the other GUI suites).
Every test process runs in `test/` and shares `test/vm_state/temp.asm`: a Run writes the
editor's text there and assembles it back, so another process's program can land in between
(known_issues 150). Serial runs are clean.

## Running tests (with coverage)

```sh
cmake --build --preset test-coverage
ctest --preset test-coverage
```

This builds and runs `atlas_test_cov`, whose CTest test names are prefixed with `cov_` so they don't collide with the plain suite's test names.

### Generating the HTML coverage report

The `coverage` target runs the instrumented test suite via CTest and then invokes `gcovr` to produce an HTML report:

```sh
cmake --build build/coverage --target coverage
```

The report is written to `build/coverage/coverage/index.html`.

## Build options

Set via `-D<OPTION>=ON|OFF` at configure time, or in `CMakePresets.json`:

| Option              | Default | Description                                      |
|---------------------|---------|---------------------------------------------------|
| `DISABLE_GUI`        | `ON`    | Disable GUI components during tests               |
| `VM_DEBUG_PRINTS`     | `OFF`   | Enable debug prints in the VM during tests        |
| `ENABLE_COVERAGE`     | `OFF`   | Build the `atlas_test_cov` target and `coverage` target |
| `ATLAS_TSAN`          | `OFF`   | Build with ThreadSanitizer (`-fsanitize=thread`); see below |

## Race detector (ThreadSanitizer)

A Run steps the processor on a worker thread while the window reads registers, memory,
caches and counters on the UI thread (known_issues 63). Those reads take the processor's
state guard (`src/processor/state_lock.h`). The `StateRace` tests do what the window does
during a Run, for a fixed time; in an ordinary build a race rarely shows, so they are
evidence under ThreadSanitizer. `ATLAS_TSAN` adds only a compiler and linker flag, no
library. Use a separate tree, and build only the test binary:

```sh
cmake -S . -B build-tsan -G Ninja -DENABLE_TESTS=ON -DATLAS_TSAN=ON -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build-tsan --target atlas_test -j 4
ctest --test-dir build-tsan -R 'StateRace|StateLock' --output-on-failure
```

A report fails the test: ThreadSanitizer exits with status 66 when it found a race. To read
the reports in full, run the binary from `test/` (the working directory the tests need):

```sh
cd test && ../build-tsan/test/atlas_test --gtest_filter='*StateRace*'
```

Before the fix, `UiReadsDuringARun` produced 42 reports on three models (register reads,
the memory map, the PC and the counters); after it, none. A TSan build is several times
slower and needs more memory: build it with few jobs, and not while the suite runs.

## Notes

- Coverage instrumentation (`--coverage`) requires GCC or Clang; configuring with `ENABLE_COVERAGE=ON` on another compiler will fail with a clear error.
- If you're on Windows with a Qt-bundled MinGW toolchain, confirm it actually ships `libgcov.a` before relying on coverage builds — some trimmed-down distributions omit it. You can check with:
  ```sh
  g++ -print-file-name=libgcov.a
  ```
  A real path back means it's present; the bare filename echoed back means it isn't found.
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
- Noto Sans as the default sans-serif font (`fc-match sans-serif`; the `fonts-noto-core` package on Ubuntu). It is the default on Ubuntu 26.04 and Fedora. A few layout tests pin sizes measured with it: with DejaVu Sans, `ProfilerLayout.TheWindowsMinimumSizeIsNoLargerThanBefore` sees an 826-pixel-wide window instead of 762. CI checks the font before it builds.

## Configure, build and run (Linux)

The quickest way, which builds `build-tests/` and prints total / passed / failed:

```sh
./scripts/test.sh
```

Or with the Linux presets, which use the system Qt and no hard-coded paths:

```sh
cmake --preset linux-test
cmake --build --preset linux-test
ctest --preset linux-test
```

This builds the application, the CLI and `atlas_test` in `build-linux/linux-test/`, and
runs the suite 8 tests at a time.

## Windows presets

The `windows-*` presets come from Kites and hard-code Qt 6.9.2 and MinGW 13.1 under
`D:/Qt`. They are only offered on Windows, and they were not tested for Atlas.
Both test targets live under the same configure preset:

```sh
cmake --preset windows-test
cmake --build --preset windows-test-only
ctest --preset windows-test-only
```

This builds and runs `atlas_test` only.

## Run ctest in parallel

`ctest --test-dir build-tests -j 8` runs the whole suite in about 2 minutes (107 s on
fix/tests, a 24-thread machine), against about 14 minutes serially (813 s). Serial `ctest`
still works. `scripts/test.sh` and the `linux-test` preset run 8 at a time.

ctest runs every test as its own process, in `test/`. `test_main.cpp` gives each process its
own `vm_state/` (the editor's program in `temp.asm`, the dumps, `config.ini`) and its own
temporary directory, inside the settings sandbox it creates and removes
(`globals::setStateRoot()`, and `TMPDIR`). Before that, every process shared `test/vm_state/`:
under `-j`, one process could rewrite `temp.asm` between another's write and its read, and the
GUI tests failed at random, 2 or 3 a run (known_issues 150). `TestIsolation.*` checks the
per-process directories.

## Running tests (with coverage)

With the Windows presets:

```sh
cmake --build --preset windows-test-coverage
ctest --preset windows-test-coverage
```

This builds and runs `atlas_test_cov`, whose CTest test names are prefixed with `cov_` so they don't collide with the plain suite's test names.

### Generating the HTML coverage report

The `coverage` target runs the instrumented test suite via CTest and then invokes `gcovr` to produce an HTML report:

```sh
cmake --build build/windows-coverage --target coverage
```

The report is written to `build/windows-coverage/coverage/index.html`.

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
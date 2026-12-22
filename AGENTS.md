# Atlas Agent Context & Guidelines

## Project Overview
- **Project**: Atlas — RISC-V computer architecture teaching platform forked from Kites v1.1.8 (commit `7ddb6f3`, MIT); see `NOTICE.md` and `docs/CHANGES_FROM_KITES.md`.
- **Tech Stack**: C++20, Qt6 (6.9.2 or newer), CMake, Ninja.
- **Platform**: Ubuntu 26.04 (GCC 15, Qt 6.10). CI builds and tests on ubuntu-24.04 with Qt 6.9.2 (`.github/workflows/ci.yml`).

## Standard Build Commands
- **Application Build**:
  ```bash
  cmake -S . -B build -G Ninja && cmake --build build
  # Or use the helper script:
  ./scripts/build.sh
  ```
  Binaries generated: `build/Atlas` (GUI) and `build/atlas-cli` (CLI).

- **Test Build and Execution**:
  ```bash
  cmake -S . -B build-tests -G Ninja -DENABLE_TESTS=ON && cmake --build build-tests && ctest --test-dir build-tests --output-on-failure
  # Or use the helper script (prints: total / passed / failed):
  ./scripts/test.sh
  ```
  Test binary: `build-tests/test/atlas_test`.
  > **Note**: Run tests via `ctest --test-dir build-tests` (or `./scripts/test.sh`). Do not run `atlas_test` directly from the repo root because tests load files via relative path `"../examples/..."` (~100 occurrences); CTest properly executes them with working directory `test/` configured by `gtest_discover_tests`.

## Development Rules & Constraints
1. **One feature per branch**: Keep logical changes isolated on designated topic branches.
2. **One commit per working change**: Atomic, well-explained commits.
3. **Continuous verification**: Build and run tests via `ctest --test-dir build-tests` after every change.
4. **Core logic isolation**: Do NOT modify simulator core logic (RVSS/RV5S models, cache hierarchy, assembler semantics) during UI tasks unless explicitly requested.
5. **Clean compiler output**: New code must be warning-free under `-Wall -Wextra`.
6. **Naming**: The project was renamed to Atlas in the `final/atlas` rebrand. Use `Atlas` for namespaces, identifiers, targets and user-facing text. Kites is named where Atlas credits it (MIT): `LICENSE.md`, `NOTICE.md`, `README.md`, `CHANGELOG.md`, `docs/CHANGES_FROM_KITES.md`, `docs/TESTING.md` (the `windows-*` presets come from Kites) and `docs/audit/**`. The changes document's filename may also appear in `scripts/make_submission.sh`, `scripts/verify_submission.sh`, the `README_SUBMISSION.md` they generate, and `docs/README.md`.
7. **Dependency discipline**: Always ask the user before introducing any new external dependencies or libraries.
8. **Safety & Non-destructive operations**: Never execute destructive git commands (`git push`, `git reset --hard`, `git clean`) or delete files outside build directories without explicit user confirmation.

## Known Baseline Issues & Verified Facts
1. **Test Suite Status & Harness Resolution**:
   - Test count: run `./scripts/test.sh`, which prints total / passed / failed (`ctest --test-dir build-tests -N` lists them). The README's "Test" section has the count at the last release. Every test must pass, and none is disabled.
   - Each test process has its own `vm_state/` and temporary directory, so `ctest -j` is safe (known_issues 150, `docs/TESTING.md`).
   - *Harness Root Cause 1*: `test/test_main.cpp` originally lacked a `QApplication`. Constructing any RVSS/RV5S processor builds a `QGraphicsScene`, which crashed with `SIGSEGV` when uninitialized in headless environments. Fixed with an offscreen headless `QApplication` in `test_main.cpp`.
   - *Harness Root Cause 2*: Tests open `"../examples/..."` (~100 occurrences), requiring execution with working directory set to `test/`. CTest sets this automatically via `gtest_discover_tests` `WORKING_DIRECTORY`.
2. **Windows Header Portability**: `test/test_main.cpp` originally included `<windows.h>` unconditionally. Guarded with `#ifdef _WIN32 ... #endif` on Linux.
3. **`getDiagnostics` removed (E8)**: its body was commented out, with no return statement (`-Wreturn-type` plus two `-Wunused-parameter`), and it had zero callers. It was deleted; the assembler corpus is byte-identical.
4. **Build Warnings**: 23 compiler and linker warning lines under GCC 16 on Fedora 44 (detailed in `docs/audit/baseline_warnings.txt`).
5. **Disabled Tests (none remaining, of 18; Phase 1c)**:
   - E8 re-enabled the 8 commented-out pipeline `TEST`s and the 4 `#if 0` replacement-policy tests (see `docs/audit/disabled_tests.md`).
   - Phase 1c re-enabled the last 5. The 3 FP hazard tests in `test/rv5s_f_extension_test.cpp` passed as they were. The 2 in `test/pseudo_inst_test.cpp` passed once the custom pseudo-instruction expander was fixed (known_issues 8) and their expected strings were written in the `", "` form the expander writes.

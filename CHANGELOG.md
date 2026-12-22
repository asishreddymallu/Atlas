# Changelog

All notable changes to Atlas. The format follows
[Keep a Changelog](https://keepachangelog.com/en/1.1.0/), and the version
numbers follow [Semantic Versioning](https://semver.org/). The numbers in
parentheses are entries in [docs/audit/known_issues.md](docs/audit/known_issues.md),
which has the evidence and the tests for each.

## [1.1.0] - 2026-12-22

Correctness fixes found in the audit of the fork, a parallel-safe test suite,
continuous integration, and repository hygiene. Pull requests
[#1](https://github.com/asishreddymallu/Atlas/pull/1) (assembler),
[#2](https://github.com/asishreddymallu/Atlas/pull/2) (runtime),
[#3](https://github.com/asishreddymallu/Atlas/pull/3) (tests) and
[#4](https://github.com/asishreddymallu/Atlas/pull/4) (hygiene and release).

### Added
- `ebreak` pauses a Run like a breakpoint, after it retires, and the status
  says `Paused at ebreak (line N)`; the `atlas-cli` REPL returns to its prompt
  on a breakpoint or an `ebreak`, and the next `run` goes on (120, 167).
- A pause on an instruction that an older branch or jump may flush says so:
  `Paused at line N (fetched; may be flushed by the branch)` (168).
- `cycle`, `instret`, `rdcycle`, `rdinstret` and numeric CSR addresses for the
  CSRs Atlas models; writes to read-only CSRs are rejected (117).
- Continuous integration (`.github/workflows/ci.yml`): every push and pull
  request to `main` builds Atlas and runs the whole suite on ubuntu-24.04
  with Qt 6.9.2. The README shows its status.
- `docs/CHANGES_FROM_KITES.md`: what came from Kites and what Atlas adds.
- The README's demo GIF, made by `scripts/make_demo_gif.sh` with the capture
  tool in `tools/demo_capture/` (built only with `-DATLAS_DEMO_CAPTURE=ON`).
- `-DATLAS_TSAN=ON` builds with ThreadSanitizer (`docs/TESTING.md`).

### Fixed
- Assembler:
  - `ebreak` assembles to `0x00100073`; it was a CSR instruction (120).
  - `fence`, `fence.i` (also spelled `fence_i`), `fmv.x.s` and `fmv.s.x`
    assemble (54, 55, 141).
  - A parse error keeps the parser's message instead of "Could not open the
    file." (59, 69).
  - `li` accepts -2^63 to 2^64 - 1 and reports anything else as out of range;
    a literal past 64 bits no longer escapes as a bare "stoull" (2).
  - A custom pseudo-instruction written with `", "` expands (8).
  - The timing grid, the trace JSON and the Disassembly view show loads,
    stores and `jalr` as written, `lw x3, 0(x1)` and `sw x2, 0(x1)`, as the
    datapath does; they showed `lw x3, x1, 0` and `sw x1, x2, 0` (178).
- Processors and caches:
  - `fence.i` makes stores to code visible: it writes the L1 data cache back,
    invalidates the instruction cache, and flushes and refetches the
    pipeline (162).
  - Undo rewinds the caches and main memory exactly; it used to double the
    cache counters (83).
  - Undo of an `ecall` read gives the input back, so stepping it again no
    longer hangs (112).
  - The single-cycle processor keeps its exit status after an exit `ecall`
    (161).
  - A data race between the window and the simulation thread: a state lock
    now guards what the window reads during a run (63).
- Window:
  - A breakpoint after a flushing instruction pauses once on every pipeline
    (165).
  - A breakpoint after a custom pseudo-instruction that expands to several
    lines pauses on its own line (170); the pause, the stage labels on the
    Input pane and the editor cursor's stage selection use the lines you
    wrote, not expanded lines (171).
  - A Step clicked as a run pauses waits for the pause instead of being lost.
  - The run status comes back after Undo, Redo and a Step held for input.
- Examples: `cache_test_simple.asm`, `cache_test_2.s` and
  `custom_policy_lfu_read_1000.s` end; every example now ends within 40,000
  cycles on all five models (134, 166).
- Build: no CMP0135 warning from the GoogleTest download, and no AutoUic
  "layoutWidget already in use" warning.

### Changed
- The test suite went from 4,363 to 4,785 tests, all passing, none disabled.
  Each test process has its own state and temporary directories, so
  `scripts/test.sh` runs them 8 at a time: about 2 minutes instead of about
  14 (150).
- The Windows-only CMake presets are named `windows-*` and are offered only
  on Windows; Linux uses `linux-test`, `linux-debug` and `linux-release`.
- The release packages are built on ubuntu-24.04 (was 22.04), so the Linux
  packages need glibc 2.39 or newer: Ubuntu 24.04, Debian 13, Fedora 40 or
  later. The release workflow runs on `v*` tags (and by hand), no longer on
  the `final/*` branches.
- Build scripts build with 6 jobs, so a laptop does not run out of memory.

### Removed
- The dead `ProfilerEditor::heatColor()` (1).

### Known issues
Open issues, among them 163, 164 and 172-177, are listed in
[docs/FUTURE_WORK.md](docs/FUTURE_WORK.md).

## [1.0.0] - 2026-11-24

The first Atlas release, forked from [Kites](https://github.com/hghit-harshit/Kites)
v1.1.8: the pipeline timing grid and execution trace, the processor diagram
work, the profiler metrics, the Cache Lab, reordering suggestions, the editor
and ribbon, and Linux and Windows packages. See
[docs/CHANGES_FROM_KITES.md](docs/CHANGES_FROM_KITES.md).

[1.1.0]: https://github.com/asishreddymallu/Atlas/compare/v1.0.0...v1.1.0
[1.0.0]: https://github.com/asishreddymallu/Atlas/releases/tag/v1.0.0

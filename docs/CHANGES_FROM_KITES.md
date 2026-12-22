# Changes from Kites

Atlas began as a fork of [Kites](https://github.com/hghit-harshit/Kites) v1.1.8
by hghit-harshit, at commit `7ddb6f3`. Kites is MIT-licensed; its copyright and
permission notice are kept in [LICENSE.md](../LICENSE.md), and
[NOTICE.md](../NOTICE.md) records the fork. This page says which parts of Atlas
came from Kites and which were added or changed since. `git log 7ddb6f3..` has
every change.

## What Kites provided

Atlas is built on Kites, and most of the simulator's foundations are its work:

- the RV64 assembler (I, M, F and D extensions), its lexer and parser, and the
  pseudo-instructions, including user-defined ones;
- the processor models: a single-cycle processor and a five-stage pipeline in
  four variants (with or without hazard detection, with or without
  forwarding), with Undo and Redo;
- the processor diagrams (one `QGraphicsScene` per model) that light the
  wires each cycle uses;
- the cache simulator: an instruction cache, L1 data cache and L2, with LRU,
  FIFO and Lua-scripted replacement policies;
- the editor, the memory and register views, the profiler's basic counters
  and the themes system;
- the headless command-line simulator;
- the first GoogleTest suite (22 test files).

## Credit

- **Kites**, by hghit-harshit and its contributors: the simulator Atlas is
  forked from (MIT).
- **Nandan Nihal**: the basic-block reordering scheduler in
  `src/scheduler/basic_block_scheduler.*` and the demos in
  `examples/scheduler/`. Atlas imports it as a Qt-free library and adds the
  measured safety gate and the "Suggest reordering" dialog around it.

## What Atlas adds

### Seeing the pipeline
- **Pipeline timing grid**: instructions by cycles, drawn from a per-cycle
  execution trace (`ExecutionTrace`, exportable as JSON). It marks stalls and
  flushes, explains a selected cell in plain language, and jumps to any cycle.
- **Processor diagrams**: named components, a legend and stage headers, one
  label rule across all five diagrams, the editor's cursor line selecting its
  stages, and zoom (Fit by default, 25 % to 400 %, wheel, pinch, keys).
- **Processor chooser**: pick a processor by what it has (hazard detection,
  forwarding), shown in the status bar.

### Measuring it
- **Profiler metrics**: instruction mix (per type and per mnemonic, loads and
  stores), branch statistics, speed-up over the single-cycle processor,
  forwarding events by source register, the hottest loops, and stall and
  flush splits. Every number is labelled Measured or Modelled
  ([profiler_metrics.md](profiler_metrics.md)).
- **Cache Lab**: a live set by way view during a run, one-click lab presets,
  eviction counts, misses split into compulsory, capacity and conflict, and a
  JSON lab record per run ([cache_lab.md](cache_lab.md)).
- **Suggest reordering**: built on Nandan Nihal's scheduler (above); a
  suggestion is offered only when a measured run on the selected pipeline
  gives the same result in fewer cycles ([scheduler.md](scheduler.md)).

### The editor and the window
- A ribbon in place of the sidebar, with an overflow menu and keyboard
  shortcuts for the core actions.
- Find and replace, go to line, bracket matching, auto-closing pairs, label
  completion, go to definition (F12), find references (Shift+F12) and rename
  (F2).
- A Problems dock with severities, categories and column spans; an Output
  panel for what the program prints and reads.
- Six new themes (ten in all), and the Atlas name, icon and About dialog.

### Correctness
- Bugs found in an audit of the fork are recorded one by one in
  [audit/known_issues.md](audit/known_issues.md), with how each was fixed or
  why it is still open. Among the fixed ones:
  - the hazard unit, FP hazards and `fflags`;
  - `ebreak`'s encoding, and `ebreak` pausing a Run like a breakpoint;
  - `fence`, `fence.i` (which now makes stores to code visible),
    `fmv.s.x`, `fmv.x.s`, and the `cycle`, `instret` and numeric CSRs;
  - Undo doubling the cache counters, and Undo of an `ecall` read hanging;
  - a data race between the window and the simulation thread;
  - the command-line simulator crashing on start (with a workaround: see
    known_issues 56);
  - examples that never ended.
- An independent verification harness in `verification/` (oracles and
  sweeps for the ISA, the hazard unit, the caches and the metrics).

### Tests, build and release
- The suite grew from 158 tests at the start of the audit to over 4,700, and
  every test runs (none disabled). Each test process has its own state, so
  the suite runs in parallel ([TESTING.md](TESTING.md)).
- Continuous integration builds and tests every push and pull request
  (`.github/workflows/ci.yml`).
- Linux presets, and packages built and smoke-checked by
  `.github/workflows/release.yml`: an AppImage and a tar.gz for Linux, and a
  zip for Windows.
- Documentation: [ARCHITECTURE.md](ARCHITECTURE.md),
  [EXTENDING.md](EXTENDING.md), [TESTING.md](TESTING.md) and the pages linked
  above.

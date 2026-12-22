# Known Issues

Verified findings that are deliberately left unfixed, with the reason and the
evidence. Nothing here is a guess; each entry names the lines it was read from.

---

## 1. FIXED: `ProfilerEditor::heatColor()` is dead code

**Fixed in Phase 2 (`chore/phase2`):** `heatColor()` and its declaration are
deleted, and so is the second copy of the guard in `heatBackgroundColor()`.
Nothing called it, so nothing on screen changes. The text below is the
original finding.

- **Where**: `src/ui/profiler_tab/profiler_editor.cpp:77-90`, declared at
  `profiler_editor.h:48`.
- **What**: returns one of four hard-coded colours (`#D85A30`, `#EF9F27`,
  `#FAC775`, `#FAEEDA`) selected by thresholds `0.80 / 0.50 / 0.20`.
- **Evidence**: the only heat colour that reaches a screen comes from
  `heatBackgroundColor()`, called at `profiler_editor.cpp:56` and `:133`.
  `heatColor` is referenced nowhere outside its own definition and
  declaration.
- **Status**: deliberately excluded from the Phase C theme-token migration, so
  its four literals are the only hard-coded colours left in the profiler. They
  never render. Either wire the function up to the gutter columns or delete
  it.
- **Related**: `heatBackgroundColor()` repeats the same
  `m_maxExecutionCount == 0 || hitCount == 0` guard twice
  (`profiler_editor.cpp:94-98`). Harmless, same function.

---

## 2. FIXED: Vacuous range check and unreachable error path in `li`

**Fixed in Phase 2 (`chore/phase2`):** `li` reads its immediate with
`parseLiImmediate()` (`pseudo_formats.cpp`): a negative literal as signed
(`std::stoll`), any other as unsigned (`std::stoull`). It accepts -2^63 to
2^64 - 1, and anything else records `Immediate value out of range` with the
hint `Expected: -2^63 <= imm <= 2^64 - 1` on the immediate's span. The hint
used to say `2^63 - 1`, which was not the range accepted. Two more faults
were behind this one: the lexer, which writes every integer literal in
decimal, threw `std::out_of_range` itself for a literal past 64 bits (it
now keeps the exact decimal value, `digitsToDecimal()` in `lexer.cpp`), and
a value below -2^63 wrapped around silently. Tests:
`test/li_range_test.cpp` (`LiRange.*`, `LexerWideLiteral.*`). Other
instructions that read an immediate with `std::stoll` still throw a bare
`std::out_of_range` for a literal past 64 bits; that is unchanged. The text
below is the original finding.

- **Where**: `src/assembler/parse_formats/pseudo_formats.cpp:212`, with the
  dead branch at `:243-250`.
- **What**:
  ```cpp
  if (imm <= UINT64_MAX)   // imm is uint64_t - always true
  ```
  The guard can never be false, so the `else` at `:243` - which records
  `"Immediate value out of range"` and an `ImmediateOutOfRangeError` quoting
  `-2^63 <= imm <= 2^63 - 1` - is unreachable.
- **Evidence**: the two comments immediately above the check
  (`pseudo_formats.cpp:210-211`) already state both facts: the original
  `0 <= imm` was tautological and tripped `-Wtype-limits`, and the else block
  is unreachable because `std::stoull` throws on out-of-range before control
  reaches here.
- **Consequence**: an out-of-range immediate on `li` surfaces as whatever
  `std::stoull` throws rather than as the tailored diagnostic, so the user
  does not get the "Expected: -2^63 <= imm <= 2^63 - 1" hint that the dead
  branch was written to give.
- **Status**: untouched. This is assembler logic, explicitly out of scope for
  the UI work. Fixing it properly means catching `std::out_of_range` around
  the `stoull` call and routing it to the existing error path - an assembler
  change that needs its own branch and test coverage.

---

## 3. "Size in Bits" label contradicted its own value

- **Where**: `src/ui/cache_tab/cache_config_widget.ui` (label `label_9`), value
  written at `cache_config_widget.cpp:127`.
- **What**: the label read `Size in Bits:` while the field is populated with
  ```cpp
  ui->sizeLineEdit->setText(QString::number(newStats.cacheSizeInBytes) + " bytes");
  ```
  i.e. a **byte** count with a `" bytes"` suffix.
- **Action taken**: the label was changed to `Size:` in the Phase C2 commit.
  That is correct whichever unit is really meant, because the value carries
  its own unit.
- **Still open**: which unit is actually correct. If `cacheSizeInBytes` really
  holds bits and is misnamed, the suffix at `cache_config_widget.cpp:127` is
  wrong and so is the field name. If it really holds bytes, the original
  label was simply wrong and this is now resolved. Determining which requires
  reading the cache model's size accounting - simulator logic, out of scope
  for the UI pass.

---

## 4. Syntax errors underline the mnemonic, not the offending operand

- **Where**: `src/assembler/parser.cpp:497` (`Invalid syntax: Expected: ...`)
  and `:512` (`Unexpected token: ...`).
- **What**: both report `currentToken()`, which at that point is the
  instruction mnemonic. For `    addi x99, x0, 1` the span is columns 5..9
  (`addi`), not 10..13 (`x99`); for `    addi t0, t1` it is again 5..9 rather
  than the position where the third operand should have been.
- **Evidence**: the message itself is built as
  `getExpectedSyntaxes(currentToken().value)` and for that input returns
  addi's syntax, so `currentToken().value == "addi"`. The rich error beside it
  prints `:2:5:` with the caret under `addi`.
- **Status**: accepted. The span is defensible - "this instruction is
  malformed" - but it is not operand-level precision. The two tests covering
  it are named `...SpansTheMnemonicNotTheOffendingOperand` and
  `...SpansTheMnemonicNotTheGap` so they cannot be mistaken for a precision
  guarantee. Advancing to the failing operand means changing the parser's
  error-recovery position, not just the ParseError construction.

## 5. Six second-pass sites report no column

- **Where**: `src/assembler/parser.cpp` lines 691, 702, 723, 743, 755, 767.
- **What**: these run in the second resolution pass over `ICUnit` blocks,
  after the token stream is gone. `ICUnit` exposes only `getLineNumber()`, so
  they report `column = end_column = 0` (unknown) and consumers fall back to
  highlighting the whole line.
- **Category is correct**: they pass `DiagnosticCategory::Assembler`
  explicitly, with an explicit `0, 0` span, so an unknown branch label is
  categorised correctly even though it cannot be pointed at. Covered by
  `UnknownBranchLabelHasNoColumnButIsCategorisedAssembler`.
- **Why the column is not fixed**: giving them real columns needs a column on
  `ICUnit` and threading it through the code generator - a change to the code
  generator rather than to error reporting, and out of scope for this work
  package.

## 6. Columns count bytes, not characters

- **Where**: `src/assembler/lexer.cpp` - `column_number_` advances once per
  `std::string` byte.
- **What**: a UTF-8 multi-byte character costs as many columns as it has
  bytes. For `    .string "caf<e-acute>", "x"` the second literal starts at byte
  column 22, but a `QTextCursor`, which counts UTF-16 code units, puts the same
  position at column 21.
- **Scope**: non-ASCII can only appear in a string literal or a comment, so a
  shifted column requires non-ASCII *earlier on the same line* as the error.
  Rare, but real.
- **Status**: the model deliberately stays in byte columns end to end. The
  conversion to cursor offsets belongs at the UI boundary (stage 5), which
  must map the leading bytes of the line to UTF-16 units and clamp to the
  block length. Covered by
  `LexerTokenSpanNonAscii.ColumnsCountBytesNotCharacters`.

## 7. Two lexer column-accounting bugs, fixed

Recorded because they changed reported columns on directive lines.

- **`Lexer::directive()`** consumed the leading `.` with `++pos_` but never
  advanced `column_number_`, so the counter ran one behind for the rest of the
  line: the directive's own span was one short and every token after it on the
  same line reported a column one too small (`    .word 1, 2, 3` gave operands
  at 10/13/16 instead of 11/14/17). Fixed in `cabe69c`.
- **`Lexer::stringLiteral()`** read its start column after consuming the
  opening quote, so it pointed at the first character inside the literal. That
  looked correct only because the directive desync cancelled it out. Fixed in
  the same commit; the two changes are net-zero for a string on a directive
  line.
- Neither affects the 44 example programs, which contain no directives and no
  string literals. Verified against a dedicated 8-program directive corpus:
  machine code identical, failing set unchanged, and every token diff a
  column-only change on a directive line.

---

## 8. FIXED: A custom pseudo-instruction is silently skipped when its expansion, or a use of it, has ", "

- **Where**: `src/custom_pseudo_manager/custom_pseudo_manager.cpp`, the
  expansion loop in `expandPseudoInstruction` (the `badExpansion` guard).
- **What**: each expansion line is split on whitespace, then every piece is
  split on `,` with `Qt::KeepEmptyParts`. An operand written as `sp,` followed
  by a space therefore yields `["sp", ""]`; the empty piece sets
  `badExpansion`, and the whole expansion is abandoned. The source line is
  emitted unchanged instead, with no warning anywhere.
- **Effect**: the pseudo-instruction is left in the text, the assembler then
  reports it as an unknown mnemonic, and the real cause - a formatting detail
  in the saved JSON - is invisible to the user.
- **Reproduced with**:
  ```json
  { "push": { "args": ["rs"],
              "expansion": ["addi sp, sp, -8", "sd rs, 0(sp)"] } }
  ```
  `push t0` is left verbatim and fails to assemble. Writing the same expansion
  without spaces after the commas works:
  ```json
  { "push": { "args": ["rs"],
              "expansion": ["addi sp,sp,-8", "sd rs,0(sp)"] } }
  ```
  which expands to `addi sp, sp, -8` / `sd t0, 0(sp)` as intended - note that
  the generator re-emits operands joined with `", "`, the very spacing it
  refuses to accept as input.
- **Status**: FIXED in Phase 1c (`fix(pseudo): a custom pseudo-instruction
  written with ", " expands`). Before that it was open: the guard is meant to
  reject genuinely malformed templates such as consecutive commas, and it
  treated a trailing comma as malformed.
- **The use has the same defect (Phase 1c).** The argument loop
  (`badArgs`) splits the use on whitespace and then each piece on `,` with
  `Qt::KeepEmptyParts`. So `x3,` gives `["x3", ""]`, the empty piece counts
  as a malformed argument, and the line is returned unchanged. Measured
  with `myadd r1, r2` defined as `add x10 r1 r2`:

  | Use | Expanded to |
  |---|---|
  | `myadd x3 x4` | `add x10, x3, x4` |
  | `myadd x3,x4` | `add x10, x3, x4` |
  | `myadd x3, x4` | `myadd x3, x4`, unchanged |

  This is why the two `CustomPseudoManagerTest` tests disabled for a
  namespace typo still failed once the typo was fixed. Their expected
  strings also had no commas, while the expander joins operands with `", "`.
- **The Add dialog had it too.** `parse()` splits a typed template the
  same way, so saving `add x10, r1, r2` failed with "Invalid expansion:
  empty operand (consecutive commas?)".
- **Fixed in Phase 1c.** One helper, `appendOperands()`, now splits every
  operand list: the use's arguments, the saved template, and the template
  `parse()` reads from the dialog. A comma that ends a token leaves an
  empty last piece, which is dropped. Any other empty piece is a missing
  operand: a real double comma. A double comma in a use or in a template
  is now refused:
  - the use is left as written even when the arguments still number
    right (`myadd x3,x4,,` used to expand);
  - a bad template line leaves the use as one line, where the earlier
    template lines used to be expanded in front of it.

  The declaration's own argument list is not checked this way. `parse()`
  splits it on spaces and commas together, dropping empty pieces, so its
  "empty argument (consecutive commas?)" check never fires: measured in
  the PR #3 review, `myadd r1,,r2` is accepted and saved as `myadd r1, r2`.

  | | before | after |
  |---|---|---|
  | `myadd x3, x4` | unchanged | `add x10, x3, x4` |
  | `push t0`, with the template above | unchanged | `addi sp, sp, -8` / `sd t0, 0(sp)` |
  | dialog template `add x10, r1, r2` | refused | saved |
  | `myadd x3,,x4` | unchanged | unchanged |
  | `myadd x3,x4,,` | `add x10, x3, x4` | unchanged |
  | template `add x10 r1 r2` / `add x11,,r1 r2` | `add x10, x3, x4` / `myadd x3 x4` | `myadd x3 x4` |

  `test/pseudo_inst_test.cpp`: the two tests re-enabled with the `", "`
  strings, plus `RejectsADoubleCommaBetweenArguments`,
  `AcceptsATemplateWrittenWithCommaSpace`,
  `ExpandsASavedTemplateWrittenWithCommaSpace` and
  `RejectsADoubleCommaInATemplate`. Before the fix every one of these
  failed, except two checks in `RejectsADoubleCommaBetweenArguments`:
  `myadd x3,,x4`, and `myadd x3, x4,,`, which passed only because `x3,`
  already failed. A comma with a space before it (`x3 , x4`) still leaves
  an empty first piece, so it is refused, as it was before.

---

## 9. `TEST_DIR` is never set, so a dead glob scans the whole filesystem

- **Where**: `CMakeLists.txt:42`.
  ```cmake
  file(GLOB_RECURSE TEST_FILES "${TEST_DIR}/*.cpp")
  ```
- **What**: `TEST_DIR` is defined nowhere. `git grep TEST_DIR` over the tracked
  CMake files returns exactly one hit - this use site. The pattern therefore
  expands to `/*.cpp`, and `GLOB_RECURSE` walks the filesystem from root.
- **Observed**: evaluating that one line on its own with `cmake -P` reports
  `TEST_DIR is ''`, the pattern as `/*.cpp`, and a result list of **1015**
  files on this machine - the first being
  `/home/<user>/.cache/uv/archive-v0/.../generate_umath_validation_data.cpp`,
  i.e. outside the repository entirely. The same script takes **3.64 s**
  against **0.01 s** for a no-op script, so the cost is the directory walk.
- **Consequence is cost, not correctness**: the `TEST_FILES` set here is never
  read. `test/CMakeLists.txt:7` defines its own `TEST_FILES` with
  `file(GLOB_RECURSE TEST_FILES CONFIGURE_DEPENDS "*.cpp")` in its own scope,
  and that is the variable consumed at `test/CMakeLists.txt:10` and `:46`. The
  top-level value is shadowed before it could be used.
- **Status**: not fixed. Deleting line 42, or setting `TEST_DIR`, is a build
  change and this work package is documentation only. Noted so the configure-
  time cost is not mistaken for a CMake or filesystem problem.

---

## 10. Ribbon buttons are not in the keyboard tab chain

- **Where**: `src/ui/ribbon/ribbon_group.cpp` (`makeButton()` sets
  `Qt::NoFocus`), `src/ui/ribbon/ribbon_bar.cpp` (the `QTabBar` is
  `Qt::TabFocus`).
- **What**: the tab strip is the chrome's single tab stop. Arrow keys move
  between tabs from there; `Tab` then moves into the content. None of the
  ribbon's ~25 buttons can be reached by `Tab`.
- **Why it is this way**: the alternative puts a couple of dozen chrome
  controls in front of the editor on every `Tab` press, which is worse for
  the keyboard user the ribbon would otherwise be serving.
- **One exception**: the overflow chevron is `Qt::TabFocus`. It is the only
  keyboard route to a command whose group has moved into the menu, and a
  `QMenu` navigates by keyboard once it is open, so leaving it out would
  have made those commands unreachable rather than merely inconvenient.
- **Consequence**: a keyboard-only user reaches commands through the shortcuts
  (`F5` Run, `F9` Debug Run, `F6` Pause, `F10` Step, `Ctrl+O`, `Ctrl+S`,
  `Ctrl+Shift+M`), through the menu bar, which still carries File, Settings,
  Help and View, and - when the window is narrow enough for a group to
  overflow - through the chevron. **Commands that exist only on the ribbon
  and whose group is NOT overflowed have none of those three.** Those are:
  the Memory display base and Search, the register display base, the cache
  level, Compile and Copy to Clipboard, and the Editor/Expanded view toggle.
  Each of them mirrors a widget that is still inside its tab and still
  reachable by `Tab`, so none is unreachable - but the ribbon itself is not
  a keyboard route to any of them at a comfortable window width.
- **Status**: accepted design, recorded rather than fixed. A proper fix is
  ribbon key tips (Office's Alt-sequence) or making each group a single tab
  stop with arrow navigation inside it; neither is in the current scope.

---

## 11. The window cannot be narrower than 849 px

- **Where**: `src/ui/main_window/main_window.cpp` - the content splitter,
  holding the tab stack and `RegisterContainer`.
- **Measured** (1x, Fusion, `kites-dark`, 14 px base font): the content
  splitter's tab stack plus the register panel plus the handle come to
  **849 px**, which is the whole window's `minimumSizeHint()`. It was 799 px
  at the 13 px font; the text size moved it, not the ribbon.

  (A freshly shown window reports **796 px**, not 849, until the other tabs
  have been displayed once: a `QStackedWidget` takes the largest of its
  children's minimums, and a page that has never been laid out does not yet
  contribute one. Walk the six tabs and it settles at 849 and stays there.
  Anything probing this number has to walk the tabs first or it will read the
  transient.)
- **The ribbon is no longer part of this.** It used to force 1623 px, because
  a `QStackedWidget` takes the largest of its children's minimums and the
  busiest page therefore set the floor for every tab. `RibbonPage` now
  reports a zero horizontal minimum and `RibbonBar` reports
  `ribbonMinimumWidth()` - the persistent groups compact, plus the chevron.
  Measured at the shipped state that is **636 px**: Run 389 + File 210 +
  chevron 37. It does not bind, and would have to grow by 213 px to.

  (It read 543 until Stage 8, when `currentWidth()` was corrected to ask for
  `max(sizeHint, minimumWidth)` per leaf instead of the hint alone. The large
  buttons carry an explicit minimum width that compact mode does not shrink,
  so the old number understated every compact group by that floor - which is
  what let the panel squeeze the segmented runs.)

  Giving Problems, Search, Copy to Clipboard and Wires Stay Active an icon
  made their groups 24 px WIDER in full mode and much narrower in compact,
  because a button with an icon can drop its label where one without it has
  to keep it: File 263 -> 168, Find 115 -> 58, Datapath 181 -> 70, Output
  188 -> 59. The net effect on the floor was 594 -> 543.

  **The chevron DOES appear, on two of the six tabs.** An earlier draft of
  this entry said compact mode alone fitted at every reachable width and the
  chevron therefore never appeared. That was true of the widths the layout
  function believed in before Stage 8; correcting `currentWidth()` to ask for
  `max(sizeHint, minimumWidth)` raised the persistent area's compact total
  from 506 to 599 px, and 93 px is the difference between fitting and not.

  Measured at the shipped state (1x, Fusion, all four themes, every page, at
  1700 / 1366 / 1230 / 1200 / 1100 / 1000 / 900 / 849 px):

  | width | tabs with the chevron | what goes in the menu |
  |---|---|---|
  | 1700, 1366, 1230, 1200, 1100, 1000 | none | - |
  | 900 | Processor | Registers |
  | 849 | Memory, Processor | Display / Registers |

  Compacting alone still covers Editor, Cache, Compiler and Profiler at every
  width. Memory and Processor are the two busiest pages: Processor's compact
  total is 392 px and Memory's 284, against 599 for the persistent groups, so
  at 900 px and below the page runs out of room first.

  Three rows out of 48 - and the overflowed group is a segmented run of
  display bases both times, which is the one kind of group that cannot shed
  a label to get smaller, having no icons.

  Every action remains reachable by exactly one route at every width: a
  visible button XOR a menu entry, checked at all 54 width-page combinations
  with zero failures. The checked entry in the menu carries a check mark (the
  `QMenu::item:checked` rule, issue #16).

  Covered by the synthetic 0..2000 px sweep in `test/ribbon_layout_test.cpp`,
  by the widget tests that widen a group until it has to overflow, and - for
  the real widths above, which `kites_test` cannot reproduce because it links
  no stylesheet and no icons and so measures every group far narrower than
  the application does - by the out-of-tree `widthsweep` harness.

  (An earlier draft of this entry said 617. That was taken halfway through
  Stage 5, after the buttons lost their padding but before the captions
  shrank, and the captions are part of a group's width. 594 is the number
  `RibbonBar::minimumSizeHint()` returns now, and it is read from
  `RibbonGroup::fullWidth()` / `compactWidth()` - not from
  `minimumSizeHint()`, which is a different and larger number that the
  harness used to print beside it. 594 was itself superseded: 543 after the
  four icons landed, then 636 once Stage 8 corrected the measurement. 636 is
  what `RibbonBar::minimumSizeHint()` returns at the shipped state.)
  See `src/ui/ribbon/ribbon_layout.h`.
- **Below 849 px** the window simply refuses to shrink. Nothing is clipped
  and nothing is hidden; the layout stops rather than cutting anything off.
- **To go lower**, the register panel (minimum 225 px, maximum 350 px) would
  need a smaller minimum or a way to collapse, and the tab stack's 573 px
  would need looking at. Both are content changes, not ribbon changes, and
  neither is in scope here.
- **If a larger font** pushes the persistent groups plus the chevron past the
  content's own minimum, the floor rises to that instead. That is deliberate: the ribbon
  reports a larger minimum rather than clipping the one group that must
  always be reachable.

---

## 12. "Custom policy..." is not on the Cache ribbon page

- **Where**: `src/ui/cache_tab/cache_config_widget.cpp` -
  `onCustomPolicyClicked()` and the `repPolComboBox` handler above it.
- **What**: the handler is only ever reached from the replacement-policy combo
  having *already* moved to `Custom`, and it depends on that. Called while
  another policy is selected it leaves the widget and the cache disagreeing:
  on success the script loads into the cache while the combo still reads the
  old policy, and the next unrelated config edit emits `configChangedSignal`
  and reconfigures the cache straight back; on cancel it forces the combo to
  LRU with the signal blocked and emits nothing, so the widget claims LRU
  while the cache keeps running what was selected before; and the load-failure
  path reverts to `m_lastSelectedPolicy`, which is only written when a
  non-`Custom` policy is chosen through the combo.
- **Status**: deliberately not wired to a ribbon button. The in-tab combo is
  unchanged and remains the only route. A safe wrapper would replay the combo
  path rather than the dialog - move `repPolComboBox` to `Custom` unblocked
  and let the existing handler run - but two things need deciding first: what
  should happen when `Custom` is already selected (`setCurrentIndex()` would
  be a no-op), and whether the combo's index may be treated as the
  `ReplacementPolicy` value, since the widget writes by index
  (`setCurrentIndex(static_cast<int>(policy))`) and reads by data
  (`currentData().value<ReplacementPolicy>()`).

---

## 13. Resolved: the dead `QToolBar` rules are gone

- **Was**: the main toolbar was retired in Stage 4A but its `QToolBar`,
  `QToolBar::separator` and `QToolBar QToolButton` rules stayed in
  `resources/themes/template.qss`, matching nothing.
- **Now**: removed in Stage 5 - 68 lines. `git grep QToolBar` over `src/`
  confirms nothing constructs one; the only mention left is an unused
  `m_toolbar` pointer declared in `KitesTab`, which predates this work and is
  left alone.
- **The sidebar rules were NOT dead** and are kept. The `QListWidget` block
  was written for the navigation sidebar, but the Settings dialog's
  `settingList` uses every rule in it. Only the comment heading changed, so
  it no longer names a widget that does not exist.
- The ribbon needed its own `:checked` rule because the toolbar-scoped one
  never reached it; that rule, and the rest of the ribbon's styling, is
  under `#ribbonPanel` in the same file.

---

## 14. Ribbon separators are deliberately below 3:1

- **Where**: `resources/themes/template.qss` - `QFrame#ribbonGroupDivider`,
  `QFrame#ribbonInnerSeparator`, and the outline on
  `QToolButton[ribbonSegment]`.
- **Measured** against the panel ground: 1.32 (kites_dark), 1.31
  (kites_light), 1.11 (tokyo_night), 1.13 (tokyo_night_storm).
- **Why this is not a failure**: none of them is the only indicator of
  anything. A group is identified by its caption and its spacing as well as
  its rule; a segmented run is identified by its zero-gap adjacency and
  rounded ends as well as its outline; and which segment is *active* is
  carried by the accent border and selection fill, which measure 5.43 to 6.79
  against the panel and clear 3:1 everywhere.
- **Raising them would undo the fix.** These lines were `QFrame::VLine` with
  a Plain shadow, taking a near-white colour from the palette at roughly
  10:1, and that is exactly the harshness Stage 5 was asked to remove.

---

## 15. Resolved: ribbon page groups were laid out but not painted

- **Symptom**: on every tab except Editor, the groups belonging to that tab's
  ribbon page drew nothing. They were constructed, laid out, at the right
  geometry, `isVisible()` true and `isHidden()` false - and blank.
- **Cause**: `RibbonGroup::measure()` wrapped its mode flip in
  `setUpdatesEnabled(false)` and `setUpdatesEnabled(true)`, restoring
  whatever `updatesEnabled()` returned on entry. That flag is **inherited**:
  disabling updates on a widget sets `WA_UpdatesDisabled` on its descendants,
  and `updatesEnabled()` reports the inherited value. A `QStackedWidget`
  switches updates off while it swaps pages, so a group measured during a
  page change read `false` as if it were its own and wrote `false` back onto
  itself. The stack then re-enabled painting for everything it had disabled -
  but not for the flag `measure()` had just set. The persistent Run and File
  groups live outside the stack and were never affected, which is why only
  the per-tab pages went blank.
- **Introduced by** `d7dbebf` (*feat(ribbon): measure a group in both modes,
  and say if it can overflow*), the commit that added `measure()`.
  `git log -S setUpdatesEnabled -- src/ui/ribbon/ribbon_group.cpp` names it
  and `6c56f71`, and nothing else.
- **Fixed in** `6c56f71` (*style(ribbon): classic buttons*), not in a commit
  of its own: the toggle was removed when the bug was found while reviewing
  that stage's screenshots. `measure()` no longer touches the flag at all.
  The flip is synchronous and Qt coalesces the repaints it raises, so there
  was never an intermediate state to suppress.
- **The tip of Stage 4B2 was affected.** Measured, not remembered: an
  out-of-tree probe built against `fb58737` shows a real, shown window and
  visits every tab, and reports 25 groups with painting switched off; the
  same probe against the current tip reports none. `QWidget::grab()` honours
  the flag, so the screenshots taken at the end of B2 show the page area
  blank as well - the evidence was already there and was not read. The
  screenshots were reported as "nothing is clipped at either size", which was
  true and beside the point.
- **A CORRECTION, and the commit is not amended.** `6c56f71`'s message says
  `measure()` "re-entered itself". That is wrong, and so is the sentence in
  the same message beginning "Changing a button style asks the parent chain
  for a new size, which asks the group for its widths again, so measure()
  re-entered itself". It does not re-enter: `setToolButtonStyle()` raises no
  synchronous event, and a probe calling `fullWidth()` from the buttons'
  event filters recorded zero re-entries. The mechanism is the inherited
  `updatesEnabled()` described above. The commit stands as written because
  rewriting history to tidy a diagnosis is worse than recording the
  correction here; `a646bf8`'s message carries the same correction, and this
  entry is the one to believe.
- **Guarded by** four tests in `test/ribbon_navigation_test.cpp`
  (`RibbonStage6.*`): every group still paints after construction, after
  visiting every page, at every width from 800 to 1700, and after being
  measured repeatedly and while an ancestor has painting switched off. Two of
  the four fail against the pre-fix `measure()`; the other two do not
  discriminate and are kept for coverage.
- **And by the ink check**, which is what should have caught it in the first
  place: an out-of-tree harness that grabs the ribbon panel and requires
  every button to put ink in its own rectangle. Against `fb58737` it reports
  188 blank button renderings across all 8 page groups and exits 1; against
  the current tip, none. See the row in `docs/ARCHITECTURE.md`.

---

## 16. Resolved: a checkable menu entry with an icon showed no check mark

- **Was**: Qt draws an icon where a menu check mark goes, so once Wires Stay
  Active gained `Icon::Wires` its menu entry was **pixel-identical checked and
  unchecked - 0 of 6929**.
- **Now**: three rules on `QMenu::item` in `resources/themes/template.qss`
  give a checked entry a 2 px `{{accent}}` bar down its leading edge and a
  fill. Entries without an icon keep their check mark as well. Measured,
  checked against unchecked, in all four themes:

  | menu | differing pixels |
  |---|---|
  | Settings > Processor (Wires Stay Active) | 4809–4890 of 6929 |
  | View (Problems) | 6185–6295 of 8815 |
  | Settings > Preferences (theme radio set) | 4958–5059 of 23450 |
  | File, Help, Settings (no checkable entries) | 0 |

- **Nothing else about the menus changed**: the 2 px the border takes is given
  back out of `padding-left`, and every menu captured before and after in its
  unchecked state differs by 0 pixels (Preferences by 21, which is the active
  theme's radio mark that the "after" capture forces off).
- The hovered bar is `{{foreground}}`, not `{{accent}}`: accent on selection
  is the same hue in `kites_dark` and falls to 2.53:1, so the indicator would
  have vanished under the pointer. Worst case across the four themes is now
  4.81:1 hovered, 5.44:1 at rest against the menu, 4.86:1 disabled.

---

## 17. Resolved: the Cache tab's content sat a margin left of every other tab's

- **Was**: zeroing the host layout's left margin in `8e30284` put the inner
  tab bar flush with the ribbon strip, and took the pane with it. The Cache
  pane's content ended up one layout margin left of the other five tabs'.
- **Now**: the same amount is given back inside each of the three pages, so
  the bar stays flush and the pane's content returns to where it was. The
  amount is read from the host layout rather than written down, and
  `src/ui/cache_tab/cache_tab.cpp` is the only file touched - the `.ui` is
  not.
- **Measured** on the Cache tab's content region, 700x200 px of
  `kites-dark`, against the capture taken before any of this:

  | state | differing pixels |
  |---|---|
  | before, host margin present | reference |
  | host margin zeroed | **13359** of 140000 |
  | inset given back | **9** of 140000 |

  The nine are a 9x1 strip at the top-left: the pane's hairline, which now
  reaches to the tab's left edge because the bar does. Nothing else moved,
  and nothing moved vertically.
- **Guarded by** `RibbonStage8.TheCachePaneKeepsTheOtherTabsLeftEdge`, which
  derives the inset from `QStyle::PM_LayoutLeftMargin` and cross-checks it
  against a tab that still carries it, so the derivation is shown to be the
  right number rather than assumed. It fails against the zeroed behaviour.

---

## 18. Resolved: breakpoints follow their line through an edit

- **Where**: `src/ui/editor_tab/main_editor.cpp` — the anchors and the
  `contentsChange` handler; `src/ui/editor_tab/editor_commands.h` —
  `EditorCommands::LineMap`.
- **Was**: a breakpoint was a 1-based line number in a plain
  `std::vector<uint64_t>` and nothing adjusted it. Any edit that inserted or
  removed a line left it pointing at different text. Pressing Enter at the
  top of the file already did it, and had since breakpoints existed; the
  line commands were the same arithmetic.
- **Now**: each breakpoint carries a `QTextCursor` **selecting its whole
  line and the newline after it**. Qt maintains the selection through every
  ordinary edit, so the line is read back from the anchor — and the
  selection going *empty* is the signal that the line itself was deleted,
  which a bare cursor cannot tell from a line that merely moved. Where the
  selection goes empty but the block count did not change, only the line's
  text was deleted, so the breakpoint stays.
- **Why not `QTextBlockUserData`**: measured, it does not even survive an
  Enter at column 0 — the data stays with the block that keeps the position
  while the text moves to a new one.
- **The editor's own commands do not use the anchors.** They apply as one
  `insertText` over a range and anchors collapse inside one: replacing two
  lines with the same two lines swapped left both anchors on the same line.
  Each command therefore returns a `LineMap` — for every line it rewrites,
  where that line went or that it is gone — and `Editor::applyEdit()`
  remaps through it inside the same edit block.
- **The semantics**, all covered by `test/editor_breakpoints_test.cpp`:

  | edit | breakpoints |
  |---|---|
  | typing inside a line | unchanged |
  | Enter at column 0 | the line moves down with it |
  | Enter mid-line or at the end | stays on the first part |
  | Backspace/Delete joining two lines | the joined line keeps exactly one |
  | deleting a multi-line selection | wholly removed lines lose theirs; a partly kept line keeps its own; the rest move up |
  | pasting multi-line text | lines below move down; breakpoints stay with their text |
  | Alt+Up / Alt+Down | the block and the line it jumped over swap, each carrying its own |
  | Shift+Alt+Up / Shift+Alt+Down | the original keeps it, the copy gets none |
  | Ctrl+Shift+K | removed with the line; the rest move up |
  | Ctrl+Enter / Ctrl+Shift+Enter | lines shift; insert-above carries the current line down |
  | Ctrl+X on a whole line | removed with the line |
  | Ctrl+V of a line copy | lines below move down |
  | Ctrl+/, Tab, Shift+Tab, Ctrl+], Ctrl+[ | unchanged |

  And the invariants, asserted after each of 200 random keys from a fixed
  seed: never below line 1, never past the end, never duplicated, and the
  count never grows.
- **Loading a file is unchanged.** `setPlainText` has always left the
  numbers exactly as they were, out of range or not, and still does; only
  the anchors are rebuilt. Telling that apart from a user wiping the
  document took measuring — `setPlainText` arrives as *two* changes and the
  first is indistinguishable from a select-all-and-delete by position and
  length alone. The undo stack is the difference: `setPlainText` clears it,
  an edit fills it.

### Residual limitations

- **Undo does not bring back a breakpoint that was removed with its line.**
  Ctrl+Z restores the text, and every breakpoint still on the document moves
  back with it, but one deleted along with its line is gone. An undo-aware
  breakpoint store was explicitly out of scope. The tests assert only that
  undo and redo leave every breakpoint in range and do not crash.
- **A breakpoint that is already out of range stays out of range.** The only
  way to get one now is `setBreakpoints()`, or setting the document text
  directly — **File > Open no longer leaves them behind**: the open path
  clears them, because a breakpoint is a line number in the file that was
  open. The clear is in `EditorTab::loadFileContent()`, not in
  `Editor::setPlainText()`, so every other caller of `setPlainText` keeps
  the old behaviour. No *edit* ever places one outside the document.
  (`OpenClearsBreakpoints.*`)

  Two things about that work are worth keeping rather than rediscovering.
  `Editor::clearBreakpoints()` briefly carried an explicit gutter repaint,
  with a commit message claiming the gutter would not repaint otherwise.
  That was wrong: a negative control deleting it left every case passing,
  because both callers already cause the repaint - opening a file sets the
  document, and the gutter's own "Remove All" calls `update()` on itself.
  The line was removed. And
  `OpenClearsBreakpoints.CancellingTheDialogClearsNothing` **documents the
  contract and is not a guard** - `QFileDialog::getOpenFileName` is static
  and modal, so no test can drive the cancel, and no mutation of the
  implementation makes that case fail. Cancel rests on the clear sitting
  inside the handler's `!filename.isEmpty()` branch, plus a manual check.
- ~~The Expanded pane receives the Input pane's line numbers verbatim.~~
  **Fixed.** `EditorTab::breakpointsForExpandedView()` reads the existing
  expanded-line → original-line mapping the other way and puts each dot on
  the FIRST expanded line that came from its source line. A
  pseudo-instruction expanding to several lines shows one dot, on the first
  of them; a breakpoint on a source line that produces no expanded line at
  all — a comment, a blank — gets none, because there is nowhere to put it.
  The mapping is recomputed from the text being shown, not read from
  `m_expandedToOriginalLine`, which is set at assemble time and is stale as
  soon as the source is edited. (`ExpandedBreakpoints.*`)
- **Diagnostic squiggles were already right** and still are: they are
  `ExtraSelection`s holding a `QTextCursor`, so the document moves them. An
  error on line 2 followed by a move-down, a copy-down and a comment toggle
  carries the squiggle to line 3, then 4, then onto the commented line.
  `ProblemsDock::problemCount()` stays where the last assemble left it,
  because the dock's rows are re-derived only by a run.

---

## 19. Resolved: Debug Run read past the end of an empty program-counter vector

- **Where**: `src/processor/processor_manager.cpp` —
  `ProcessorManager::updateEditorHighlight()`.
- **Was**: triggering **Debug Run** aborted before the program went
  anywhere. `debugRunSlot` → `runSlot` → `run` → `RVSSProcessor::Run()`,
  which emits `processorClockedSignal(processor_state_)` once more after its
  loop. `processor_state_.programCounters` is filled only by
  `setProcessorState()`, called from `StepAndNotify()`, so on a Debug Run
  that emit is reached with the vector still default-constructed and empty;
  the RVSS branch then read `programCounters[0]`.
- **A correction.** The first version of this entry said that without
  libstdc++ assertions "the same code reads past the end silently". That is
  wrong. `data()` is null on a default-constructed vector, so it is
  undefined behaviour either way, and a crash either way. Measured on this
  toolchain:

  | | |
  |---|---|
  | assertions on (the default here — Fedora's libstdc++ enables them with no flag from this project; `CMAKE_BUILD_TYPE` is empty and there is no `-D` of any kind) | `Assertion '__n < this->size()' failed`, abort |
  | assertions explicitly off | **segmentation fault** |

- **Fix**: nothing clocked means nothing to point at, so
  `updateEditorHighlight()` returns early on an empty vector. That is the
  only change in `src/processor/`.
- **What Debug Run does now**, measured end to end on five instructions,
  one per line, with a breakpoint on line 4. The highlighted line is read
  from the painted pixels, independently of the program counter:

  | event | highlighted line | program counter | Pause command reads |
  |---|---|---|---|
  | before anything | none | 0 | Pause |
  | **Debug Run** | 1 | 0 | **Resume** |
  | Step | 2 | 4 | Resume |
  | Step | 3 | 8 | Resume |
  | Step | 4 | 12 | Resume |
  | Resume (from a fresh Debug Run) | 4 | **12** | **Resume** |

  It pauses *before* the first instruction, the highlight sits on the
  instruction about to execute, Step advances it one line at a time, and
  resuming stops at the breakpoint. Running past the end clears the
  highlight and leaves the program counter at 20.

  Resuming from an instruction you have already stepped onto does **not**
  stop there again — `last_breakpoint_pc_` is what prevents it, and that is
  the usual debugger behaviour, not a defect.
- **Pinned** by `ProcessorHighlight.*` in `test/processor_highlight_test.cpp`,
  which needs no window and no resources: `processorClockedSlot` is a public
  slot, so handing it a default-constructed `ProcessorState` is the same
  call. Two cases, because the guard must skip nothing else — an empty state
  produces no highlight signal, a populated one still does. Without the
  guard the case does not fail, it aborts the test binary.

---

## 21. A regex search may match across lines

- **Where**: `src/ui/editor_tab/find_engine.cpp` — `compile()` always sets
  `QRegularExpression::MultilineOption`.
- **What**: `^` and `$` are per line, and a pattern like `one\ntwo` matches
  across a line break. `.` still does not cross one, because
  `DotMatchesEverythingOption` is deliberately off.
- **Why it is listed**: a Replace All whose pattern spans lines can change
  the number of lines, which is issue 25. Pinned by
  `FindEngineRegex.CaretAndDollarArePerLineAndAMatchMaySpanLines`.

---

## 22. A search stops at 10000 matches

- **Where**: `FindEngine::matchCap` in
  `src/ui/editor_tab/find_engine.h`.
- **What**: `findAll` stops after 10000 matches and sets `truncated`. The
  status line then reads "1 of 10000 (first 10000)". Navigation and Replace
  All only ever see that first 10000.
- **Why**: a 20,000 line file with a pattern that matches every line would
  otherwise produce a selection list Qt has to lay out. The cap is a
  parameter, so the behaviour is testable without building a 10000-match
  document (`FindEngineCap.TenThousandMatchesAndThenTruncated`).
- **Consequence to know**: Replace All on a truncated search replaces the
  first 10000 only. Running it again picks up the next 10000.

---

## 23. "Whole word" means `[A-Za-z0-9_]`, not Unicode word characters

- **Where**: `FindEngine::isWordCharacter()` and `wrappedForWholeWord()`.
- **What**: the boundaries are explicit lookarounds over `[A-Za-z0-9_]`,
  not `\b`. `\b` is Unicode-aware, so with it an accented letter would
  count as part of a word and a search for a word next to one would behave
  differently from the same search next to an ASCII letter.
- **The same rule wraps a regex pattern**, non-capturing, so the user's own
  group numbers are untouched and "whole word" means one thing in both
  modes (`FindEngineWholeWord.BoundariesAreNonWordCharactersOnly`).
- **Consequence**: in a language whose identifiers use non-ASCII letters,
  whole-word would break words at those letters. RISC-V assembly does not,
  so this is the right trade here and the wrong one elsewhere.

---

## 24. The Output (disassembly) pane has no Find

- **Where**: the bar is created by `Editor`, in
  `src/ui/editor_tab/main_editor.cpp`.
- **What**: Find works in the **Input** pane and in the **Expanded** pane,
  because both are `Editor`. The Output pane is `DisassemblyEditor`, a
  different class, so Ctrl+F does nothing there.
- **Not done, deliberately**: sharing the bar would mean hoisting it into
  `KitesEditor`, which also carries `ProfilerEditor` and `CompilerEditor`
  into the feature. That is a wider change than this stage was scoped for,
  and it was not made silently.
- **Replace is refused in the Expanded pane** because it is read-only
  (`ReplaceReadOnly.AReadOnlyPaneRefusesToReplace`).

---

## 25. A replacement that changes the number of lines moves breakpoints

- **Where**: `Editor::replaceEveryMatch()` and `replaceCurrentMatch()` in
  `src/ui/editor_tab/main_editor.cpp`.
- **The rule, pinned rather than left undefined** —
  `ReplaceBreakpoints.TheRuleWhenAReplacementChangesTheNumberOfLines`:

  | replacement | breakpoint |
  |---|---|
  | same number of lines | stays exactly where it was |
  | splits a line into several | ends up on the **last** of the lines that come out of it |
  | removes lines | one on a line that is swallowed whole is dropped |
  | either | everything below shifts by the change in line count |

- **Why it is the anchors and not a `LineMap`**: Replace All is not an
  `EditorCommands` edit, so `applyEdit()`'s remap is not involved. The
  line-selection cursors from issue 18 do the work, and the rule above is
  what they produce — measured, then pinned.
- **Invariants hold regardless**: a sweep of 100 pattern/replacement pairs
  from a fixed seed, including replacements that insert and remove
  newlines, asserts no breakpoint leaves 1..lineCount, none duplicates, and
  the count never grows.
- **Not "fixed"**, because there is no obviously right answer for which of
  several new lines a breakpoint belongs to. It is written down instead.

---

## 26. A new `Q_OBJECT` header can end up with no moc

- **Where**: the build, not the code. `CMakeLists.txt` globs sources; Qt's
  AUTOMOC generates `moc_<name>.cpp` for headers carrying `Q_OBJECT`.
- **What**: adding a new header with `Q_OBJECT` can leave AUTOMOC listing it
  in `AutogenInfo.json` while generating no moc for it. The build then fails
  at link time with `undefined reference to Kites::X::staticMetaObject` and
  to each of the class's signals — an error that names the missing *symbol*,
  not the missing *file*, which is what makes it cost an hour.
- **The cure**: delete the build directory's autogen folder and reconfigure.

  ```
  rm -rf build/kites_core_autogen build/CMakeFiles/kites_core_autogen.dir
  cmake -S . -B build -G Ninja
  ```

  That is what `src/ui/editor_tab/find_bar.h` needed.
- **`CONFIGURE_DEPENDS` alone does not cure it**, and this was measured
  rather than assumed. With it on the globs, a throwaway header and source
  under the editor-tab directory carrying a `Q_OBJECT` class were picked up
  and **compiled** by a plain `cmake --build` with no reconfigure — ninja
  listed the new source as added — but **no moc was generated for the
  header**, by that build or by an explicit `cmake -S . -B build`
  afterwards, although AUTOMOC listed the header in its own info file. The
  build only passed because nothing outside that translation unit
  referenced the class, so the static library's object was never pulled in
  and the missing symbol never reached a link. The probe was then deleted.
- **So `CONFIGURE_DEPENDS` is still worth having** — a new `.cpp` or `.h`
  compiles without a reconfigure — it just does not help AUTOMOC.

---

## 27. The find match wash lowers the contrast of muted syntax colours

- **Where**: `Editor::refreshFindColors()` in
  `src/ui/editor_tab/main_editor.cpp` — the all-matches highlight is the
  editor background with 25% of the theme's `info` mixed in.
- **What**: ordinary foreground text on that wash stays at 5.32:1 or better
  in every theme, which is the gate the feature was held to. **Syntax
  colours that are deliberately muted do not.** Measured, contrast on the
  wash / on the plain page / and how visible the wash itself is:

  | wash | theme | Comment | Label | NumberLiteral | wash vs page |
  |---|---|---|---|---|---|
  | 0.15 | kites-dark | 3.46 / 4.59 | 6.16 / 8.17 | 6.80 / 9.01 | 1.33 |
  | | kites-light | 4.10 / 5.14 | 4.13 / 5.18 | 5.17 / 6.48 | 1.25 |
  | | tokyo-night | 3.78 / 5.20 | 7.85 / 10.80 | 6.43 / 8.84 | 1.38 |
  | | tokyo-night-storm | 3.45 / 4.86 | 6.63 / 9.34 | 5.43 / 7.65 | 1.41 |
  | 0.20 | kites-dark | 3.12 / 4.59 | 5.56 / 8.17 | 6.13 / 9.01 | 1.47 |
  | | kites-light | 3.78 / 5.14 | 3.81 / 5.18 | 4.77 / 6.48 | 1.36 |
  | | tokyo-night | 3.32 / 5.20 | 6.90 / 10.80 | 5.65 / 8.84 | 1.57 |
  | | tokyo-night-storm | 3.04 / 4.86 | 5.85 / 9.34 | 4.79 / 7.65 | 1.60 |
  | **0.25** (shipped) | kites-dark | **2.81** / 4.59 | 5.00 / 8.17 | 5.51 / 9.01 | 1.63 |
  | | kites-light | 3.49 / 5.14 | 3.52 / 5.18 | 4.40 / 6.48 | 1.47 |
  | | tokyo-night | **2.90** / 5.20 | 6.03 / 10.80 | 4.94 / 8.84 | 1.79 |
  | | tokyo-night-storm | **2.68** / 4.86 | 5.15 / 9.34 | 4.22 / 7.65 | 1.81 |

- **No amount fixes it.** `Comment` is below 4.5 on the wash at every amount
  tried, and it is already only 4.59 on the plain page in kites-dark — the
  wash cannot rescue a colour that starts near the line. Lowering the wash
  trades comment legibility for match visibility: at 0.15 the wash is only
  1.25–1.41 against the page, which is close to invisible.
- **Not changed.** Highlighting a match on a comment makes that comment
  harder to read for as long as the find bar is open. Written down rather
  than traded away silently.

---

## 28. Only `( ) " '` are auto-closed

- **Where**: `EditorCommands::isPairOpener()` in
  `src/ui/editor_tab/editor_commands.cpp`.
- **What**: `[` `]` and `{` `}` are not paired. No RISC-V addressing mode or
  directive uses them, so closing them would put characters on the screen
  that the assembler has no use for.
- **Consequence**: an editor used for something other than RISC-V assembly
  would want them. The list is one function.

---

## 29. Bracket matching does not cross a line

- **Where**: `EditorCommands::bracketAt()`.
- **What**: the partner is searched for only within the caret's own line. A
  `(` whose `)` is on the next line reports as unmatched and is drawn in the
  error colour.
- **Why**: a parenthesis in this language is an addressing mode — `4(sp)` —
  and cannot span lines. Searching the document on every cursor move would
  be work spent looking for something that cannot be there.
- **Consequence**: a multi-line expression in a future macro syntax would be
  reported as an error when it is not.

---

## 30. Zoom is a session delta and is forgotten on restart

- **Where**: `KitesEditor::setZoomDelta()` and `applyZoomedFont()` in
  `src/ui/common/kites_editor.cpp`.
- **What**: `Ctrl++` / `Ctrl+-` / `Ctrl+0` / `Ctrl+wheel` move a delta on
  top of the font configured in Settings, clamped to `[-6, +18]` around it.
  The setting is never written, so closing the window forgets the zoom.
- **Deliberate**: a zoom used to read one line should not quietly become the
  user's configured font size.
- **Applies to the Input, Expanded and Output panes.** `zoomEnabled()` is
  opt-in, so the profiler and compiler views are unchanged.
- **The floor is absolute, not six steps.** −6 steps from the default
  11 pt is 5 pt, which renders 7 px text on a 10 px line. −6 steps from a
  configured 8 pt would be 2 pt — a 3 px glyph on a 4 px line — so the
  clamp takes whichever is higher, the step limit or the delta that
  reaches `minRenderedSize` (5). Measured at configured 6, 8 and 11 pt:
  every one bottoms out at 5 pt / 7 px. The ceiling stays relative.
- **Measured range at the default 11 pt:** 5 pt (7 px, 9 px line) to
  29 pt (39 px, 51 px line). The line-number column fits its digits at
  every step of that range.
- The breakpoint dot **does** scale now — see the correction below.

---

## 31. The editor font size now comes from the per-widget stylesheet

- **Where**: `KitesEditor::applyEditorTheme()`.
- **What it fixes**: the application stylesheet carries
  `QWidget { font-size: … }`, and a stylesheet rule beats
  `QWidget::setFont()`. The editor therefore rendered at the **chrome's**
  font size whatever font `FontManager` handed it, which is why zoom had no
  visible effect until the size was written into the per-widget sheet the
  editor already had.
- **A side effect worth knowing, and not asked for**: the size configured
  in Settings now reaches the editor as well. Before this change the global
  rule overrode it, so changing the editor font size in Settings moved the
  family but not the size. This was found while making zoom work, not
  hunted for, and it is flagged rather than buried.
- **Also**: `applyEditorTheme()` must not read `font()` to find the size —
  with a stylesheet in play that returns the *resolved* font, so it would
  read back whatever it wrote last time. It computes from the configured
  font plus the zoom delta instead.

---

## 32. Corrections to 30 and 31, from measuring instead of looking

Three things recorded earlier in this file were wrong. They are corrected
here rather than quietly edited away, because the way each was found says
something about the checks.

- **"The breakpoint dot does not scale, and at −6 it is taller than the
  line it marks."** The first half was true, the second was not. It came
  from reading a screenshot, not a measurement. Measured at the default
  11 pt the −6 line is 10 px and the dot's ink is 8 px: it fitted. What a
  sweep of *configured* sizes then showed was a real version of the same
  bug — at a configured 8 pt the line is 4 px and the dot still 9, because
  the clamp was relative. The dot now shrinks to fit
  (`clamp(lineHeight - 2, 3, 9)`) and the floor is absolute, so it is
  inside its line at every delta and every configured size measured.
- **"Zoom's gutter work costs one character comparison."** That described
  the comparison and ignored building the string it compared in.
  `toPlainText()` ran on every cursor move and every key event. Measured
  on an 877,000 character document: 1804 µs per caret move, now 53 µs.
- **"The transcript is identical to the baseline."** It was compared
  against a file that had drifted. See 34.

---

## 33. Two costs and one bug that are outside the editor's own code

Found while measuring the above. All three are pre-existing and none is
touched, because they are outside the files this work is allowed to edit.

- **The autocompleter rebuilds the document on every keystroke.**
  `Editor::keyPressEvent` calls
  `LanguageService::completions(prefix, toPlainText())` for every key with
  a non-empty prefix. Measured at 877,043 characters it is **2.3–3.3 ms
  per key press**, which is all of the remaining typing latency: with it
  stubbed out a keystroke costs 83 µs and a caret move 53 µs. Typing `(`
  is already fast only because punctuation gives an empty prefix and skips
  it.
- **The Run button loses its shortcut hint.** `setActionHint()` appends
  `  (F5)` to the tooltip, but the path that resets the button when a
  program finishes calls `setToolTip("Run program")` directly and drops
  the suffix. Introduced by `871a869`. This is why the `17-final` row of
  the role transcript differs. In `src/ui/main_window/main_window.cpp`,
  which this work may not edit.
- **The find bar was see-through** — fixed, since it is in this work's
  files. `#findBar` carried `background-color` and a border from the day
  it was written and neither ever reached the screen, because `FindBar` is
  a plain `QWidget` and a plain `QWidget` has no `paintEvent` that asks
  the style to draw them. The same trap as `#ribbonPanel`'s separator
  line. It only became visible once a screenshot was taken at a width
  where the bar sits over code.

---

## 34. The role-transcript baseline was stale, and the gates said "identical"

The role-transcript baseline in the out-of-tree verification harness
(`baseline/role_transcript_f5a0a00`, a TSV beside the harness, not in this
repo) was recorded at `f5a0a00`. By the branch point `f76b7ed` — 70 commits later — **51 of its
220 rows no longer matched**: 20 `PROBLEMS` rows differing in the icon-tag
field, which was known, and **31 that were not**.

Every earlier report in this project that said the transcript was
"identical to the baseline" was comparing against that stale file, and the
md5 `f41286818d7ea889055807dfea9703aa` quoted for it was the **baseline
file's own**, not a current run's. The checks were not wrong about this
branch — they were not measuring what they claimed.

The 31 rows are one tooltip (see 33) and five snapshots of the ribbon in
its idle rather than its running form. None comes from the Debug Run fix
`a481e5a`, which only skips a highlight update when there are no program
counters.

**They are still unexplained.** An earlier version of this entry called
them environmental. That was a guess, and it was tested and found wrong —
see 36.

A new baseline is recorded at the branch point, with the commit in the
name, so the next comparison is against something that was true:
`role_transcript_f76b7ed`, md5
`b518ba12776391c34cc520e77585d013`. HEAD matches it exactly.

> **RETIRED.** That md5 is not a baseline, it is the signature of a
> BROKEN run. `transcript/main.cpp` opened `examples/ex_mem_fwd.s`
> relative to the working directory with no `is_open()` check, so a
> wrong CWD left the program empty, the debug session never started,
> every debug row came out "idle", and the transcript hashed to
> `b518ba12…`. Deleting that one file reproduces the value exactly,
> byte for byte, three times out of three.
>
> The gate is now an **A/B**: build the base commit and HEAD out of
> tree, run the same harness against both in one session with a correct
> CWD, and require 0 differing rows. No stored md5 is trusted, because a
> stored md5 cannot tell a clean run from a broken one. The harness now
> exits 3 with a message if it cannot open its program, so this
> particular silence cannot happen again.

---

## 35. Tests and harnesses shared the developer's real configuration

- **What it was**: `AppSettings` is `QSettings("Kites", "Kites")`, which on
  Linux is the Kites settings file under ~/.config. Nothing redirected it, so the test
  suite and every out-of-tree harness read and wrote the developer's own
  preferences. `FontManager::setSize()` and `ThemeManager::setTheme()` both
  write through immediately.
- **The keys at risk**: editor fontSize, editor fontFamily, theme id,
  theme editorId and compilerOutput borderStyle. `ThemeManager` also reads
  `QStandardPaths::AppDataLocation` for its themes directory.

### What it actually caused

1. **A harness sweep left the editor font-size key set to 3.** A probe that set a range of
   configured sizes did not restore the last one. The next `kites_test` run
   read 3 and `EditorZoom.ItClampsAtBothEnds` failed — correctly, because at
   3 pt the zoom floor really is 0. The test was reading a preferences file.
2. **Theme rewrites on every run.** The four-theme smoke harness ends on
   whichever theme it iterated to last and writes it. Measured against a
   sentinel: `tokyo-night` in, `kites-dark` out.
3. **A baseline that did not reproduce.** The stored role-transcript
   baseline differed from a fresh build of its *own commit* in 31 rows.

### What it is now

- `test/test_main.cpp` makes a per-process temporary directory before
  `QApplication`, seeds it (`fontSize=11`, the theme key set to tokyo-night), points
  `XDG_CONFIG_HOME` / `XDG_DATA_HOME` / `XDG_CACHE_HOME` at it and pins
  `QSettings::setPath()` to the same place. It exits 2 rather than falling
  back to the real file.
- Harnesses go through the hermetic wrapper script, which does the same for a child
  process and deletes the directory afterwards.

Measured against a sentinel in a fake home, never the real file: XDG alone
protects, `setPath` alone protects, with neither the sentinel comes back as
`fontSize=3`. Both are kept because they cover different things — XDG also
redirects `QStandardPaths`, `setPath` covers a platform that does not take
the native settings path from XDG.

`QStandardPaths::setTestModeEnabled()` was rejected: it appends a `qttest`
element, moving the path away from the seeded file, so the suite would start
empty rather than known.

**Still true**: the *application* writes these keys, as it should. This
work isolates the tests and harnesses, not the product.

---

## 36. The 31 transcript rows are not explained by configuration

Entry 34 guessed that the stale baseline came from configuration state.
Now that runs can be made hermetic, that guess was testable, so it was
tested. It is wrong.

`f5a0a00` was built from a `git archive` and its transcript run six times,
each in a fresh sandbox seeded with one key changed: theme tokyo-night,
kites-dark, tokyo-night-storm, kites-light; editor font size 9, 11, 14.

**All six produced the identical md5** `ad7d7c6cb3b3c42036f35296fac2d4aa`,
and every one differs from the stored baseline in the same 31
non-`PROBLEMS` rows. No configuration key moves a single one of them.

So what is known is only this:

- `f5a0a00` built and run on this machine today gives `ad7d7c6c…`, under
  every configuration tried.
- The baseline file stored for `f5a0a00` says `f41286818…`.
- Therefore the stored file was not produced by that commit on this
  machine, and configuration is not the difference.

What has **not** been ruled out: a different Qt or OS version, different
hardware timing in the five run-state snapshots, or a change to the
transcript harness itself since the baseline was taken. The harness lives
outside this repository and has no history to diff, which is a gap worth
closing separately.

Calling this "environmental" would be putting a name on an unknown. It is
recorded as unexplained, and the new baseline is taken hermetically so the
next comparison starts from something reproducible: three consecutive runs
of the current branch agree exactly.

---

## 37. There is no documentation to show beside a suggestion

- **Where**: `resources/instructions/instructions.json`, read by
  `CompletionProvider::loadMnemonicsAndDirectives()`.
- **What**: the file is a map of category to an array of **bare mnemonic
  strings** — 171 of them. No operand format, no description, no examples.
  `LanguageService::completions()` then merges those with the buffer's
  labels into one `QStringList`, so even the category is gone by the time
  the editor sees it.
- **Consequence**: two things in the VS Code port cannot be built.
  - The **details panel** (`Ctrl+Space` while the list is open, showing the
    selected item's documentation) has nothing to put in it. Not done.
  - The **detail column** on each row is drawn but is almost always empty.
    The column and its eliding rule exist so that data, if it ever arrives,
    has somewhere to go.
- **The kind badge** is derived from the symbol's shape instead: a leading
  `.` is a directive, a name the assembler knows as a register is a
  register, a name defined with `:` in the buffer is a label, anything else
  is an instruction. That is a guess from text, not a fact from the data.
- **Why not fix it here**: filling the JSON in is a content change to the
  instruction set, not an editor change, and `LanguageService` was left
  untouched on purpose — the injection seam for tests lives in the new
  editor code instead.

---

## 38. The suggestion list's colours are derived, not themed

- **Where**: `paletteNow()` in `src/ui/editor_tab/completion_popup.cpp`.
- **What**: `ThemeManager` exposes editor background, foreground, muted
  foreground, info, error, current line — but no border, surface, accent or
  selection getter. The list's frame, selected row, matched-character
  colour and dim detail are therefore **computed** from the colours that
  are exposed, rather than read from the tokens a designer would expect to
  set.
- **Consequence**: changing the `border` or `surface` token in a theme JSON
  does not move the suggestion list. It follows the editor's background and
  foreground instead.
- **Deliberate**: adding getters would have been the fourth file touched in
  a stage that was asked not to add theme tokens, and the derived colours
  are measured against the 4.5:1 gate on all four themes anyway.

---

## 39. Two of the suggestion list's rules cannot be tested in kites_test

Both were found only because the out-of-tree harness runs the real window.

- **`setTheme()` does nothing in `kites_test`.** There are no theme
  resources linked, so the four themes in
  `CompletionContrast.EveryColourClearsFourAndAHalfOnEveryTheme` all
  measure the **default** theme. It reported four identical numbers and
  passed while the accent on the selected row was 4.18:1 on kites-dark and
  4.19:1 on kites-light. The harness found it; the colour is now lifted.
- **There is no application stylesheet in `kites_test`.** So
  `CompletionGeometry.RowsFollowTheZoom` passed while, in the real window,
  `QWidget { font-size }` beat the popup's `setFont()` and the list stayed
  at 14 px while the code was 29 pt.
- **Consequence**: the in-tree contrast and zoom cases are guards against
  regression in the default theme only. The four-theme contrast table and
  the screenshots have to come from the harness, every time.

---

## 40. OPEN: the per-block label copy is stale after a document swap

- **Where**: the `contentsChange` handler and `documentLabels()` in
  `src/ui/editor_tab/main_editor.cpp`.
- **What is known.** `setPlainText` emits **two** `contentsChange` signals.
  Measured, for a 25-character document:

  ```
  contentsChange from=0 removed=25 added=0
  contentsChange from=0 removed=0  added=24
  ```

  The second carries a correct `charsAdded` spanning every block, so the
  handler rescans all of them and updates each block's stored label list.
  After both signals have run, that stored copy ought to be correct.

- **What is measured instead.** It is not. A build whose `documentLabels()`
  reads `stored->labels` rather than rescanning fails
  `CompletionLabelCache.DeletingTheColonRetiresTheLabel` **at its setup
  assertion** — the first query after a `setPlainText`, before any colon has
  been deleted — returning an empty label list for a document that defines
  one.

- **Cause: not pinned down.** It is not the first signal's stale write on
  its own, because the second signal's range covers block 0 and compares
  against what it holds. Beyond that, this has not been chased.

- **Consequence: none at present.** `documentLabels()` rescans every line
  when the dirty flag is set, so the answer the editor uses never depends
  on the stored copy. The stored copy's only job is change *detection* —
  deciding whether the flag should be set — and that works. The cost is one
  full scan per labels-actually-changed edit, not per keystroke.

- **How to reproduce it.** In `documentLabels()`, replace the rescan body

  ```cpp
  const QStringList found = scanLineLabels(block.text());
  auto *stored = static_cast<BlockLabels *>(block.userData());
  if (!stored) block.setUserData(new BlockLabels(found)); else stored->labels = found;
  labels << found;
  ```

  with one that trusts what is stored:

  ```cpp
  auto *stored = static_cast<BlockLabels *>(block.userData());
  if (!stored) { stored = new BlockLabels(scanLineLabels(block.text()));
                 block.setUserData(stored); }
  labels << stored->labels;
  ```

  then run `kites_test --gtest_filter='CompletionLabelCache*'`. One case
  fails, at its setup.

- **Why it is open rather than fixed.** The rescan is correct and cheap
  enough that chasing the stale copy would be work spent on a path nothing
  reads. It is written down so that anyone who later tries to make the
  stored copy authoritative — for a bigger document, say — knows there is
  something here to find first.

---

## 41. The label rescan after a structural edit costs 67 ms on a large file

- **Where**: `Editor::documentLabels()` in `src/ui/editor_tab/main_editor.cpp`.
- **Measured**, in the real window through the hermetic wrapper, with
  `processEvents()` between the edit and the query as real typing has:

  | document | after Enter | after a typed colon | first Ctrl-move onto a label |
  |---|---|---|---|
  | 877,043 characters | 66,885 µs | 52,054 µs | 54,889 µs |
  | 20,000 lines | 36,461 µs | 29,539 µs | 36,797 µs |

  The same query with the cache clean costs **1–2 µs**. So the whole figure
  is the rescan, and the first Ctrl-hover after an edit is simply the thing
  that happens to pay for it.

- **Where the time goes**: `documentLabels()` walks every block and calls
  `QTextBlock::text()`, which materialises a `QString` per block — 16,548
  of them on the large file. Making the tokeniser allocation-free (it
  returns token positions now, not copies) took it from 78 ms to 67 ms, so
  the token copies were real but minor; the per-block text is the rest.

- **Why it rescans at all**: because of **40**. Each block already caches
  its own labels, but that stored copy is measurably stale after a
  `setPlainText`, so `documentLabels()` recomputes everything rather than
  trust it. Fixing 40 is what removes this; micro-optimising the scan is
  not.

- **Consequence**: the first completion query or Ctrl-hover after Enter, or
  after typing a `:`, stalls for the length of a full rescan. Ordinary
  typing is unaffected — it does not dirty the cache — and the steady-state
  hover does not scale with document size.

- **What it costs at realistic sizes.** The two documents the entry was
  opened on are pathological; these are what a teaching file actually
  looks like. Measured through `hoverprobe` under the hermetic wrapper:

  | document | rescan after `Enter` | after a typed `:` | first Ctrl-move | steady hover |
  |---|---|---|---|---|
  | 200 lines | 529 µs | 496 µs | 613 µs | 8 µs/move |
  | 1,000 lines | 2,552 µs | 2,506 µs | 2,546 µs | 32 µs/move |
  | 5,000 lines | 13,596 µs | 12,640 µs | 13,620 µs | 155 µs/move |
  | 20,000 lines | 34,988 µs | 30,615 µs | 30,177 µs | 431 µs/move |
  | 877,043 chars | 71,300 µs | 71,304 µs | 75,661 µs | 602 µs/move |

  It is linear in the document. **At 200 lines it is 0.5 ms and nobody can
  feel it**; at 1,000 lines it is 2.5 ms, still under a frame. It becomes
  visible around 5,000 lines (13.6 ms, about one frame at 60 Hz) and is a
  clear stall at 20,000. Most Atlas programs are well under 200 lines, so
  this is a correctness-of-design problem rather than a hazard in daily
  use — which is why it is recorded rather than rushed.

- **Reproduction**: `atlas-verify/harness/hoverprobe`, run through the
  hermetic wrapper. It prints the dirty and clean query costs side by side.

---

## 42. A correction: the 82 ms first Ctrl-hover was the rescan, not the repaint

Commit `aac80a9` states that the 82 ms first-Ctrl-move-after-an-edit was
"drawing the underline: the first `setExtraSelections()` after an edit
forces the pending re-layout". **That is wrong**, and the commit message
cannot be amended, so it is corrected here.

The measurement that led to it compared three moves, one of which landed
on the left margin — a **non-label**. `updateLinkHighlight()` tests
`name.isEmpty() || !documentLabels().contains(name)`, and `||`
short-circuits, so that probe **never called `documentLabels()`**. It
measured a path with no rescan in it and I read the 793 µs as "the rescan
is cheap".

Timing `documentLabels()` directly (see **41**) gives 67 ms. The repaint
was never the problem.

The lesson is narrower than "measure more": the probe has to exercise the
branch being attributed. A short-circuit on the line above the thing you
are timing is enough to make the number meaningless.

---

## 43. `has.dot:` is no longer offered as a completion (intended, recorded)

The completion scanner used to decide "this line defines a label" with the
editor's own completion word, which accepts `.` and `$` because RISC-V has
`fadd.s`. The assembler's rule for a *label* is narrower: `[A-Za-z0-9_]+`,
with `.` explicitly rejected and `$` never in the scan at all.

Both now go through `LabelIndex::definitionsOnLine()`, the single
definition of the rule. The visible change is that a line reading
`has.dot:` is no longer offered in the suggestion list.

This is a **fix**, not a regression: the assembler would not have accepted
`has.dot` as a label either, so the old behaviour offered the reader a
completion that could not assemble. It is recorded here because it is a
user-visible change to a shipped behaviour with no bug report behind it.

`LabelScannerConsistency.TheCompletionScannerAgreesWithTheIndex` pins it,
reading the editor's installed completion source rather than calling the
index twice.

---

## 44. Two paint defects in the references list, found by reading screenshots

Both only at a large font, both fixed in `37c3406`; recorded because no
test caught either and the tests that exist still would not.

- The header reserved `fm.horizontalAdvance(name) + 80` and drew
  `"%1 - %2 found"`. At max zoom the widget was narrower than the string
  and the header read `loop - 4`, with `found` clipped mid-word. The width
  is now measured from the same function that draws it, and the header is
  elided rather than clipped.
- The `def` tag is right-aligned in its band; neither the reserved width
  nor the row's elide allowed for it, so at max zoom it was painted **on
  top of** the row text. Both now subtract it.

A third, smaller one: the line-number column was a hard-coded `"0000"`,
wider than the real numbers at a small font and narrower at a large one.

**What this says about the tests.** The widget-level tests assert counts,
selection, offsets and visibility — everything except what the pixels
look like. A geometry assertion would have caught the header (the widget
was narrower than the text it drew) but not the overdraw, which is two
`drawText` calls landing in the same place. Reading the images is
currently the only thing that finds this class of defect, and it has now
found it twice (see **36** for the suggestion list's elide).

---

## 45. WITHDRAWN: the rename's `beginEditBlock` was never actually tested

**This entry previously claimed that `Editor::applyRename()`'s
`beginEditBlock`/`endEditBlock` "cannot be shown to do anything", on the
strength of a negative control that showed identical numbers with and
without it. That claim is wrong, and so was the control.**

### What actually happened

The control was applied by a script that did
`s.replace("    cursor.beginEditBlock();", ..., 1)` on
`main_editor.cpp`. There are **five** edit blocks in that file, and the
first one is in `replaceCurrentMatch()` at line 881. `applyRename()`'s is
at line 1975. So the mutation removed the **find-and-replace** edit block
and left the rename's untouched. The three instruments were measuring
unmutated code, and of course they agreed.

Identical numbers from a control are indistinguishable from a control
that never took effect. The only thing that tells them apart is proving
the mutation reached the binary, which was not done.

### The corrected measurements

On a **bare** `QTextDocument` and `QTextCursor` — no `Editor`, no
highlighter, nothing of Atlas's — doing three replacements at three
discontiguous positions, last to first, which is the shape
`applyRename()` has (`atlas-verify/harness/undoprobe`):

| variant | `undoCommandAdded` | `document->undo()` calls to restore | restored |
|---|---|---|---|
| no edit block | **3** | **3** | yes |
| inside `beginEditBlock` | **1** | **1** | yes |

Qt does **not** coalesce these edits on its own. The block is what groups
them.

With the control applied to the right lines — mutation shown as a diff
inside `applyRename()`, ninja shown rebuilding `main_editor.cpp.o` and
relinking `kites_test` — `LabelRename.OneCtrlZUndoesTheWholeRename`
**fails by name**, reporting 3 undo commands and 3 Ctrl+Z presses where
it requires 1 and 1.

### What is corrected

- `0203ac7`'s message says "One block, so one Ctrl+Z puts every site back
  at once". That is **correct**; the earlier version of this entry wrongly
  called it a wrong attribution.
- `aabad96`'s message says the control "cannot bite" and that Qt coalesces
  the edits by itself. **Both are wrong.** The control bites; Qt does not
  coalesce.
- The test did not need fixing. Counting undo commands and Ctrl+Z presses
  was already the right instrument — it simply had nothing to detect while
  the mutation was landing in another function.

### The lesson, which is not "be careful"

A negative control that comes back green has two explanations — the test
is blind, or the mutation never arrived — and reporting the first without
ruling out the second is how a passing control becomes evidence for a
false claim. Every control from here on shows the diff of what it changed
and the build output proving it was recompiled, which is what found this.

---

## 46. Shift+F12 and F2 are linear in the number of references

Measured at HEAD on a 10,003-line document with 5,000 references to one
label, through `navperf` under the hermetic wrapper, five samples each:

| action | median | range |
|---|---|---|
| F12, index warm | 521 µs | 427 – 554 |
| F12, index cold (after an edit) | 30,833 µs | 30,387 – 31,545 |
| Shift+F12 open, 5,000 references | 19,104 µs | 19,023 – 19,715 |
| F2 apply, 5,001 sites rewritten | 68,166 µs | 67,370 – 68,831 |
| Ctrl-hover, steady state | 291 µs/move | 230 – 293 |

The cold F12 is **41**, the full rescan, and nothing new.

The other two are their own. `showReferencesAtCaret()` builds a `Row` for
every reference — including a trimmed copy of its line — before the list
draws at most ten of them, so opening on 5,000 references costs 19 ms.
`applyRename()` rewrites every site through a `QTextCursor`, so 5,001
sites cost 68 ms.

**Not fixed, and arguably not worth fixing.** Both are deliberate
one-off actions on a keypress, not a typing path, and 5,000 references to
a single label is far outside what an Atlas teaching program contains —
the whole 44-file corpus holds 18 labels. They are recorded so that the
numbers exist if a larger document ever turns up, and so the shape is on
record: the references list could build rows lazily, and the rename could
batch its edits, if either ever mattered.

Typing is unaffected and was measured against `bda9dde` interleaved,
five samples each on both documents: +1.5% on the 877,043-character file
and +4.6% on the 20,000-line file, both well inside the baseline's own
spread (35.5 ms and 8.8 ms respectively).

---

## 47. Corrections to the Stage B first-half report

Three statements in that report were wrong. The report itself cannot be
edited, so they are corrected here.

1. **The commit list omitted `4b88bbd`.** The first half holds five
   commits, not four: `4b88bbd` (the `QStringView` tokeniser, and the
   correction that became **42**), `ea7d88e` (Shift+F12 wired), `c0062a4`
   (the suggestion-list test driven directly), `37c3406` (the references
   list's header and tag), `d6667f5` (the docs). Entries **41** and **42**
   were both added by `4b88bbd`, which is exactly the commit the list
   dropped.

2. **`a481e5a` was described as coming from the hermetic-verification
   stage.** It does not. It is
   `fix(processor): a clocked state with no program counters is not
   subscripted`, dated 14 Nov 13:18 — the earlier **Debug Run crash fix**,
   touching `src/processor/processor_manager.cpp` and adding
   `test/processor_highlight_test.cpp`. No document repeats the wrong
   version; the one mention of it, in **32**, already describes it
   correctly.

   The processor gate was also stated against the wrong base. It is now
   `git diff bda9dde..HEAD -- src/processor`, which must be empty, and is.

3. **The transcript comparison was reported as "845 differing rows"
   before being resolved.** That was a comparison of two different things.
   `transcript` emits 1,065 rows: 220 **role** rows, each beginning `R`,
   and 845 **positional** rows, which dump every `QAction` the window owns
   by index across the 21 execution steps from `00-start` to `17-final`.
   The baseline file, `role_transcript_f6edbac_hermetic.tsv`, contains the
   220 role rows and nothing else. The gate compares the role rows against
   that file — the same file and the same rows — and they match byte for
   byte: md5 `b518ba12776391c34cc520e77585d013`, 0 differing rows. The 845
   positional rows have no counterpart in the baseline and are not a
   behavioural difference.

   > **RETIRED**, see the note in 34. `b518ba12…` is the signature of a
   > run whose program file could not be opened, not of correct
   > behaviour, and it was matched here because the comparison was made
   > against a file produced the same way. The gate is now an A/B
   > between two freshly built trees in one session.

---

## 48. `contextAt()` stops short of the lexer on characters it cannot read

`Lexer::getNextToken()` ends in `else { skipLine(); return INVALID; }`:
any character it has no case for — `'`, `%`, `@`, `+`, `[` — makes it
abandon the rest of the line. `LabelIndex::tokenise()` now does the same,
because its only job is to agree with the assembler.

`EditorCommands::contextAt()` does **not**. It stops at "a single quote
does not open a string" and keeps scanning the line.

**Why.** `contextAt()` has two readers with different needs. Bracket
matching and the completion trigger want the assembler's view. Auto-pairs
want the editor's: `'` is a pair opener that the editor deliberately
offers, and if a stray `'` ended the line for `contextAt()`, typing `(`
anywhere after one would stop pairing. That would be a visible regression
in a shipped, tested behaviour (`editor_pairs_test.cpp` has five cases for
`'`) in exchange for agreeing with an assembler that has already given up
on the line.

**What it costs.** On a line the assembler discards, the editor may still
pair a bracket, match a bracket, or offer a completion. The line does not
assemble either way, so nothing the editor does there can be read back.

**OPEN**, in the sense that the split is a judgement rather than a
certainty. If the pair rules ever grow their own line scanner, the two
jobs come apart and `contextAt()` should simply mirror the lexer.

---

## 49. The highlighter cannot be checked by rendering in `kites_test`

`kites_test` loads no theme resources, so
`ThemeManager::getSyntaxFormat()` returns a default-constructed
`QTextCharFormat`. `QSyntaxHighlighter::setFormat()` with an empty format
adds **no format range at all**, and `block.layout()->formats()` comes
back empty for every line.

Two instruments were tried and both are useless there:

- comparing the painted colour against the Comment colour — every format
  compares equal to every other, so the assertion passes whatever the
  rules say. A test written this way **passed against a highlighter with
  no `;` rule in it**, which is how this was found.
- asking whether any format range covers the offset — that fails even for
  `#`, because no range exists.

What is testable without a theme is the **rule**.
`SyntaxHighlighter::commentPattern()` is public and static so the test and
the highlighter share one definition, and
`CommentSyntaxHighlighter.TheCommentRuleCoversBothCharacters` drives it
over eight lines. The rendering is checked in
`atlas-verify/harness/commentshots`, which has the resources: the `#`
tail, the `;` tail and a character typed into a `;` comment all come out
the same colour in all four real themes, and the inside of a string comes
out uncoloured.

This is the same constraint as the contrast and zoom work — see the note
in AGENTS.md — reached from a different direction.

---

## 50. The index and the lexer disagree about which token is the reference on a malformed line

`alphabetprobe` found two lines where the two agree about how far to scan
but not about **which** token is the label reference:

| Line | Lexer | Index |
|---|---|---|
| `    , j loop` | `j` is the reference — an identifier straight after a `COMMA` is one, so `loop` follows a `LABEL_REF` and is not | `loop` is the reference |
| `    j j loop` | the second `j` is the reference, for the same reason after an `OPCODE` | `loop` is the reference |

Both come from the same rule, which is the one the whole index is built
on: an identifier in operand position — straight after an opcode or a
comma — is a label reference. The lexer applies it to the *immediately*
preceding token and then stops; the index keeps `afterCommaOrOpcode` set
for the rest of the line, so every later identifier is still "in operand
position".

**Not changed.** Both lines are malformed: a leading comma is a syntax
error, and `j j loop` passes a mnemonic where an operand belongs. Making
the index drop the flag after the first operand would change how it reads
`beq x1, x2, loop` — three operands, the last of which is the reference —
which is the single most common real form. The gain is agreement on lines
that do not assemble; the risk is the main path.

**What it costs.** On such a line the index may report `loop` as a
reference where the assembler reports `j`. A rename of `loop` would then
rewrite a line the assembler rejects anyway.

Recorded because the probe found it and because it is the only known
place where the two disagree at all; `alphabetprobe` prints it on every
run as `[reference differs on the plain line: ...]` so it cannot quietly
grow.

---

## 51. Nine RV64 `*w` instructions have no entry in `instruction_syntax_map`

`addw`, `addiw`, `subw`, `sllw`, `slliw`, `srlw`, `srliw`, `sraw`,
`sraiw` are in `valid_instructions`, so the lexer makes them `OPCODE`
tokens, and they have encodings in
`src/common/instructions.cpp:42-43`, `:94` and the surrounding table.
They have **no entry in `instruction_syntax_map`**
(`src/common/instructions.cpp:763`), so the parser has no syntax to match
and rejects every use.

**The mechanism of the empty message.** `Parser::parse()` does
`instruction_set::instruction_syntax_map[currentToken().value]`
(`src/assembler/parser.cpp:332-333`). `operator[]` on a missing key
default-constructs an empty `std::vector<SyntaxType>`, the loop over it
does nothing, and the diagnostic is built from that empty list — which is
why the error reads `Invalid syntax: Expected: ` with nothing after the
colon.

Found by `atlas-verify/harness/isaprobe`. Nothing is fixed here; the nine
are marked `unsupported` in `instruction_docs.json` and no longer offered
by `instructions.json`.

---

## 52. FIXED (fclass): `fence`, `fence_i`, `fclass.s` and `fclass.d` have no code-generator path

`fence` and `fence_i` were fixed later, in Phase 1a (`94d40cb`; see **141**).

All four lex and parse cleanly and then throw out of the code generator
with `Invalid instruction type: <name>`. `fence` and `fence_i` are
declared `SyntaxType::PSEUDO`; `fclass.s` and `fclass.d` are
`O_GPR_C_FPR` and reach the generator as ordinary `ICUnit`s.

`fclass` is the odd one: the **execution** side is fully implemented —
`AluOp::FCLASS_S` at `src/processor/alu.cpp:591` builds the complete
10-bit class mask, and `FCLASS_D` at `:971` does the same — so only the
encoding step is missing.

**The missing step is one character**, found while surveying NaN
handling. `src/common/instructions.cpp`:

```cpp
static const std::unordered_set<std::string> FDExtensionR3TypeInstructions = {
    "fmv.x.w",
    "fmv.w.x",
    "fclass.s"        // <- no comma
    "fclass.d",       // so the two adjacent literals concatenate
    "fmv.x.d",
    "fmv.d.x",
};
```

C++ concatenates adjacent string literals, so the set contains
`"fclass.sfclass.d"` and **neither** real name.
`isValidFDR3TypeInstruction` therefore returns false for both,
`code_generator.cpp:439` falls through to its `else`, and the throw
names the instruction. `fence`/`fence_i` are a separate, genuine gap;
this half is a typo.

Not fixed here: every stage that has met it so far had the assembler out
of scope. It is a one-character change plus a test that assembles
`fclass.s` and `fclass.d`.


### Fixed in E4 (fclass only; `f945be2`; test `d25592f`)

- The comma (`instructions.cpp:490`).
- The docs drop the unsupported marker on both, and the editor's
  instruction list offers both.
- `fence`/`fence_i` are untouched and still unsupported.

`test/fclass_test.cpp` comes from `~/atlas-verify/e4/gen_fclass.py`,
which classifies each bit pattern from its sign, exponent and fraction
fields. It has:
- 18 patterns per format covering all ten classes, stored and compared
  as the spec's mask;
- f31/x31 and rd = x0;
- 6 encodings against a spec-layout encoder.

**Red:** all 21 tests (20 on the five models, plus the encoding test).

**Controls:**
- the commit reverted: the same 21 fail;
- only the two JSON files reverted:
  `InstructionDocs.TheSupportFlagMatchesWhatTheAssemblerDoes` fails.

---

## 53. `call` and `tail` are declared but not implemented

Both are in `valid_instructions` and both are declared
`SyntaxType::PSEUDO` in `instruction_syntax_map`, so the parser routes
them to `Parser::parse_pseudo()`. That function
(`src/assembler/parse_formats/pseudo_formats.cpp`) has branches for `j`,
`jr`, `ret`, `jalr`, `mv`, `neg`, `not`, `li`, `la` and the rest — and
**no branch for `call` or `tail`**. The call falls through, returns
false, and the parser reports `Expected: call <text label>`, text
generated from the syntax map rather than from any implementation.

No operand form works; the label form was tried explicitly. The
misleading `} // call` comment at `pseudo_formats.cpp:1044` actually
closes the `ret` branch.

---

## 54. FIXED: `fmv.s.x` and `fmv.x.s` are one line each from working

Unlike the other 34 rejected aliases, these two are **already in the
name-to-enum table**:

```cpp
{"fmv.x.s", Instruction::kfmv_x_w},   // src/common/instructions.cpp:330
{"fmv.s.x", Instruction::kfmv_w_x},   // src/common/instructions.cpp:332
```

so the encoder and the processor would handle them as `fmv.x.w` /
`fmv.w.x` — `AluOp::FMV_X_W` at `src/processor/alu.cpp:622` and
`FMV_W_X` at `:629`. They are missing only from `valid_instructions` and
from `instruction_syntax_map`, so the **lexer** rejects them before
anything else sees them (`Unexpected token: fmv.x.s`).

Recorded because it is a different kind of gap from the other 34, which
have no machinery behind them at all.

### Fixed

In `58eeac7` (Phase 1a): both names are in `valid_instructions` and the
syntax map, and `instruction_set::canonicalMnemonic` records them as
`fmv.x.w` / `fmv.w.x`, so they encode, profile and trace as those.
`instructions.json` offers both and their docs entries are supported.
Test: `test/fmv_alias_test.cpp` (5), each word equal to its canonical
form and each move run on a model.

---

## 55. FIXED: The fence-instruction spelling is `fence_i`, not `fence.i`

`valid_instructions` and `instruction_syntax_map` carry **`fence_i`**
with an underscore. The RISC-V spelling `fence.i` is absent everywhere,
so a reader who types the standard form gets `Unexpected token`.

`fence_i` is also not offered by `instructions.json` and does not reach
the code generator (see **52**), so the underscore spelling is currently
unusable as well — but it is the one the tables name.

### Fixed

In `94d40cb` (Phase 1a): `fence.i` is accepted and encodes to
`0x0000100F`; `fence_i` is kept as a spelling and recorded as `fence.i`.
Both are offered by `instructions.json`. Test: `test/fence_test.cpp`
(11), shared with **141**.

---

## 56. FIXED by 9bb534d (workaround): `kites-cli` segfaults in batch mode on every program it processes

**Re-checked in Phase 1b (`fix/runtime`): FIXED by `9bb534d`, as a
workaround.** `atlas-cli` makes a `QApplication` on the offscreen platform
when `QT_QPA_PLATFORM` is unset, so the circuit diagram every processor
builds (a `QGraphicsScene`) no longer kills it. Batch mode over the
examples crashed on none of them. The only failures were 15 timeouts,
all from programs that never end: `cache_test_simple.asm` (**134**),
`cache_test_2.s` and `custom_policy_lfu_read_1000.s` (**166**). It is a
workaround because the core still builds a GUI scene, so the CLI still
needs a GUI application object. Splitting the circuit diagram out of the
core is Phase 2. The text below is the original finding.

**Measured**, not assumed. `QT_QPA_PLATFORM=offscreen ./build/kites-cli <file>`
over the first ten `examples/*.s`:

| input | exit |
|---|---|
| ten example programs, `cache_matrix_mul_3x3.s` … `fp_FL_FS_hazard.s` | **10 of 10 SIGSEGV** (rc 139) |
| no argument at all | **SIGSEGV** (rc 139) |
| a path that does not exist (`/nonexistent/nope.s`) | **rc 1, clean exit** |

The last row is why the heading says "every program it processes"
rather than "every input": the file-open check runs first and returns 1
without ever constructing a processor. Everything that gets past it
dies. The result is the same with and without
`QT_QPA_PLATFORM=offscreen`, which is expected — the crash is a missing
`QApplication`, not a missing display.

**Mechanism.** `CMakeLists.txt:135` is

```cmake
target_compile_definitions(kites_cli PRIVATE DISABLE_GUI)
```

`PRIVATE` applies the definition to `cli/main.cpp` and `cli/repl.cpp`
only. `kites_core` is built once, **without** `DISABLE_GUI`, and
`kites_cli` links that library — so the CLI gets a processor compiled
with its GUI parts in, constructs a `QGraphicsScene` with no
`QApplication`, and dies.

**Is this the same as AGENTS known issue 1?** It is the same *fault* —
constructing a processor builds a `QGraphicsScene` that needs a
`QApplication` — reached by a different route and with a different fix.
Issue 1 is about `kites_test`, and was fixed by giving the test harness
an offscreen `QApplication` in `test/test_main.cpp`. Here an
`QApplication` is not the intended answer: the CLI is meant to be
GUI-free, and the define that would make it so never reaches the code
that needs it. A `QApplication` in `cli/main.cpp` would hide the problem
rather than fix it.

Not fixed here: `CMakeLists.txt` and `src/` are outside this branch's
scope. The processor probes in this work use a harness with an offscreen
`QApplication` instead.

---

## 57. FIXED: `fcvt.s.d` and `fcvt.d.s` were never mapped to an ALU operation

Both assemble: they are in `valid_instructions`, in
`instruction_syntax_map` as `O_FPR_C_FPR`, and have encodings at
`src/common/instructions.cpp:169-170`.

**Mechanism**, end to end, every step re-verified:

1. `src/processor/rvss/rvss_control_unit.cpp:120-124` — `case 0b1010011:`
   (F-type R) sets `reg_write_ = true` from the **opcode alone**. funct7
   is never examined here, so an unmapped F-type op still asserts the
   register write.
2. `:591` — `GetAluSignal`'s `case 0b1010011:` switches on funct7.
   `fcvt.s.d` is funct7 `0b0100000` and `fcvt.d.s` is `0b0100001`
   (`src/common/instructions.cpp:169-170`). **Neither has a case, and
   that switch has no `default`**, so control falls out of it.
3. `:972` — and reaches the function's final `return alu::AluOp::NONE;`.
4. `src/processor/alu.cpp` has three entry points — `execute` (`:18`),
   `fpexecute` for single precision (`:282`) and `dfpexecute` for double
   (`:661`). A D-extension instruction reaches **`dfpexecute`**
   (`rvss_processor.cpp:392`), whose `double result = 0.0;` is at
   `:668` and whose op switch ends in `default: break;` at `:1028`,
   leaving `result` untouched for `NONE`.
5. `:1050-1052` — `uint64_t result_bits = 0;` then
   `memcpy(&result_bits, &result, sizeof(result))`: an all-zero 64-bit
   result.
6. `isDInstruction` returns true for both (`instructions.cpp:1137-1145`),
   so `WriteBack()` routes to `WriteBackDouble()`, which honours
   `GetRegWrite()` — and the zero is committed.

So the destination is **overwritten with +0.0, all 64 bits**. It is not
left alone, and it does not keep a previous value.

**This is a class of defect, not two instructions.** Any F-type funct7
with no case in that switch falls through to `AluOp::NONE` and silently
writes zero, because step 1 asserts the write from the opcode alone.

The liveness sweep over all 146 supported instructions found nine more
broken float instructions, in two further shapes:

- **issue 60**, `fcvt.d.lu`: the **mirror** of this one, not another
  instance of it. There the control unit names the operation correctly
  and the **ALU** has no case for it — the slot where `FCVT_D_LU`
  belongs holds a mislabelled duplicate `case AluOp::FCVT_S_LU:`. Same
  symptom, opposite half.
- **issue 61**, the eight fused multiply-adds: a third shape again —
  they are never routed to the float path at all, so nothing is
  written and the destination keeps its old value rather than a zero.

Of 143 instructions swept, 132 were live and these 11 were not.

**Scope of the claim.** The first evidence here was weak and has been
replaced: it used destinations that were already zero, so it could not
tell "writes 0" from "does not write". Four preloaded-destination pairs
now settle it. Each runs the same program twice, once with the
conversion and once without, because `DebugRun()` runs to completion:

| destination preloaded with | after the conversion |
|---|---|
| f2 = 7.0 `0x401C000000000000`, then `fcvt.s.d f2, f1` | **`0x0000000000000000`** |
| f2 = 123.0 `0x405EC00000000000`, then `fcvt.s.d f2, f1` | **`0x0000000000000000`** |
| f8 = 9.0f `0x41100000`, then `fcvt.d.s f8, f7` | **`0x0000000000000000`** |
| f8 = 123.0f `0x42F60000`, then `fcvt.d.s f8, f7` | **`0x0000000000000000`** |

The result does not depend on the old value: 7.0 and 123.0 give the same
all-zero word. Two positive controls show the method is not blind —
`fcvt.d.w f2, x1` over a preloaded f2 = 7.0 writes −1.0, so a real write
is detected; and the preload alone, with nothing after it, still reads
7.0, so the sentinel is not being lost some other way. Downstream code
sees a clean `+0.0`: `fadd.s f3, f2, f2` on the result yields `+0.0`, no
NaN and no trap, so the corruption propagates as ordinary arithmetic.

**Why a control-unit fix alone is not enough.** Both ALU cases are also
wrong in a second, independent way. `alu.cpp:1004` is
`static_cast<float>(ina)` and `:1010` is `static_cast<double>(ina)`,
where `ina` is the raw `uint64_t` (`dfpexecute(AluOp, uint64_t ina,
...)` at `:661`) — they convert the **bit pattern as an integer**, not
the stored value. `dfpexecute` memcpy's `ina` into `double a` at `:665`
for exactly that purpose, and neither case uses `a`. Mapping the funct7
would make these two instructions run and still produce wrong answers,
so this is not a one-line fix.

This is the most consequential gap found: the instruction assembles,
runs, and produces a wrong answer rather than an error.

**Marked in the data file.** `resources/instructions/instruction_docs.json`
(v4) carries an optional `caveat` string on both entries:

> Known bug in this simulator: the control unit never maps this
> instruction, so it assembles but always writes 0 (known_issues 57).

Both stay marked **supported**, because they do assemble, and the test
suite only assembles — nothing it can do would observe the zero. The
caveat is the only place the file admits it.
`InstructionDocs.EveryCaveatIsOnASupportedEntryAndNamesARealKnownIssue`
pins that a caveat sits on a supported entry and that the number it
cites has a heading here.

### Fixed

In `bffe212`, with the tests in `3e23f78`. Both halves had to go, and the
entry above was right that mapping alone would not have been enough.

**The mapping.** Both control units gained funct7 `0b0100000` ->
`FCVT_S_D` and `0b0100001` -> `FCVT_D_S`. The entry named only
`rvss_control_unit.cpp`; `rv5s_control_unit.cpp`'s F-type decode (the
`alu_op_ == 3` switch) had exactly the same gap and returned
`AluOp::NONE` for the same two instructions, so rv5s was broken the same
way and is fixed the same way.

**The two ALU bodies.** `FCVT_D_S` now memcpy's a `float` out of the low
32 bits of `ina` instead of `static_cast<float>(ina)`, which converted
the bit pattern as an integer - 1.5f, `0x3FC00000`, became
1067450368.0. `FCVT_S_D` now rounds the memcpy'd `a` once and returns
the 32-bit pattern **zero-extended**, through `int_result`, because the
shared tail memcpy's eight bytes of `double` and would otherwise have
stored the double bits of the rounded single. Zero-extension rather than
NaN-boxing, because that is what `Alu::fpexecute` already returns and
reads; nothing in this simulator NaN-boxes.

Measured on `RVSSProcessor` and on all four rv5s variants, destination
preloaded with `0x40934800ABCDEF12`:

| program | before | after | correct |
|---|---|---|---|
| `fcvt.s.d` of 1.5 | **`0x0000000000000000`** | `0x3FC00000` | `0x3FC00000` |
| `fcvt.s.d` of 0.1 | **`0x0`** | `0x3DCCCCCD` | `0x3DCCCCCD` |
| `fcvt.s.d` of 1+2^-24 (a tie) | **`0x0`** | `0x3F800000` | `0x3F800000`, half to even |
| `fcvt.s.d` of 1+3*2^-24 (a tie) | **`0x0`** | `0x3F800002` | `0x3F800002`, half to even |
| `fcvt.s.d` of 1e300 / -1e300 | **`0x0`** | `0x7F800000` / `0xFF800000` | overflow to +/-inf |
| `fcvt.s.d` of 1e-40 | **`0x0`** | `0x000116C2` | a subnormal single |
| `fcvt.s.d` of -0.0 | **`0x0`** | `0x80000000` | the sign survives |
| `fcvt.d.s` of 1.5f | **`0x0`** | `0x3FF8000000000000` | `0x3FF8000000000000` |
| `fcvt.d.s` of 0.1f | **`0x0`** | `0x3FB99999A0000000` | exact widening |
| `fcvt.d.s` of `0x00000001` | **`0x0`** | `0x36A0000000000000` | the smallest subnormal |
| `fcvt.d.s` of -0.0f | **`0x0`** | `0x8000000000000000` | the sign survives |

Every "correct" column was computed in Python with `struct.pack`, outside
the code under test. NaN rows are not in the table because IEEE 754 does
not pin a converted NaN's payload; the tests assert quiet-NaN-ness, and
what this host actually produces is `0x7FF8000000000000` ->
`0x7FC00000` and `0x7FC00000` -> `0x7FF8000000000000`.

The caveats are off both entries, in `f22bc25`.

---

## 58. FIXED: float literals lost precision, the locale, and sometimes threw

`.double` and `.float` store non-representable decimal fractions to
about six decimal places. Measured by loading each literal back with
`fld` / `flw` on the real processor:

| literal | stored bits | value | correct |
|---|---|---|---|
| `.double 0.5` | `0x3FE0000000000000` | 0.5 | exact ✓ |
| `.double 3.0` | `0x4008000000000000` | 3.0 | exact ✓ |
| `.double 0.125` | `0x3FC0000000000000` | 0.125 | exact ✓ |
| `.double 1.0e10` | `0x4202A05F20000000` | 1e10 | exact ✓ |
| `.double 0.1` | `0x3FB999AA60913A50` | **0.100001** | `0x3FB999999999999A` |
| `.double 123.456789012345` | `0x405EDD3C0C1FC8F4` | **123.45679** | `0x405EDD3C07FB4C69` |
| `.float 0.1` | `0x3DCCCD54` | **0.100001f** | `0x3DCCCCCD` |
| `.float 1.5` | `0x3FC00000` | 1.5 | exact ✓ |

Only values that are exactly representable survive. One step of the
mechanism is visible at `src/assembler/lexer.cpp:225`:

```cpp
return {TokenType::FLOAT, std::to_string(std::stod(value)), ...};
```

`std::to_string(double)` is `%f` with six digits after the point, so the
token carries a decimal string rather than the parsed value and the
parser re-parses that string (`src/assembler/parser.cpp:230`). That
accounts for the six-decimal shape of the loss, though not for every
digit of the two inexact results above, so the round trip may be lossy in
more than one place.

**Nothing documents this**, so it is not a disagreement with a summary —
it is a finding. A teaching simulator that stores `0.1` as `0.100001`
will confuse anyone writing a floating-point exercise.

### Re-measured, and it was worse than this

Fixed in `8e1dbc7`, with the tests in `f3666e8`. Re-measuring first, on
GCC 16 / Fedora 44, through `assemble()` and out of
`AssembledProgram::data_buffer`, found three things the entry above does
not say. Every "correct" column below was computed outside the code under
test, in Python, two ways that agree: `struct.pack`, and an exact
`Fraction`/`Decimal` round-half-to-even converter.

**1. Small magnitudes did not lose precision — they became ZERO.**
`std::to_string(double)` is `%f`: six digits after the point, and nothing
else.

| literal | before | after | correct |
|---|---|---|---|
| `.double 1e-7` | **`0x0000000000000000`** | `0x3E7AD7F29ABCAF48` | `0x3E7AD7F29ABCAF48` |
| `.double 1e-30` | **`0x0000000000000000`** | `0x39B4484BFEEBC2A0` | `0x39B4484BFEEBC2A0` |
| `.float 1e-7` | **`0x00000000`** | `0x33D6BF95` | `0x33D6BF95` |
| `.double 3.14159265358979` | `0x400921FB82C2BD7F` | `0x400921FB54442D11` | `0x400921FB54442D11` |
| `.double 2.718281828459045` | `0x4005BF0AA21A719B` | `0x4005BF0A8B145769` | `0x4005BF0A8B145769` |
| `.double 123456789.123456789` | `0x419D6F34547E6B83` | `0x419D6F34547E6B75` | `0x419D6F34547E6B75` |
| `.float 3.14159265358979` | `0x40490FDC` | `0x40490FDB` | `0x40490FDB` |
| `.double 0.1`, `0.5`, `1e0`, `-0.0` | exact | exact | exact |

Note the last row against the original table above: on this toolchain
`.double 0.1` was already exact, because `"0.100000"` and `"0.1"` are the
same decimal. The `0x3FB999AA60913A50` recorded above is the double
nearest `0.100001`, so that row measured a literal with a 1 in it, not
`0.1`. The shape of the finding stands; that one row did not.

**2. It followed the C locale, and the app changes the C locale.**
Nothing in `src/`, `cli/` or `test/` calls `setlocale` — but
**`QApplication`'s constructor does**, `setlocale(LC_ALL, "")`. Measured
across the constructor: `LC_NUMERIC` goes `C` → the user's, and
`std::to_string(0.1)` goes `0.100000` → `0,100000`. `std::stod` then
stops at the comma.

| under `LC_ALL=de_DE.utf8` | before | after |
|---|---|---|
| `.double 0.1` | **`0x0000000000000000`** (0.0) | `0x3FB999999999999A` |
| `.double 3.14159265358979` | **`0x4008000000000000`** (3.0) | `0x400921FB54442D11` |
| `.float 0.1` | **`0x00000000`** | `0x3DCCCCCD` |

So a German- or French-locale user writing `.double 0.1` got zero. Pinned
by `FloatLiteral.ParsingDoesNotDependOnTheCLocale`, which sets
`LC_NUMERIC` itself and skips if `de_DE.utf8` is not installed.

**3. Some valid literals threw, out of the lexer and out of
`assemble()`.** `std::stod` throws `std::out_of_range` on a subnormal
result as well as on overflow. `main_window.cpp` catches it and shows a
`QMessageBox` whose entire text is **"stod"** — no line, no column.

| literal | before | after |
|---|---|---|
| `.double 5e-324` (a valid subnormal) | **threw `std::out_of_range("stod")`** | `0x0000000000000001` |
| `.double 1e-320` (a valid subnormal) | **threw** | `0x00000000000007E8` |
| `.float 1e300` | **threw `std::out_of_range("stof")`** | a located parse error |
| `.double 1e400`, `.double 1e-400` | **threw** | a located parse error |

The error is now an ordinary diagnostic, the same shape the `.zero`
directive already used:

```json
{ "line": 2, "column": 16, "endColumn": 22, "severity": "error",
  "category": "Assembler",
  "message": "Float literal '1e-400' is out of range for a 64-bit double" }
```

### The fix

`lexer.cpp` passes the literal's TEXT through in the token instead of
`std::to_string(std::stod(value))`, and `parser.cpp` converts it once,
where it is used, with **`std::from_chars`** — locale-independent by
specification, correctly rounded, and it *reports* an out-of-range value
rather than throwing. `.float` converts from the text rather than
narrowing an already-rounded double, because two roundings can land one
ulp away: measured on `6748.838134765625000000000000001`, `0x45D2E6B5`
correctly rounded against `0x45D2E6B4` via a double. Integer literals are
untouched.

Six tests in `test/float_literal_test.cpp`; five were red before the fix.
Four controls, each reverting one hunk, each red again and named in the
stage report.

### Still rejected, deliberately not touched here

Two literal shapes never reach the float path at all, so neither is a
precision bug, and both are left alone:

| literal | lexed as | why |
|---|---|---|
| `.5` | `DIRECTIVE('')` `NUM('5')` | the directive scanner claims a leading `.` before the number scanner sees it, even though `float_regex` would accept `[0-9]*\.[0-9]+` |
| `1.` | `INVALID` | `float_regex` requires at least one digit after the point |
| `inf`, `nan`, `-inf`, `NaN` | `INVALID` | no numeric regex admits them; there is no spelling for a non-finite literal |

Accepting `.5` means changing directive lexing and accepting `1.` means
changing the regex; both deserve their own change and their own controls.

---

## 59. Message FIXED, label collision open: A label named like a register cannot be referenced, and the error says "Could not open the file"

Two defects stacked: a name collision that makes a valid-looking
program fail, and an error path that replaces the real complaint with a
meaningless one. Found by accident — the liveness sweep used `s9` as a
data label, and the resulting message sent the investigation the wrong
way for several minutes.

**Minimal reproducer.**

```asm
.data
  s9: .float 9.0
.text
main:
  la x5, s9
```

Through `assemble(std::istream &)`, the route every in-memory caller
uses, this throws:

```
Could not open the file.: iostream error
```

Nothing is wrong with any file. Renaming the label to `snine` makes the
program assemble.

**Mechanism, part 1 — the collision.** `src/assembler/lexer.cpp:129`
tests `IsValidGeneralPurposeRegister(value)`, and `:133`
`IsValidFloatingPointRegister(value)`, **before** the operand-position
rule at `:151-155` that would make the identifier a `LABEL_REF`. So an
identifier whose text matches a register is lexed as a register
wherever it appears, and the parser's format match then fails.

Proved at the token level (`atlas-verify/harness/cur_tokdump`):

| source | token for the last operand |
|---|---|
| `la x5, s9` | `GP_REGISTER` |
| `la x6, safe` | `LABEL_REF` |

The *definition* is unaffected — `s9:` lexes as `LABEL`, and a program
that defines `s9` without referencing it assembles cleanly. Only the
reference breaks.

The rule at `:151-155` carries a comment explaining that an identifier
in operand position is a label reference "even if its text happens to
match an instruction mnemonic, e.g. `j add`". That protection was
placed above the `isValidInstruction` check but **below** the two
register checks, so mnemonic-named labels work and register-named
labels do not.

**Affected names.** Every one tested fails: `x5`, `f1`, and the ABI
aliases `zero`, `ra`, `s9`, `t0`, `a0`, `fa0`. The alias table is
`src/common/register_names.h:16-19` (`zero ra sp gp tp t0-t6 s0-s11
a0-a7`) plus `x0-x31`, `f0-f31` and the FP aliases — roughly 128
reserved words, none of them documented as reserved. `safe` works.

It is not specific to `la`: `beq x5, x5, s9` fails the same way.

**Mechanism, part 2 — why the message is useless.** The parser does
produce a good diagnostic. Assembled from a file on disk, the same
program reports:

```
Invalid syntax: Expected: la <reg>, <text label>
```

and `beq x5, x5, s9` reports its own `Expected: beq <gp-reg>,
<gp-reg>, <imm> or beq <gp-reg>, <gp-reg>, <text-label>`.

The message is lost on the in-memory path. Every one of those error
sites quotes the offending source line by **re-reading it from disk** —
`GetLineFromFile(filename_, token.line_number)`, at `parser.cpp:129`,
`pseudo_formats.cpp:77`, `:249`, `:918`, `csr_formats.cpp:88`,
`f_d_formats.cpp:466`, `:488` and twelve places in `i_m_formats.cpp` —
32 call sites in all.
`GetLineFromFile` opens the path and throws when it cannot
(`src/utils/utils.cpp:94-98`). A stream has no path, so building the
error message throws `std::ios_base::failure("Could not open the
file.")`, and that escapes in place of the diagnostic.

**Who actually hits this — a correction.** An earlier version of this
entry said the editor gets "Could not open the file" for any syntax
error. That is **wrong**, and the claim was never checked against the
app's own path. It was checked afterwards:

`assemble(std::istream &)` has **no caller anywhere in `src/`**. All
three real callers use the file-path overload:

| caller | route |
|---|---|
| `src/ui/main_window/main_window.cpp:844-847` (Assemble / Run / Debug) | writes the editor buffer to `globals::temporary_assembly_file_path`, then `assemble(<that path>)` |
| `src/processor/processor_manager.cpp:79-82` | same temp file, same overload |
| `src/command_handler/command_handler.cpp:187` (the CLI) | `assemble(filePath)` |

Because a real file is on disk, `GetLineFromFile` opens it and the
diagnostic survives. What the user sees for a bad line is therefore the
*parser's* message, not an iostream failure: `assemble()` dumps every
real per-line error to `globals::errors_dump_file_path`
(`assembler.cpp:93` → `DumpErrors`, which writes `error.message`
verbatim) and throws `"Failed to parse file: <path>"` (`:98`).
`main_window.cpp:861-862` then feeds that dump to
`EditorTab::setErrorLinesFromFile` for the inline squiggles and shows
`e.what()` in the message box.

So the masked-diagnostic half reaches only **the unit tests and the
out-of-tree harnesses** — the eight test files that assemble from a
`std::istringstream`, and `atlas-verify/harness/{cpuprobe,livesweep}`.
Not the GUI, and not the CLI.

**Measured through the app's own path**
(`atlas-verify/harness/apppath` replays `main_window.cpp:844-847`
exactly — write the buffer to the temp file, call the file overload,
catch, read the dump):

| program | message box | editor's inline error |
|---|---|---|
| `addi x5, x6` | `Failed to parse file: <...>/vm_state/temp.asm` | `Invalid syntax: Expected: addi <gp-reg>, <gp-reg>, <imm>` (line 3, cols 3-7) |
| `la x5, s9` | same | `Invalid syntax: Expected: la <reg>, <text label>` (line 5) |
| `addi x5, x6, 3` | none | `"errorCode": 0` |

No "Could not open the file" anywhere. The message box is generic, which
is its own (much smaller) complaint, but the real diagnostic reaches the
user inline with the right line and columns.

That is still worth fixing, because it is what makes a failure in those
harnesses unreadable — this entry exists only because a harness hit it
and the message sent the investigation the wrong way. But it is a
testing-path defect, not a user-facing one, and the collision in part 1
is the half that reaches the app.

**Not fixed here.** `src/` is outside this branch's scope. A fix would
move the two register checks below the operand-position rule (part 1)
and make the error sites use the source text the lexer already holds
rather than re-reading the file (part 2); the second would repair every
in-memory diagnostic at once.


### Message fixed, collision open

Part 2 is fixed in `cf4dd92` (Phase 1a), with **69**: error sites take
the line from the source text the lexer already holds
(`Parser::sourceLine`), so an in-memory assembly reports the parser's own
message, not "Could not open the file". Test:
`test/stream_parse_error_test.cpp` (6).

Part 1, the label-named-like-a-register collision, is still open
(decided in Phase 1a planning).

---

## 60. FIXED: `fcvt.d.lu` wrote zero, because the ALU case was labelled `FCVT_S_LU`

The mirror of issue 57. There the control unit never names the
operation; here it names it correctly and the **ALU has no case for it**.

**Measured** (`atlas-verify/harness/livesweep`, real `RVSSProcessor`,
destination preloaded with `0x40934800ABCDEF12` and `x5 = 965`):

| program | f1 after |
|---|---|
| `fcvt.d.lu f1, x5` | **`0x0000000000000000`** |
| `fcvt.d.l f1, x5` | `0x408E280000000000` (965.0) |
| `fcvt.d.wu f1, x5` | `0x408E280000000000` (965.0) |
| `fcvt.s.lu f1, x5` | `0x44714000` (965.0f) |

Its two nearest neighbours work. It does not.

**Mechanism.** The control unit is fine, in both models:
`src/processor/rvss/rvss_control_unit.cpp:720-722` returns
`alu::AluOp::FCVT_D_LU` for funct5 `0b00011`, and
`src/processor/rv5s/rv5s_control_unit.cpp:355-356` does the same.

`src/processor/alu.cpp` has three entry points — `execute` (`:18`),
`fpexecute` for single precision (`:282`) and `dfpexecute` for double
(`:661`). A D-extension instruction reaches `dfpexecute`
(`rvss_processor.cpp:392`, from `ExecuteDouble()`), whose `switch (op)`
begins at `:699`.

In that switch the conversions run in order:

```
:844   case AluOp::FCVT_D_W:
:850   case AluOp::FCVT_D_WU:
:856   case AluOp::FCVT_D_L:
:862   case AluOp::FCVT_S_LU:     <- should be FCVT_D_LU
```

`FCVT_S_LU` already has its own case at `:482`, in `fpexecute`, where it
belongs and where it works. The one at `:862` is a **copy-paste slip
with the right body and the wrong label**:

```cpp
case AluOp::FCVT_S_LU:
{
    auto ula = static_cast<uint64_t>(ina);
    result = static_cast<double>(ula);   // `result` here IS a double
    break;
}
```

That body is exactly what `FCVT_D_LU` should do. Changing the label
alone would fix the instruction. Because the two labels sit in
different switches, the duplicate is not a compile error — it is simply
dead code in `dfpexecute`, since a single-precision op never arrives
there.

With no case, `FCVT_D_LU` reaches `default: break;` (`:1028`), leaves
`double result = 0.0;` (`:668`) untouched, and `:1050-1052` commits that
zero. The destination is **written with +0.0**, exactly as in 57 — not
left alone.

**Both models are affected.** `alu.cpp` is one shared file, and the rv5s
control unit maps the operation the same way, so rv5s selects the same
missing case.

### Fixed

In `981ebf7`, with the tests in `3e23f78`: the label, one word. The
diagnosis above was exactly right and the body needed no change.

Measured on `RVSSProcessor` and on all four rv5s variants. The last two
rows are the ones that distinguish `fcvt.d.lu` from `fcvt.d.l`, and they
are the reason an unsigned conversion needs its own case at all:

| source | before | after | correct | what `fcvt.d.l` gives |
|---|---|---|---|---|
| 0 | `0x0` | `0x0000000000000000` | `0x0000000000000000` | same |
| 1 | **`0x0`** | `0x3FF0000000000000` | `0x3FF0000000000000` | same |
| 965 | **`0x0`** | `0x408E280000000000` | `0x408E280000000000` | same |
| 2^53+1 | **`0x0`** | `0x4340000000000000` | rounds to 2^53 | same |
| **2^63** | **`0x0`** | `0x43E0000000000000` | +9.22e18 | `0xC3E0000000000000`, **negative** |
| **2^64-1** | **`0x0`** | `0x43F0000000000000` | +1.84e19 | `0xBFF0000000000000`, **-1.0** |

The caveat is off the entry, in `f22bc25`.


---

## 61. FIXED: the eight fused multiply-adds never wrote their destination

`fmadd`, `fmsub`, `fnmadd` and `fnmsub`, in both `.s` and `.d`, assemble
and run and leave the destination register exactly as it was. Not
zeroed, as in 57 and 60 — **not written at all**.

**Measured** (`atlas-verify/harness/livesweep`, real `RVSSProcessor`,
f1 preloaded with `0x40934800ABCDEF12`, five different source sets):

| program | f1 after |
|---|---|
| `fmadd.s f1, f2, f3, f4` | `0x40934800ABCDEF12` — **the sentinel, unchanged** |
| `fadd.s f1, f2, f3` (control, same preload) | `0x411C0000` (9.75) |
| `fmadd.d f1, f2, f3, f4` | `0x40934800ABCDEF12` — **unchanged** |

All eight behave the same across all five source sets.

**Mechanism — the dispatch, shared by both models.** The control unit is
not where this starts. `SetControlSignals` handles all four opcodes
(`src/processor/rvss/rvss_control_unit.cpp:126-133`, setting
`reg_write_ = true`), and `rs3` really is decoded and read
(`rvss_processor.cpp` `ExecuteFloat()`: `rs3 = (instruction >> 27) &
0b11111`, `reg3_value = registers_.ReadFpr(rs3)`).

The break is one level up, in the routing:

- `isFInstruction` (`src/common/instructions.cpp:1085`) and
  `isDInstruction` (`:1120`) switch only on opcodes `0b0000111`,
  `0b0100111` and `0b1010011`. **Neither has a case for `0b1000011`,
  `0b1000111`, `0b1001011` or `0b1001111`**, so both return false for
  every FMA.
- `Execute()` (`rvss_processor.cpp:188-196`) and `WriteBack()`
  (`:834-842`) use those two predicates to choose the float path. With
  both false, an FMA falls through to the generic integer path.
- The generic `switch (opcode)` in `WriteBack()` (`:856`) has no case
  for any FMA opcode either, so **no register is written**. That is why
  these read UNCHANGED rather than ZEROED: control never reaches a
  write, so there is no zero to commit.

**rv5s shares this half.** `rv5s_processor_h_nf.cpp:215-216` and
`rv5s_processor_h_f.cpp:285-286` call the same two shared predicates.

**Is fixing the predicates enough? No — and this is the 57 situation
again, one layer along.** Read, not run:

*The ALU implementations are correct.* `alu.cpp:330-348` (`fpexecute`)
and `:709-727` (`dfpexecute`) are

```cpp
case AluOp::FMADD_S:  result = std::fma(a, b, c);    break;
case AluOp::FMSUB_S:  result = std::fma(a, b, -c);   break;
case AluOp::FNMADD_S: result = std::fma(-a, b, -c);  break;
case AluOp::FNMSUB_S: result = std::fma(-a, b, c);   break;
```

and the same four for `_D`. Those match the RISC-V definitions, and —
unlike the broken conversions in 57 — they use the memcpy'd `a`, `b`,
`c`, not the raw `ina`. This half is sound.

*The ALU-op selection is not.* In rvss's `GetAluSignal`, only one of the
four opcodes has a top-level case at all:

| opcode | top-level case in `GetAluSignal` |
|---|---|
| `0b1000011` FMADD | `:586` — returns `FMADD_S` **unconditionally** |
| `0b1000111` FMSUB | **none** |
| `0b1001011` FNMSUB | **none** |
| `0b1001111` FNMADD | **none** |

`:586-589` sits directly under a `// TODO: correct this` comment
(`:584`) and ignores `funct2`, so `fmadd.d` would be executed as
`FMADD_S`. The block at `:871-882` that *does* distinguish `.s` from
`.d` by `funct2` is a **`funct7` case nested inside opcode `0b1010011`**,
so it can never be reached by an instruction whose opcode is
`0b1000011`. The three opcodes with no case fall through to the
function's final `return alu::AluOp::NONE;` (`:972`) — the same
fall-through as 57, with the same consequence once a write is reached.

So repairing `isFInstruction`/`isDInstruction` alone would, on rvss,
make **one** of the eight work (`fmadd.s`), run `fmadd.d` at the wrong
precision, and turn the other six from "writes nothing" into "writes
zero". That is a worse failure, not a better one.

**rv5s's control unit does not have this second hole.**
`rv5s_control_unit.cpp:96-97` covers the opcodes and `:382-387` selects
on `funct2` (`FMSUB_S`/`FMSUB_D`, `FNMADD_S`/`FNMADD_D`, …). On rv5s the
predicates may well be the only thing in the way.

### Fixed

In `07c756a`, with the tests in `3e23f78`. The entry above got both known
halves right, and there was a third nobody had looked for.

**1. The predicates.** `isFInstruction` and `isDInstruction` now cover
the four R4-type opcodes and classify by **fmt** (bits 26:25, `00`
single, `01` double) - because an R4-type's bits 31:25 are `rs3 << 2 |
fmt`, not a funct7. On rv5s that predicate turned out to be the single
gate on everything else: `rv5s_processor_base.cpp` decodes `frs3`, reads
`freg3_data`, sets `freg_write`, `rv5s_hdu.cpp` stalls on `frs3` and the
forwarding variants forward to it - all of it already written, all of it
behind that one `if`.

**2. The ALU-op selection, rvss only.** The unconditional
`case 0b1000011: return FMADD_S;` under its "TODO: correct this" is gone,
replaced by four top-level opcode cases that select on `funct2`. The
four fmt-aware blocks that had been sitting unreachable as funct7 cases
nested inside opcode `0b1010011` - 60 lines of correct, dead code - are
deleted.

**3. A third hole, in writeback, which only bites once the first two are
fixed.** `WriteBackFloat`/`WriteBackDouble` in **both** models chose
GPR-versus-FPR from funct7 alone:

```cpp
if (funct7 == 0b1010000 || funct7 == 0b1100000 || funct7 == 0b1110000)  // -> GPR
```

For an FMA those bits are `rs3 << 2 | fmt`. `fmadd.s fd, f1, f2, f20`
reads `0b1010000` - the pattern that means `feq.s`/`fcvt.w.s` - so the
result would have gone to the **integer** register `x[rd]`; `rs3` = 24
and 28 collide the same way, and `.d` collides with the `...0001` row.
Routing the eight without this would have turned "writes nothing" into
"corrupts a GPR", which is worse. All four sites now require opcode
`0b1010011`, and
`FloatCompleteness.FusedMultiplyAddDoesNotTouchIntegerRegisters` covers
the three colliding `rs3` values in both widths.

Measured on `RVSSProcessor` and on all four rv5s variants, destination
preloaded with `0x40934800ABCDEF12`:

| program | before | after | correct |
|---|---|---|---|
| `fmadd.d` 3,5,7 | **the sentinel** | `0x4036000000000000` | 22.0 |
| `fmsub.d` 3,5,7 | **the sentinel** | `0x4020000000000000` | 8.0 |
| `fnmsub.d` 3,5,7 | **the sentinel** | `0xC020000000000000` | -8.0 |
| `fnmadd.d` 3,5,7 | **the sentinel** | `0xC036000000000000` | -22.0 |
| `fmadd.s` 3,5,7 | **the sentinel** | `0x41B00000` | 22.0f |
| `fmsub.s` / `fnmsub.s` / `fnmadd.s` | **the sentinel** | `0x41000000` / `0xC1000000` / `0xC1B00000` | 8, -8, -22 |
| `fmadd.d(-1.0, +0.0, -0.0)` | **the sentinel** | `0x8000000000000000` | -0.0 |

And the case that makes a fused multiply-add worth having at all, with
`a = 1+2^-52`, `b = 1-2^-52`, `c = -1.0`, so that `a*b` is exactly
`1 - 2^-104`:

| | result |
|---|---|
| before | the sentinel, nothing written |
| **fused, one rounding (correct)** | **`0xB970000000000000`**, -4.93e-32 |
| multiplied then added, two roundings | `0x0000000000000000` |

`fmadd.d(inf, 0, 1)` is an invalid operation; the test asserts
quiet-NaN-ness rather than a payload, and this host produces
`0xFFF8000000000000`.

The caveats are off all eight entries, in `f22bc25`.


---

## 62. FIXED: `Reset()` ran on the UI thread while the processor thread was still executing

An intermittent abort, in two different shapes, from one cause.

**Reproduction.** 200 runs of `atlas-verify/harness/transcript` (which
drives the real `MainWindow`), each hermetic, on
`examples/ex_mem_fwd.s`, with the stock `vm_state/config.ini`:
`processor_type=single_stage` (so `RVSSProcessor`),
`hazard_detection=false`, `forwarding=false`, `cache_enabled=false`.

**6 of 200 aborted (3%).** Five were the cache assertion; the sixth was
something else, and the sixth is the one that explains both.

| shape | count |
|---|---|
| `cache.cpp:410` assertion, `getByteFromCache called on a cache line that is not present!` | 5 |
| glibc `malloc_printerr` — heap corruption | 1 |

Note that `cache_enabled=false` does not take the cache out of the
path. `MemoryController::readInstruction` (`memory_controller.cpp:95`)
is `return instruction_cache_.readWord(address);` unconditionally, and
neither `memory_controller.cpp` nor `cache.cpp` reads an enable flag at
all. Every instruction fetch goes through a cache whatever the config
says.

**Shape 1 — the assertion, on the processor's worker thread.** The
faulting thread is never the main thread:

```
Kites::Cache::getByteFromCache(unsigned long)        <- assert
Kites::Cache::readGeneric<unsigned int>(unsigned long)
Kites::Cache::readWord(unsigned long)
Kites::MemoryController::readInstruction(unsigned long)
Kites::RVSSProcessor::Fetch()
Kites::RVSSProcessor::Step()
Kites::RVSSProcessor::StepAndNotify()
Kites::RVSSProcessor::Run()
Kites::ProcessorManager::run()
Kites::ProcessorManager::runSlot()          <- queued slot invocation
QObject::event -> QThread::exec             <- a worker QThread
```

In all five, the **main** thread was inside `settle()`'s event loop
doing Qt painting (`QWidgetRepaintManager::paintAndFlush`,
`QWidgetPrivate::paintBackground`, `getOpaqueChildren`) — not in any
Kites code.

The assertion itself is a single-iteration invariant. `readGeneric`
(`cache.cpp:504-515`) does, per byte: if `findWay` says the line is
absent, `evictCacheLine` then `bringIn`, and then `getByteFromCache`.
Tripping the assert means the line was gone **again** between the
`bringIn` on `:511` and the lookup on `:513`.

**Shape 2 — the heap corruption, on the main thread, caught in the
act.** This one names the other party:

```
MainWindow::run(bool)
MainWindow::tryParseAndLoadProgram()
Kites::ProcessorManager::reset()
Kites::RVSSProcessor::Reset()
std::stack<Kites::StepDelta>::operator=(&&)
std::deque<Kites::StepDelta>::clear()
~StepDelta -> ~vector<Kites::RegisterChange> -> deallocate
malloc_printerr                              <- glibc: heap corrupted
```

`RVSSProcessor::Reset()` (`rvss_processor.cpp:1327-1352`) does two
things that matter here, with no lock and no check that the processor
has stopped:

- `memory_controller_.reset()`, which resets all three caches
  (`memory_controller.cpp:14-21`) — the exact mutation that would make
  a line vanish between `:511` and `:513`;
- `current_delta_.register_changes.clear()` and
  `undo_stack_ = std::stack<StepDelta>()`, while the worker thread is
  pushing into `current_delta_.register_changes` from `WriteBack()`.

So one call, from the UI thread, clears both the cache the worker is
fetching through and the delta vectors the worker is appending to.
Which shape you get depends on which it reaches first.

Every `ProcessorManager` connection is `Qt::DirectConnection`
(`processor_manager.cpp:38-64`), so a signal emitted on the worker runs
its slot on the worker, and a UI action runs on the UI thread — the two
meet on the same objects.

**Both sides of the race were caught in one core.** An earlier version
of this entry said no core catches a second thread inside the cache at
the instant of the assertion, and inferred shape 1's ordering from
shape 2. That caveat is **retired**. Hammering `reset()` in a tight loop
widened the window enough to catch the pair simultaneously:

| worker thread (asserting) | main thread, same instant |
|---|---|
| `Cache::getByteFromCache` | `vector<CacheChange::LineChange>::_M_move_assign` |
| `Cache::readGeneric<uint32_t>` | `Kites::CacheChange::operator=(&&)` |
| `Cache::readWord` | **`Kites::Cache::clearHistory()`** |
| `MemoryController::readInstruction` | **`Kites::Cache::reset()`** |
| `RVSSProcessor::Fetch` | `Kites::MemoryController::reset()` |
| `Step` / `StepAndNotify` / `Run` | `Kites::RVSSProcessor::Reset()` |
| `ProcessorManager::run` / `runSlot` | `Kites::ProcessorManager::reset()` |

The UI thread is inside `Cache::reset()` while the worker is inside
`Cache::getByteFromCache()`. Observed, not inferred.

**Stop is the dominant real-world trigger**, not a second Run.
`ProcessorBase::RequestStop()` *itself* called `Reset()`, so every press
of Stop (`main_window.cpp:306`) and every `~MainWindow`
(`main_window.cpp:996`) entered this race - and Stop is pressed while a
run is in progress by definition. That is why the transcript harness,
which triggers Stop, aborted at about 3%.

### The fix

Design (a)+(c), in `ed07da3` and `2178f46`, with the test in `6eb5412`.

`StopAndReset()` sets `stop_requested_`, wakes every place the worker
can block, waits on a new `run_state_mutex_`/`run_idle_condition_` pair
until the worker has left `Run()`, and only then takes `step_mutex_` and
clears. The wait is bounded at 3 s; on timeout **nothing** is cleared,
because a stuck UI is better than a corrupted processor.
`RequestStop()` no longer calls `Reset()` while holding `pause_mutex_` -
that was the lock-ordering hazard. The order is now one-way,
`run_state_mutex_` -> `step_mutex_`, never both held at once, and it is
written down as an invariant at the declaration site. `Undo()` and
`Redo()` take `step_mutex_` in both processors.

A second hole had to be closed before any of that held. A run is started
by posting `runSlot` to the worker; one still queued when a stop arrives
starts *afterwards*, because `Run()` opened with `ClearStop()` and so
discarded a stop that predates it. The processor had just been reset and
began stepping again, putting `Reset()` back alongside `Run()` - that is
what dereferenced an empty `last_breakpoint_pc_` in the rv5s loop and
what put the cache assertion back. `StopAndReset` bumps a stop epoch and
publishes the stop in one critical section; `requestRun` snapshots the
epoch on the UI thread, and `BeginRun` refuses any run whose epoch is
stale or that arrives while a stop is in flight (`stop_in_progress_`).

**The clear itself moved, in `3e44e05`, `663cb06` and `ae3c832`.**
`Run()` no longer opens with `ClearStop()` at all; that call is gone from
all four run loops. `ClearStopLocked()`
(`src/processor/processor_base.cpp`), which requires `run_state_mutex_`,
is now the only place a stop is ever cleared, and two entry points reach
it: `BeginRun()` for a run requested from the UI, and `MarkRunEntered()`
- via `RunScope` - for one entered directly by the REPL, the tests or a
harness. The clear therefore happens in the *same* critical section that
checks the epoch, so a stop either lands before the run is approved and
cancels it, or after the clear and survives. There is no third outcome.

The `ClearStop()` this entry described was check-then-act across an
unlock: it tested the epoch under `run_state_mutex_`, released the lock,
and only then wrote `stop_requested_ = false`. A stop landing in that
window was wiped and the worker parked in the untimed pause wait
(`rvss_processor.cpp:136`, `rv5s_processor_base.cpp:33`), which presents
as a hung Stop button. Measured on a patched out-of-tree copy, debug-run
stop cycles with a 3 s timeout: **47 of 60 (rvss) and 48 of 60 (rv5s)**
timed out with a 100 ms delay injected between the guard and the writes,
against 8 of 60 and 1 of 60 with the same delay injected *before* the
guard. The same delay moved across the guard is the whole difference, so
the window is guard-to-write and nothing else. With the fix in, 0 of 500
per processor. The 50 ms stop re-assert loop that had been masking this
is deleted; worst-case stop latency is 1 ms (rvss) / 0 ms (rv5s) either
way, so it bought nothing.

`663cb06` also makes the REPL report a failed `stop`/`reset` instead of
discarding the result (`command_handler.cpp:296`, `:309`), and disarms
`start_paused_` when a run is refused, so a Debug Run cancelled by a stop
no longer leaves the *next* plain Run silently paused. `ae3c832` adds
`ResetRace.DirectRunAfterResetStillExecutes`, which pins the direct-run
path: `reset()` -> `loadProgram()` -> `run()` executed nothing at all
(`pc == 0`, both processor types) while the stale stop survived.

### Evidence

| | before | after |
|---|---|---|
| reset hammer, 1000 cycles x 200 resets, per processor | 20 of 20 runs aborted on cycle 1 | rvss 1000 clean, rv5s 1000 clean |
| hang stress, 500 cycles per processor, 5 s watchdog | rv5s aborted at cycle 6 | 0 hangs, 0 aborts, 0 pending-run restarts |
| 308-iteration driver | 2 of 14 processes died | 300 iterations, 0 aborted |
| transcript, 200 runs | 6 aborted | 200 clean |
| `ResetRace.*` in `kites_test` | aborts the binary, 3 of 3 | passes, 50 of 50 runs |

The harness now distinguishes an abort from a result, so a run that dies
is not read as a transcript difference.

**Still open, deliberately** - see issue 63: the UI thread reads
worker-owned state through raw pointers during a run, and `breakpoints_`
and `last_breakpoint_pc_` are read in the `Run()` loop outside
`step_mutex_`. None of that is fixed here.


---

## 63. FIXED: The UI thread reads worker-owned processor state during a run

**Fixed in Phase 1b (`70348ff`).** Each processor has one state lock
(`src/processor/state_lock.h`). The run thread holds it while a step
changes the state (`StepAndNotify`). The UI takes it to read: the
register, memory and cache tables, the Cache tab's lab record and live
view resync, `ProcessorManager`'s counter getters (so the profiler's
`vm_state_table_model` too), and `Cache::reconfigure` and
`loadCustomPolicyScript`. Breakpoints are under their own mutex, and the
run loop tests them through `TakeBreakpointHit`, so the optional is
never read between a test and its use. `ProcessorManager::step()`,
`undo()` and `redo()` are refused while a run is going and not paused, as
the window already disabled them. A `step()` that comes while the run is on
its way to its pause (a Debug Run starts so) waits for the park, up to a
second, instead of being lost (`StateRace.AStepAsTheRunPausesWaitsForThePark`).

The rules (in `state_lock.h`): the run thread lets go of the lock before
it emits a signal or waits for input. The one exception is
`CacheLiveObserver`'s directly connected access handler, which takes only
its own mutex. Taking the lock twice on one thread aborts with a message,
so a slot that would deadlock is caught the first time it runs.

Tests (`test/state_race_test.cpp`, all five models): UI reads during a
run (`UiReadsDuringARun`); `step()` refused during a run and allowed
while paused; no signal emitted with the lock held (a mutation that
emitted program output under it fails this on every model); the double
take aborts. Under ThreadSanitizer (`-DATLAS_TSAN=ON`, `docs/TESTING.md`)
the reads gave 42 reports before the fix and none after. The run-control
mutexes became `std::mutex` / `std::condition_variable`, because
ThreadSanitizer cannot see `QWaitCondition` release its mutex inside Qt.
The text below is the original finding.

Issue 62 fixed the *writes*: `Reset`, `Undo` and `Redo` from the UI
thread can no longer land while the worker is inside `Run()`. The
**reads** are still unprotected, and so is one remaining write.

**Raw pointers handed straight to the views.** `ProcessorManager`
exposes the processor's own objects and `MainWindow` stores them in
widgets that repaint while the worker is running:

| site | what is handed out |
|---|---|
| `src/ui/main_window/main_window.cpp:104` | `getRegisterFile()` -> `RegisterContainer` |
| `:907` | `getRegisterFile()` again, on processor change |
| `:798` | `getMemoryController()` -> `MemoryTab` |
| `:800` | `getMemoryController()` -> `CacheTab` |
| `:911`, `:916` | the same controller, on processor change |

Every register the worker writes in `WriteBack()`, every cache line it
touches in `Fetch()`, can be read concurrently by a paint on the UI
thread. Nothing synchronises the two.

**Profiler counters.** `src/ui/processor_tab/vm_state_table_model.cpp:81-91`
reads `getProgramCounter()`, `getCycles()`, `getCPI()` and `getIPC()`
from the UI thread while the worker increments them.

**`breakpoints_`, and `last_breakpoint_pc_` with it.** A plain
`std::vector<uint64_t>` at `processor_base.h:104`, written by
`SetBreakpoints`/`AddBreakpoint`/`RemoveBreakpoint` from the UI thread
and read inside the `Run()` loop - `rvss_processor.cpp:124`, `:1074`,
`rv5s_processor_base.cpp:20` - **outside `step_mutex_`**. Protecting
only the setter would be false assurance, which is why issue 62 left it
alone: roughly 13 sites across three files, and the reads sit in the hot
loop.

`last_breakpoint_pc_` (`std::optional<uint64_t>`) is in the same
cluster, and it is the one with a demonstrated symptom. The rv5s loop
does

```cpp
if (last_breakpoint_pc_ && program_counter_ != *last_breakpoint_pc_)
```

which is safe single-threaded but not against a concurrent
`last_breakpoint_pc_.reset()`. A stress harness that called
`ProcessorManager::step()` during a run aborted on
`std::optional::operator*` -> `__glibcxx_assert_fail` inside
`RV5StageVM_Base::Run()`, i.e. an empty optional dereferenced between
the test and the use.

**How reachable is it?** Not from the UI as it stands: the transcript's
own role rows show `STEP`, `UNDO` and `REDO` with `enabled=0` during a
run, so the app disables exactly the actions that would provoke it. The
raw-pointer reads, by contrast, happen on every repaint and are
reachable now. The harness was corrected to respect the same
enablement, and the finding recorded here rather than dropped.

**Not fixed in this stage.** A fix means either a lock the `Run()` loop
participates in, or snapshotting state into the signal payload so the
views never touch live processor objects. Both are larger than the
reset fix and want their own stage.

---

## 64. `vm_state/` follows the working directory, so the app behaves differently per launch directory

`src/common/globals.cpp:11-25`:

```cpp
std::filesystem::path getWritableDataDirectory()
{
#ifdef __APPLE__
    ... HOME/Library/Application Support/Kites ...
#endif
    return std::filesystem::current_path();
}
std::filesystem::path invokation_path = getWritableDataDirectory();
std::filesystem::path vm_state_directory = invokation_path / "vm_state";
```

On Linux that is the **current directory**, captured at static-init
time. macOS gets a proper per-user location; Linux does not. Launch the
app from two directories and it uses two different `vm_state/`.

What is actually in there, and who reads it:

| file | read back? |
|---|---|
| `config.ini` | **never**. `src/config/config.cpp` contains no file I/O at all; the path is only `exists()`-checked and written (`utils.cpp:67`, `:489`). The processor, memory and cache settings in it are decorative - `cache_enabled=false` does not disable the cache, see 62. |
| `custom_pseudo_instructions.json` | **yes** - `custom_pseudo_manager.cpp:584`, `:607`, reached from `main_window.cpp:842` on every assemble. Custom pseudo-instructions therefore exist or not depending on where the app was started. |
| `temp.asm`, `disassembly.txt`, `errors_dump.json` | written then read back within the same operation |
| `registers_dump.json`, `vm_state_dump.json`, `memory_dump.json`, `cache_dump.json` | written only |

**Consequences seen in this work.** Every out-of-tree harness run from
the checkout wrote into the repository's own `vm_state/`; it is
gitignored, so no tracked file ever changed, but the runs were not
hermetic and `run_hermetic.sh` (which sets only the `XDG_*` variables)
did not isolate them. The harness runner now creates a sandbox
directory, copies `examples/` into it and `cd`s there before running, so
`vm_state/` is isolated too - proved by identical timestamps and an
identical aggregate md5 of the repository's `vm_state/` across a run.

Measured, for the record: an empty `vm_state/` and the repository's own
(which defines a custom pseudo-instruction `vlsi`) produce an identical
transcript. So the directory dependence is real but did **not** explain
the `b518` baseline - that was a missing `examples/ex_mem_fwd.s`, see
the note in 34.

**The durable fix** is to make `getWritableDataDirectory()` honour
`XDG_DATA_HOME` on Linux exactly as it already honours
`Application Support` on macOS - one function in `src/`, for a later
stage. Until then, launch directory is part of the app's configuration.

---

## 65. FIXED by 9bb534d (workaround): `kites-cli` segfaults before the REPL prompt, at `995d7ea` and at HEAD

**Re-checked in Phase 1b (`fix/runtime`): FIXED by `9bb534d`, as a
workaround** (see **56**). `atlas-cli` with no argument prints its prompt
and runs `load`, `run` and `info` (`CliSmoke.TheReplLoadsAndRunsOnAPipeline`).
The text below is the original finding.

Issue 56 recorded the CLI dying in **batch** mode on every program it
processes. It dies in **interactive** mode too, and earlier: with no
argument at all, before a single character of the prompt is printed.

| tree | `QT_QPA_PLATFORM=offscreen ./build/kites-cli` (no args) |
|---|---|
| `995d7ea`, the branch point | **SIGSEGV**, rc 139 |
| HEAD (`ae3c832`) | **SIGSEGV**, rc 139 |

Pre-existing, not a regression from this branch: `git diff --stat
995d7ea..HEAD -- cli/ CMakeLists.txt` is empty.

**Where.** `cli/main.cpp:51` constructs a `QCoreApplication`; the REPL
branch then constructs the processor at `cli/main.cpp:116`, before
`RunRepl` at `:138`. Backtrace under gdb, innermost first:

```
QGraphicsScenePrivate::init()                  <- SIGSEGV
Kites::CircuitScene::CircuitScene(QObject*)
Kites::RVSSCircuitScene::RVSSCircuitScene(QObject*)
std::make_unique<Kites::RVSSCircuitScene>()
Kites::RVSSProcessor::RVSSProcessor()
Kites::ProcessorFactory::RegisterVM<Kites::RVSSProcessor>(...)::{lambda()}
...
```

Every processor constructor builds a `CircuitScene`, which is a
`QGraphicsScene`, which needs a `QApplication` — a `QCoreApplication` is
not enough. This is the same fault as AGENTS.md "Harness Root Cause 1"
(`kites_test` crashing before it was given an offscreen `QApplication`)
and the same fault as issue 56, reached one step earlier. Issue 56 has
the mechanism in full: `DISABLE_GUI` is `PRIVATE` to `kites_cli`
(`CMakeLists.txt:135`) and never reaches `kites_core`, so the CLI links
a processor compiled with its GUI parts in.

**Consequence for this branch.** The REPL's direct `Run()` path — the
`reset` / `load` / `run` sequence at `command_handler.cpp:309`, `:277`,
which enters `Run()` with no `BeginRun()` — cannot be exercised through
the shipped binary at all. The bug issue 62 describes on that path is
real and is pinned by `ResetRace.DirectRunAfterResetStillExecutes` in
`kites_test`, which has a `QApplication`; it is simply unreachable from
`./build/kites-cli` today for this unrelated reason. Anyone verifying
the REPL by hand will meet this crash first.

Not fixed here: the fix is in `CMakeLists.txt`, which is outside this
branch's scope. See issue 56 for why an added `QApplication` would be
the wrong answer.

---

## 66. FIXED: only one of the four rv5s variants handled `ecall` at all

`handle_syscall()` is pure virtual on the base
(`rv5s_processor_base.h:104`) and all four variants override it. **Three
of the four overrides are never called.**

| variant | definition | called from |
|---|---|---|
| `RV5StageProcessorNHNF` | `rv5s_processor_nh_nf.cpp:332` | `rv5s_processor_nh_nf.cpp:204`, in `pipeline_execute()` |
| `RV5StageProcessorHF` | `rv5s_processor_h_f.cpp:461` | **nowhere** |
| `RV5StageProcessorHNF` | `rv5s_processor_h_nf.cpp:326` | **nowhere** |
| `RV5StageProcessorNHF` | `rv5s_processor_nh_f.cpp:625` | **nowhere** |

`grep -n handle_syscall src/processor/rv5s/*.cpp` returns exactly one
call site. In the other three files the SYSTEM opcode `0b1110011`
appears only inside the uncalled body, so their `pipeline_execute()` has
no branch for it and an `ecall` falls through to the ordinary ALU path:
it is decoded as an I-type with `funct3 == 0b000`, i.e. executed as an
`addi`-shaped instruction, and the pipeline continues to the next
instruction.

**`nh_nf` treats any SYSTEM instruction as exit, regardless of `a7`.**
The body at `rv5s_processor_nh_nf.cpp:332-341` tests only the opcode and
`funct3`; it never reads `a7`, so it does not distinguish
`SYSCALL_EXIT` (10) from `SYSCALL_READ` (63) or any other service, and
`ebreak` — same opcode, same `funct3`, differing only in the immediate —
takes the same path. Every one of them stops the processor and writes
`output_status_ = "ECALL_EXIT"`.

**Measured.** A short program ending in `li a7, 63` then `ecall` — `a7`
set to `SYSCALL_READ`, with nothing in the input queue — run on each
variant through an out-of-tree harness with a 6 s watchdog (breakpoints
cleared first, because `LoadProgram` auto-adds one at `program_size_`):

| variant | result |
|---|---|
| `rv5-nh-nf` | returns; the handler fires and the run stops at the `ecall` |
| `rv5-h-f`, `rv5-h-nf`, `rv5-nh-f` | return, `pc == 28`, program ran to the end |

**None of the four blocks.** This was worth measuring because
`SYSCALL_READ` is the one service that could park a run in an untimed
wait while a Stop is pending. It cannot here: the only
`input_cv_.wait()` in the tree is `rvss_processor.cpp:524`, and no rv5s
path reaches it. The only untimed waits the rv5s loops can enter are the
pause waits at `rv5s_processor_base.cpp:33` and `rvss_processor.cpp:136`,
both of which `StopAndReset` wakes.

Status at the time: **recorded, not fixed.** Three dead overrides and
an `a7`-blind fourth are simulator-semantics work, not threading work, and
AGENTS.md rule 4 kept core logic out of that branch.

### Answered from the code before the fix (base `19cf41f`)

- **Which stage reads a0/a7.** None reads a7. nh_nf acted on the opcode
  alone, in EX (`rv5s_processor_nh_nf.cpp:210-214`). The other three
  never reached their overrides.
- **Forwarded or stalled?** Neither, on any variant. An ecall encodes
  rs1 = rs2 = 0, so the hazard unit (`rv5s_hdu.cpp:39-57`) and the
  forwarding units never learn that it reads a0-a2 and a7.
- **Does an exit drain?** No. nh_nf returned from `pipeline_execute`
  before EX/MEM was latched, and the run stopped after that Step. The
  instruction just before the ecall had done MEM but not WB, so its
  register write was lost. A store just before the ecall survived (its
  MEM had run). Measured with the `lirepro` harness on
  `li a7,10; nop x4; li x5,5; ecall; li x6,9`, run through `DebugRun`:

  | | rv5-nh-nf | rv5-nh-f | rv5-h-nf | rv5-h-f |
  |---|---|---|---|---|
  | base, x5 / x6 | **0 / 0** (write lost) | 5 / **9** (no exit) | 5 / **9** | 5 / **9** |
  | after, x5 / x6 | 5 / 0 | 5 / 0 | 5 / 0 | 5 / 0 |

- **The worker-thread stop (62).** On the Run worker, `RequestStop` →
  `StopFromRunLoop` was correct. Stepping onto the ecall was not: it
  self-deadlocked. See 102.
- **rvss's own exit** called `exit(0)`. See 101.

### The fix (`e2eeacf`, `03e4c9d`, `24f763b`)

The design choice (the user's): the pipelines serve an ecall at
**writeback**, through the same service rvss uses.

- `RVSSProcessor::HandleSyscall` moved verbatim into
  `ProcessorBase::ServeSyscall(StepDelta &)` (`processor_base.cpp:528`).
  rvss calls it from Execute (`rvss_processor.cpp:419-421`), so the five
  models share one table: 1 print int, 2 print float, 3 print double,
  4 print string, 10 exit, 63 read (fd 0, with the input wait), 64 write
  (fd 1). Anything else prints "Unknown syscall number" on stderr and
  carries on (`:742`). 93 stays unknown.
- `RV5StageVM_Base::pipeline_writeback` serves an instruction with
  opcode `0x73` and funct3 0 (`rv5s_processor_base.cpp:682`), via
  `serve_syscall_at_writeback` (`:757`):
  1. Every older instruction has retired, so a0-a2 and a7 are
     architectural on every variant. No forwarding path and no stall was
     added for them.
  2. An exit drains by construction.
  3. Everything younger is flushed (IF/ID, ID/EX, EX/MEM, any
     `stall_cycles_`) and refetched from ecall + 4, as for a trap. This
     happens before MEM and EX run in that Step, so a store right after
     the exit never writes.
  4. The cost is three bubbles per ecall.
- The four `handle_syscall` overrides and their pure virtual are gone.
  nh_nf's ecall early-return is gone, so its ecall now flows down the
  pipe as a no-op like on the other three (`rv5s_processor_nh_nf.cpp:216`).
- `ebreak` (funct3 0, imm 1) is served exactly like `ecall` on all five,
  because that is the test rvss always used. Not changed here.
- Residue, not undone: a younger FP instruction that was in EX in the
  cycle before the flush has already written fcsr (`WriteCsr(0x003)`;
  see 72).

**Tests.** `test/ecall_syscall_test.cpp`, value-parameterized per model
(one ctest process per model and case, 40 tests). Each case runs
unpadded and padded. rvss, h-nf and h-f are asserted in both forms;
nh-nf and nh-f are asserted padded only, as their contract. The cases:
- print an int;
- read "42" and echo it;
- the same, with the input arriving 300 ms later;
- Stop while parked in the read;
- `li a7,93` immediately before an ecall, after an earlier `li a7,10`;
- a store right before the exit, and one right after it;
- an ALU write right before the exit;
- stepping onto the exit.

An `atexit` guard turns an `exit()` during a run into status 1. Without
it, the old rvss `exit(0)` made ctest report those tests as passed.

**Measured, not asserted:** with every case asserted unpadded on all
five, only `ReadsAnIntegerAndEchoesIt/rv5-nh-nf` fails. Its ordinary
`lbu`→`addi` and `mul`→`add` pairs have no forwarding. The ecall itself
is right unpadded on both no-hazard variants, because it reads at
writeback.

**Red** (base + tests only): 40 of 44 new tests fail, including all 40
ecall rows except `StopWakesARunWaitingForInput/rvss`; rvss's read wait
was already stop-aware. The nh-nf stepping row fails by its 10 s
watchdog.

**Controls** (out of tree, each reverted alone):
- `exit(0)` back → 35 of 40 red; only the five Stop-while-waiting rows
  pass, because they never exit.
- Exit via `RequestStop()` → exactly the five
  `SteppingOntoAnExitEndsTheProgramWithoutHanging` rows red, each at the
  10 s watchdog.
- The writeback service call removed → all 32 rv5s rows red, the 8 rvss
  rows green.
- The flush removed → `ReadsAnIntegerAndEchoesIt` and
  `ExitKeepsAStoreJustBeforeItAndDropsOneAfter`, on rv5-h-nf and rv5-h-f.

---

## 67. Intentional behaviour change: an `ecall` exit no longer resets the processor

At `995d7ea`, `RV5StageProcessorNHNF::handle_syscall()` called
`RequestStop()`, and `RequestStop()` called `Reset()` — from inside
`Run()`, on the worker's own thread. A program that ended in `ecall`
therefore wiped its own registers, memory and undo history at the moment
it finished, destroying exactly the state the user ran it to see.

That is gone and is **not** being restored. `RequestStop()` now
dispatches on the caller: `StopFromRunLoop()`
(`src/processor/processor_base.cpp`) returns true when the caller *is*
the run thread (`worker_in_run_ && run_thread_ ==
QThread::currentThreadId()`), publishes the stop, wakes the pause wait,
and does nothing else. The processor is left stopped with its final
state intact.

Two reasons, not one. It is the behaviour a user wants — a finished
program should leave its results on screen — and it is the only safe
behaviour, because the old path reset the processor while the loop it
was called from was still running, which is the same UI-thread-versus-
worker collision issue 62 is about, with the two parties on one thread.

**Also a performance fix.** Between `995d7ea` and `3e44e05`,
`RequestStop()` waited for the worker to leave `Run()` before resetting.
Called *by* that worker, that wait can only time out. Measured, `run()`
wall time on a program ending in `ecall`:

| tree | `rv5-nh-nf` | the other three variants |
|---|---|---|
| `995d7ea` | 0 ms (and reset its own state) | 0 ms |
| HEAD before `3e44e05` | **3016 ms** per `ecall` | 0 ms |
| HEAD (`ae3c832`) | 0 ms | 0 ms |

The other three are unaffected because they never call `handle_syscall`
at all — see issue 66.

**Update (66, 101, 102).** `handle_syscall` no longer exists. The exit
service is now `ProcessorBase::ServeSyscall`, on all five models. It
stops through `StopForProgramExit()` (`processor_base.cpp:749`), which is
`StopFromRunLoop()` on the run thread, exactly as described above. On a
manual step it does not call `RequestStop()` at all (102):
`StepAndNotify()` returns false, and `ProcessorManager::step()` then
takes the end-of-program path this entry describes, reset included.

**The change is confined to the worker-thread caller.** The only other
`RequestStop()` caller is `ProcessorManager::step()`
(`processor_manager.cpp:285`), which fires when a program finishes while
being stepped. That one runs on the UI thread, so `StopFromRunLoop()`
declines it and it still goes through `StopAndReset()` — it still
resets, exactly as it did at `995d7ea`. Nothing in `src/ui/` or `cli/`
depended on the `ecall` path resetting; anything that comes to depend
on it must call `reset()` explicitly.

### U6: every end keeps its state, not only the run-thread exit

This entry's intent was that a finished program leaves its results on
screen. It now holds for every way a program ends:
- a Run that runs off its end (it always did);
- an exit on the run thread (this entry);
- **stepping to the end in a Debug Run, including a stepped exit.**

The paragraph above saying that `ProcessorManager::step()` "still resets,
exactly as it did at `995d7ea`" is no longer true.
`ProcessorManager::step()` now calls `StopKeepingState()`
(`processor_base.cpp`, the `StopWorker(.., false)` path). It publishes
the stop, wakes the worker and waits for it to leave `Run()`, as
`StopAndReset` does, without the `Reset()`. A `step()` once
`ProgramEnded()` is a no-op.

Only Stop, a reload (`ProcessorManager::reset()`) and a processor switch
reset now. See 142 for the measurement and the tests.

---

## 68. FIXED: a glob scanned the whole filesystem on every build (and not from the file this entry first blamed)

Fixed in `52e202a`, one line. **The first version of this entry named the
wrong file**, and the correction is the interesting part, so both are kept.

### What it blamed, and why that was wrong

`test/CMakeLists.txt:7` globs a relative, unanchored pattern:

```cmake
file(GLOB_RECURSE TEST_FILES CONFIGURE_DEPENDS "*.cpp")
```

That *looks* like the culprit, and this entry said it was. It is not.
CMake resolves a relative pattern against the current source directory in
the `CONFIGURE_DEPENDS` verification step as well as in the glob itself,
and it was always recorded correctly, as
`.../Atlas/test/*.cpp`. Measured: that pattern is still in
`VerifyGlobs.cmake` after the fix, unchanged and absolute.

### What it actually was

`CMakeLists.txt:47`, in the **root** file:

```cmake
file(GLOB_RECURSE TEST_FILES CONFIGURE_DEPENDS "${TEST_DIR}/*.cpp")
```

`SRC_DIR` and `EXTERNAL_DIR` are set at `CMakeLists.txt:25-26`.
**`TEST_DIR` was never set anywhere in the project** — `grep -n TEST_DIR`
over every `CMakeLists.txt` and `*.cmake` returned that one line and
nothing else. So the pattern expanded to `"/*.cpp"`, an absolute path
rooted at `/`, and CMake recorded it in both build directories:

```cmake
# build-tests/CMakeFiles/VerifyGlobs.cmake:64   (before)
file(GLOB_RECURSE NEW_GLOB LIST_DIRECTORIES false "/*.cpp")
```

It is in `build/CMakeFiles/VerifyGlobs.cmake` too, at the same line, which
is the tell: `build/` is configured without `ENABLE_TESTS` and never reads
`test/CMakeLists.txt` at all.

The variable it defines is **dead**: the only readers of `TEST_FILES` are
`test/CMakeLists.txt:10` and `:56`, and line 7 of that file has already
re-set it in the subdirectory scope before either is reached. So the
project walked the filesystem twice per build to compute a list nobody
read.

### Measured, before and after

| | before | after |
|---|---|---|
| no-op `cmake --build build-tests`, best of 3 | **7.41 s** | **0.06 s** |
| `-- Configuring done` | 7.8 s | 0.5 s |
| a `.cpp` created under `/tmp`, outside the repo | `GLOB mismatch!`, `Re-running CMake...`, **22.93 s** | no mismatch, no re-configure, 0.06 s |
| `/*.cpp` in `VerifyGlobs.cmake` | line 64 of both build dirs | **gone**; all five recorded globs are absolute paths inside the checkout |

The stray-file reproduction, verbatim:

```
[0/2] Re-checking globbed directories...
-- GLOB mismatch!
  +/tmp/.../scratchpad/p11/stray_glob_probe.cpp
[1/2] Re-running CMake...
-- Configuring done (7.8s)
```

### The fix, and what it did not change

One line beside the other two: `set(TEST_DIR "test")`. Deleting the dead
glob would work equally well and is the obvious follow-up; defining the
variable keeps the root file's evident intent and is the smaller change.

`kites_test` still compiles **exactly the same 51 objects** — the 50
`test/*.cpp` plus `kites_test_autogen/mocs_compilation.cpp` — diffed
before and after. `CONFIGURE_DEPENDS` still works, checked both ways: a
new `test/zz_glob_probe_test.cpp` was picked up by a plain
`cmake --build`, with no manual cmake run, and registered as test #608;
deleting it took the count back to 607. Suite 607/607, reconciled by name
against the base: no test added, none removed.

As the first version of this entry said and still holds: the bad glob
never *compiled* anything foreign. The cost was a filesystem walk per
build and a spurious re-configure, not a correctness problem.

---

## 69. FIXED: `assemble(std::istream&)` reports every parse error as "Could not open the file."

The in-memory overload (`src/assembler/assembler.cpp:104`) exists so the
editor and tests can assemble without touching disk. It lexes and parses
correctly — but the moment the parser records a *second-tier* error, the
real diagnostic is replaced by an I/O message.

**Mechanism.** Every `errors::*` constructor is handed
`GetLineFromFile(filename_, line)` so the error can quote the offending
line. The stream overload has no file: `lexer->getFilename()` is a
placeholder, `GetLineFromFile` cannot open it, and it throws. The throw
escapes `assemble()` in place of the diagnostic the parser had just
recorded.

**Measured**, assembling one directive per run through the stream
overload. Every one of these is a different mistake, and every one
arrives as the same message:

| source | what comes out |
|---|---|
| `.double +1.5` | `Could not open the file.: iostream error` |
| `.double 1.` | `Could not open the file.: iostream error` |
| `.word 1.5` | `Could not open the file.: iostream error` |
| `.float 1e400` | `Could not open the file.: iostream error` |
| `.double nan` | `Could not open the file.: iostream error` |

**The file-path overload is unaffected** (`assemble(const std::string&)`,
`assembler.cpp:60`): it has a real file, `GetLineFromFile` reads it, and
the diagnostic survives with its line, column and category. The same
`.float 1e-400` that produces the message above produces this through the
file path:

```json
{ "line": 2, "column": 16, "endColumn": 22, "severity": "error",
  "category": "Assembler",
  "message": "Float literal '1e-400' is out of range for a 64-bit double" }
```

Who is exposed: nothing in the shipped app today. `MainWindow` writes the
editor text to `temporary_assembly_file_path` and calls the file overload
(`main_window.cpp:867`), and `getDiagnostics()` is the commented-out stub
of AGENTS.md known issue 3. It bites tests and harnesses that assemble
from a stream, which is why `test/float_literal_test.cpp` uses the file
overload throughout.

The fix is to stop making the error text depend on re-reading the source:
either pass the line text the lexer already has, or let `GetLineFromFile`
return an empty string instead of throwing when the file cannot be
opened. Not done here — it touches every error construction site in the
parser.

### Fixed

In `cf4dd92` (Phase 1a), the first of the two options: the lexer keeps
the source lines, the parser takes them, and all 38 error sites read
`Parser::sourceLine`, which falls back to the file and never throws. The
stream overload reports `Failed to parse stream: line N: <first
message>`. Test: `test/stream_parse_error_test.cpp` (6).

---

## 70. FIXED: a NaN result carried the input's payload and sign

RISC-V's F extension, "NaN Generation and Propagation": unless an
instruction says otherwise, a NaN **result** is the canonical NaN —
positive, quiet bit set, payload zero. `0x7FC00000` single,
`0x7FF8000000000000` double. The payload of an input NaN is not
propagated, and neither is its sign. This simulator propagated both.

Fixed in `ad36904`, with the tests in `45a2871`.

**Surveyed before changing anything**: 306 cases x 5 models = 1530 runs,
four NaN shapes per width, through assembled programs on real
processors. All five models agreed on every case but one (see 74).

| `fadd.s`, NaN operand | before | after | spec |
|---|---|---|---|
| `0x7FC00000` canonical qNaN | `0x7FC00000` | `0x7FC00000` | `0x7FC00000` |
| `0xFFC00000` negative qNaN | **`0xFFC00000`** | `0x7FC00000` | `0x7FC00000` |
| `0x7FE00000` high-payload qNaN | **`0x7FE00000`** | `0x7FC00000` | `0x7FC00000` |
| `0x7F800001` sNaN | **`0x7FC00001`** | `0x7FC00000` | `0x7FC00000` |

The same four rows for `fsub`, `fmul`, `fdiv`, `fsqrt`, all eight fused
multiply-adds, `fcvt.s.d` and `fcvt.d.s`, in both widths. The invalid
operations returned whatever the host produces, which for x86-64 is a
**negative** default NaN:

| | before | after |
|---|---|---|
| `inf - inf` | **`0xFFC00000`** / `0xFFF8000000000000` | canonical |
| `0 * inf` | **`0xFFC00000`** / `0xFFF8000000000000` | canonical |
| `inf / inf` | **`0xFFC00000`** / `0xFFF8000000000000` | canonical |
| `fma(inf, 0, 1)` | **`0xFFC00000`** / `0xFFF8000000000000` | canonical |
| `0 / 0`, `sqrt(-1)` | `0x7FC00000` / `0x7FF8…` — positive, by accident | canonical |

`fmin`/`fmax` needed nothing extra. Their rule is different — one NaN
operand returns the *other operand*, not a NaN — and the survey found
that half already correct in 32 of 32 cases. Only the both-NaN case
returns a NaN, and it is now canonical.

### Where, and why an allow-list

Every NaN result leaves through one of two exits of
`Alu::fpexecute`/`Alu::dfpexecute`, which the survey confirmed by
enumerating every `return` in both functions:

* the shared tail's float packing — all the arithmetic, `fmin`/`fmax`,
  the FMAs, `fcvt.d.s`, the int-to-float conversions, and `fsgnj*`;
* the tail's `is_int_result` return — `feq`/`flt`/`fle`, and `fcvt.s.d`,
  which goes that way because its result is a 32-bit single;
* everything else returns early and never reaches either: the
  float-to-int conversions, `fclass`, and the four `fmv` forms.
  `flw`/`fsw`/`fld`/`fsd` are not ALU ops at all.

The fix canonicalizes at those two points, driven by an **allow-list of
the 24 producers** rather than a list of exemptions. Counted from the
switch labels, the two functions carry 60 between them — 29 in
`fpexecute`, 31 in `dfpexecute`:

| exit | labels |
|---|---|
| the shared tail's float packing | 37 |
| the tail's `is_int_result` return | 7 |
| an early return, reaching neither point | 16 |

So **44 reach the tail, 24 canonicalize** — 23 at the float exit plus
`FCVT_S_D` at the `is_int_result` exit — and 20 do not: at the float
exit the six `fsgnj`/`fsgnjn`/`fsgnjx`, which must keep an operand's
payload and sign, and the eight integer-to-float conversions, which
cannot produce a NaN; at the `is_int_result` exit the six
`feq`/`flt`/`fle`, whose results are integers. The 16 early returns are
the eight `fcvt.w/wu/l/lu`, the two `fclass`, the four `fmv` forms, and
the two `ADD` labels the address path reuses.

Naming the producers means an op added to the tail later canonicalizes
nothing until someone decides it should; the other way round it would
silently start rewriting results. The `is_int_result` point tests for
`FCVT_S_D` by name, so `feq`/`flt`/`fle` cannot be caught by it.

*(An earlier version of this entry, of the commit message for `ad36904`
and of the stage report said "40 reach the tail, 26 canonicalize, 14 do
not". The 14 was right, for the float exit; the other two were a
miscount. The list in the code has always held these same 24 ops —
nothing about the behaviour changed, only the arithmetic describing
it.)*

A canonical single is returned in the low 32 bits, zero-extended — this
simulator's convention for every single, not the spec's. See 71.

---

## 71. A single is zero-extended in an f register, not NaN-boxed

RISC-V requires a 32-bit value held in a 64-bit `f` register to be
**NaN-boxed**: the upper 32 bits all ones, so that a single looks like a
qNaN to any double-precision operation that reads it. This simulator
zero-extends instead, everywhere and consistently.

Measured, and consistent in all five models: `fmv.w.x` of `0x3F800000`
leaves `0x000000003F800000`; `Alu::fpexecute` returns
`static_cast<uint64_t>(result_bits)` from a 32-bit pattern; every reader
takes the low 32 bits with `memcpy(&a, &ina, sizeof(float))`.

**It is self-consistent, which is why nothing has broken.** A
single-precision value written by one instruction is read correctly by
the next, because both ends agree. The deviation shows only against real
hardware and against a program that reads a single-width register with a
double-width instruction: on hardware that yields a NaN, here it yields
a small denormal double.

Touch points a fix would need, in order:

1. `Alu::fpexecute`'s single return — OR in `0xFFFFFFFF00000000`;
2. the `FMV_W_X` case and the `FCVT_S_D` path, which both hand back a
   32-bit pattern;
3. `flw` in the memory stage of rvss and of `rv5s_processor_base.cpp`
   (see 74, which has to be settled first);
4. every reader: the `memcpy(&a, &ina, sizeof(float))` sites are
   unaffected, but anything comparing a whole 64-bit register against a
   single's bits is not — including `test/float_test_support.h` and the
   float tests, which assert the zero-extended form today.

Deliberately not done as part of 70: canonical NaN is about the *value*
of a NaN result, boxing is about the *representation* of every single.
Mixing them would make both unreviewable.

---

## 72. FIXED: `fflags` is never written, and the flags it would hold are not RISC-V's

Four independent defects, all measured over the 1530 survey runs.

**1. `fflags` (CSR 0x001) is never written by anything.** It read `0` in
every one of those runs. `RegisterFile` keeps CSRs in a flat array
indexed by address (`registers.cpp:66-78`), so 0x001 `fflags`, 0x002
`frm` and 0x003 `fcsr` are three unrelated slots with no aliasing;
RISC-V defines `fflags` as `fcsr[4:0]`. The ALU writes **0x003** only
(`rvss_processor.cpp:358` and the rv5s equivalents), so a program that
reads `fflags` — the normal way to read the flags — gets zero.

**2. The bit order is reversed.** `alu.h:23-27` defines
`FCSR_INVALID_OP` as bit 0 … `FCSR_INEXACT` as bit 4. RISC-V's `fflags`
is NX bit 0, UF 1, OF 2, DZ 3, NV 4. Every flag is in the wrong place.

**3. Every double-precision op's status is narrowed to a bool.**
`Alu::dfpexecute` returns `std::pair<uint64_t, bool>` (`alu.h:376`)
while `fpexecute` returns `std::pair<uint64_t, uint8_t>`. The measured
`fcsr` values across the whole survey were `0`, `1` and `2` and nothing
else — doubles can only ever report "some flag" or "none".

**4. The write replaces rather than accrues.** `WriteCsr(0x003, …)`
stores the new value, so each instruction clears whatever the previous
one raised. RISC-V's flags are sticky until explicitly cleared.

A fix touches `alu.h`, `alu.cpp`, `rvss_processor.cpp` and four rv5s
variants, and it needs its own survey: the flag *values* the ALU
computes have never been checked against the spec either, only their
plumbing. That is why the canonical-NaN tests assert no flags at all —
asserting today's behaviour would pin an encoding that has to change.


**E4 (72 kept open by decision).** Two of its pieces moved:
- **Point 1, the aliasing, is fixed.** `fflags` and `frm` are now views of
  `fcsr` (`registers.cpp:77`, `:94`), for 104.
- **The FP status is written to `fflags`.** It used to replace all of
  `fcsr`, which since aliasing would also clear `frm`. On the pipelines
  it is written when the op retires (104), on rvss through
  `WriteFpStatus` (`rvss_processor.cpp:422`), with an Undo record (115).

Unchanged and still open:
- the reversed bit order;
- the bool D status;
- replace instead of accrue.

Measured after E4, identical on rvss, nh-nf and h-f:

| op | `fflags` | RISC-V's would be |
|---|---|---|
| `fdiv.s 1, 0` | `0x02` | DZ `0x08` |
| `fdiv.s 0, 0` | `0x01` | NV `0x10` |
| `fdiv.s 1, 3` | `0x10` | NX `0x01` |
| `fdiv.d 1, 0` and `0, 0` | `0x01` (the bool) | `0x08`, `0x10` |

A further consequence of "replace" is 116: FP loads and stores clear
the flags.


**Fixed in E5 (`5940e0f`; test `d2f6ce0`).** All of it, on all five models at once:
- **Bit order:** NX 0, UF 1, OF 2, DZ 3, NV 4 (`alu.h:25`).
- **Accrual:** the status is OR-ed into `fflags`. On the pipelines this happens at retirement (`rv5s_processor_base.cpp:705`), on rvss in `WriteFpStatus` (`rvss_processor.cpp:429`). The Undo record is unchanged, and the old value goes into it.
- **Full D flags:** `dfpexecute` returns `uint8_t` (`alu.h:378`).
- **Flag values against the spec.** Five corrections were needed beyond the plumbing:
  - `fcvt` to an integer raises NX when in range and inexact (`alu.cpp:423`);
  - `feq` raises NV on a signaling NaN, `flt`/`fle` on any NaN, and `fmin`/`fmax` on a signaling NaN (`alu.cpp:648`-`:722`, and the D twins). These never reach the host FPU with a NaN;
  - `fsqrt` of a **quiet** NaN raised NV. The negative guard `a < 0.0f` compiles to a signaling compare, which raises invalid on any NaN; it is now `std::isless` (`alu.cpp:563`, and the D twin);
  - FMA `0 * inf + qNaN` raised nothing, and RISC-V requires NV. The host returns the NaN quietly, so there is now an explicit check (`alu.cpp:500`, `:847`).

Measured after E5, identical on all five models (from `Fflags`):

| op | before | after (RISC-V) |
|---|---|---|
| `fdiv.s 1, 0` | `0x02` | DZ `0x08` |
| `fdiv.s 0, 0` | `0x01` | NV `0x10` |
| `fdiv.s 1, 3` | `0x10` | NX `0x01` |
| `fdiv.d 1, 0` / `0, 0` | `0x01` / `0x01` | `0x08` / `0x10` |
| `fsqrt.s` of qNaN | `0x01` | 0 |
| `fmadd.s 0, inf, qNaN` | 0 | `0x10` |

**Tests.** `test/fflags_test.cpp`: 20 programs × 5 models, 2888 flag words from `~/atlas-verify/e5/gen_fflags.py` (oracle `fpo.py`: exact `Fraction` arithmetic, all five modes, tininess after rounding).
- The cases cover fadd/fsub/fmul/fdiv/fsqrt and the four FMAs in .s and .d; every conversion; the compares, min/max, sign injection, fclass and fmv.x.
- Inputs: exact, inexact, overflow, underflow into subnormals, zeros, infinities, and quiet and signaling NaNs.
- Modes rne/rtz/rdn/rup, and rmm only off ties (113).
- `Accrual` ORs several ops into one read, keeps 31 across exact ops, and keeps DZ/NX across `fsw`/`flw`/`fsd`/`fld` (116).
- `CsrUndo …/FpFlagAccrual` covers Undo across accrued flags.

**Red** at `d2f6ce0`: 95 of the 100. `ConvertD3` passed only because a D op's old bool 1 equals NX.

**Test changed:** `DoubleFlags.FflagsAfterEachDoubleOp/DoubleOpsWriteFflags/*` (5). It set `fflags` to 31 and expected the replacing bool, which under accrual would read 31 every time. It now clears `fflags` and expects each op's full flags (`~/atlas-verify/e5/gen_dflags.py`).

**Controls** (each reverted alone in a throwaway worktree with `git apply -R`; full suite):
- the whole fix: 100 failures, the 95 red `Fflags` plus `DoubleFlags` × 5;
- accrual only (OR back to replace): `Fflags/Accrual/*` × 5;
- the `isless` guard only: `Fflags/ArithS3/*` and `ArithD3/*`, 10.

`CsrUndo …/FpFlagAccrual` does not fail under replace: Undo is consistent either way. It guards the Undo record, not accrual.

**Readers of the old layout:** none outside the ALU. No UI view decodes the bits; the register views show `fcsr` as a number. The docs JSON names `fflags` only in CSR examples. `FCSR_*` is used only in `alu.cpp`.

---

## 73. FIXED: `fcvt.w.s` saturates the wrong way for NaN, and has a boundary UB

The float-to-int conversions guard before converting —
`!isfinite(a) || a > max || a < min` — and saturate explicitly, so no
out-of-range `static_cast` runs on ordinary inputs. Seven of the eight
pick the saturation value with `(a < 0) ? min : max`, which sends a NaN
to the maximum, as the spec's table requires. `FCVT_W_S` alone
(`src/processor/alu.cpp`) uses `(a > 0 ? INT32_MAX : INT32_MIN)` — and
`NaN > 0` is false.

| | measured, all five models | spec |
|---|---|---|
| `fcvt.w.s` of a qNaN | **`0xFFFFFFFF80000000`** | `0x000000007FFFFFFF` |
| `fcvt.w.d`, `fcvt.l.s/d`, `fcvt.lu.s/d`, `fcvt.wu.s/d` of a qNaN | max, or 0 for unsigned | correct |

**A second, separate defect at the boundary.** `INT32_MAX` is 2147483647,
which as a `float` rounds **up** to 2147483648.0f. So for exactly that
input, `a > static_cast<float>(INT32_MAX)` is false, the guard does not
fire, and the else branch runs `static_cast<int32_t>(2147483648.0f)` —
out of range, and **undefined behaviour** in C++:

| input | measured here | spec |
|---|---|---|
| `0x4EFFFFFF` = 2147483520.0f, the largest in range | `0x7FFFFF80` | correct |
| `0x4F000000` = 2147483648.0f, one ulp past | **`0xFFFFFFFF80000000`** | `0x000000007FFFFFFF` |

The measured value is x86-64's "integer indefinite", which is what
`cvttss2si` returns on overflow. Being UB, it is not guaranteed to stay
that at another optimisation level or on another target. The same
rounding argument applies to `(float)INT64_MAX` and to the `.d` forms
against `INT64_MAX`; only the `.s`/`w` pair was measured.

Recorded, not fixed: this stage was canonical NaN, and these are
integer-result paths that leave through early returns and were never in
its allow-list.


### Fixed in E4 (`1b1bba5`; test `6776682`)

One helper, `convertToInteger` (`alu.cpp:373`), now serves all eight
`fcvt.{w,wu,l,lu}.{s,d}`:
1. round in the requested mode (`nearbyint`);
2. NaN gives the maximum;
3. range-check the **rounded** value against exact double bounds (-2^31,
   2^31, 2^32, ±2^63, 2^64) and saturate;
4. sign-extend 32-bit results.

NV keeps its pre-RISC-V bit (72).

**The boundary UB was worse than recorded.** The guard's
`static_cast<float>(INT32_MAX)` is evaluated at run time, in the
instruction's own rounding mode:
- under RNE/RUP/RMM it is 2^31, so the input 2^31 slipped past the guard
  into an out-of-range cast;
- under RTZ/RDN it is 2147483520, so the guard fired.

The result therefore depended on the mode. The same held for 2^32
(`wu.s`), 2^63 (`l.s`, `l.d`) and 2^64 (`lu.s`, `lu.d`).

`test/fp_to_int_test.cpp` comes from `~/atlas-verify/e4/gen_fcvt_int.py`:
- one program per (mnemonic, mode), 40 programs and 1500 conversions;
- inputs: NaNs, ±inf, ±2^31, 2^32, ±2^63 and 2^64 with their neighbours
  in each format, -0.0, negatives to unsigned types, and in-range ties;
- modes: rne/rtz/rdn/rup, and rmm off ties (113).

**Red:** 100 tests (20 programs × 5 models), with 33 wrong conversions
per model, identical on all five:

| | wrong | count |
|---|---|---|
| `fcvt.w.s` of 3 NaNs, 5 modes | gives INT32_MIN | 15 |
| 2^31 → `w.s`; 2^32 → `wu.s`; 2^63 → `l.s`, `l.d`; 2^64 → `lu.s`, `lu.d`; each under rne/rup/rmm | the UB cast (`0x80000000…` / `0`) | 18 |

**After:** 0. **Control** (reverted): the same 100 tests.

---

## 74. FIXED: rv5s sign-extended a loaded single; rvss zero-extends it

Found by the pass-through negative control of the NaN survey, and it is
the only case in 306 where the five models disagreed.

```
fsw f1, 0(x10)      # f1 = 0xFFC00000, a negative qNaN
flw f2, 0(x10)
```

| model | `f2` |
|---|---|
| rvss | `0x00000000FFC00000` |
| rv5-nh-nf, rv5-nh-f, rv5-h-nf, rv5-h-f | **`0xFFFFFFFFFFC00000`** |

rvss zero-extends the loaded word into the f register; all four rv5s
variants sign-extend it. Neither matches RISC-V, which NaN-boxes (71),
but **they do not match each other**, and that is the part that makes a
program's result depend on which model a student picked. Any single
whose bit 31 is set is affected — every negative single, not just NaNs.

Not fixed at the time: the fix is in the rv5s memory stage, outside
that stage's file, and it interacts with 71.

**Fixed (`7de4932`)** to match rvss and the convention 71 records
(zero-extended, not NaN-boxed). The FLW cast in `pipeline_memory` went
from `int32_t` to `uint32_t` (`rv5s_processor_base.cpp:568`; it was
`:560` at base). NaN-boxing stays open under 71.

`test/flw_zero_extend_test.cpp` runs `sw` of the word, then `flw f2`,
`fsd f2`, `ld x6`, padded, on all five models. Expected values come from
Python `struct`:

| word | f2 / x6 before, rv5s | after, all five |
|---|---|---|
| `0xBF800000` (-1.0) | `0xFFFFFFFFBF800000` | `0x00000000BF800000` |
| `0xC0200000` (-2.5) | `0xFFFFFFFFC0200000` | `0x00000000C0200000` |
| `0xFFC00000` (negative qNaN) | `0xFFFFFFFFFFC00000` | `0x00000000FFC00000` |

`fmv.x.w` is unchanged and pinned. It sign-extends into the x register
by the architecture (`alu.cpp:698-703`): `0xFFFFFFFFBF800000`, both
after `fmv.w.x` and after `flw`.

Red at base: `FlwZeroExtend.LoadedSingleIsZeroExtendedOnEveryModel`
fails and the `fmv.x.w` pin passes. The control (cast back to `int32_t`)
fails the same one test.

---

## 75. FIXED: `fdiv` by zero returns a NaN, not an infinity

`AluOp::FDIV_S` and `FDIV_D` in `src/processor/alu.cpp` test the divisor
and return `quiet_NaN()` for **any** zero divisor:

```cpp
if (b == 0.0f)
{
    result = std::numeric_limits<float>::quiet_NaN();
    fcsr |= FCSR_DIV_BY_ZERO;
}
```

IEEE 754 and RISC-V both say a finite non-zero divided by zero is
**±inf**, with the divide-by-zero flag raised; only `0/0` is a NaN, and
that one raises invalid rather than divide-by-zero.

| | measured | spec |
|---|---|---|
| `fdiv.s 1.0, 0.0` | **`0x7FC00000`** (a NaN) | `0x7F800000` (+inf), DZ |
| `fdiv.s -1.0, 0.0` | **`0x7FC00000`** | `0xFF800000` (-inf), DZ |
| `fdiv.s 0.0, 0.0` | `0x7FC00000` | NaN, but with NV, not DZ |

Canonicalization does not help and was not applied to hide it: after
`ad36904` the wrong answer is simply a *canonical* wrong answer. The
canonical-NaN tests deliberately leave `x/0` out, so that nothing pins
this behaviour.

Not fixed: it is a value defect in an op the canonical-NaN stage only
passed through, and it deserves its own red test and control.


### Fixed in E4 (`d8d9e41`; test `9bb4442`)

The special case is gone and the host division decides
(`alu.cpp:533`, `:866`): ±inf with FE_DIVBYZERO for x/±0, NaN with
FE_INVALID for 0/0 and inf/inf. NaN results are canonicalized as before.

`test/fdiv_zero_test.cpp` comes from `~/atlas-verify/e4/gen_fdiv.py`,
an IEEE oracle on bit patterns. It has 23 pairs per format:
- ±1, ±inf, max, ±subnormal by ±0;
- 0/0, ±inf/±inf;
- NaN operands (quiet, signalling, negative);
- 0/x, subnormal/inf, and plain quotients.

**Red:** 90 tests, the 18 x/±0 cases × 5 models. 0/0 and NaN operands
were already right.

**After:** 0. **Control** (reverted): the same 90.

**Flags (recorded, not asserted; 72):** x/0 gives `fflags` `0x02` (the
old DZ bit 1), 0/0 gives `0x01` (the old NV bit 0); `fdiv.d` gives the
bool 1 for both. See the table under 72.

---

## 76. FIXED: an FP instruction's integer source did not see the instruction before it

`fcvt.{s,d}.{w,wu,l,lu}`, `fmv.{w,d}.x` and the base address of
`flw`/`fld`/`fsw`/`fsd` read an **x** register. On the two forwarding
variants that read was taken straight from the architectural register
file in the execute stage, so a producer still in the pipeline was not
seen:

```
    li t0, 3
    fcvt.d.l f1, t0
    fmadd.d f4, f1, f1, f1
```

| model | f1 before | f4 before | after |
|---|---|---|---|
| rvss | `0x4008000000000000` | `0x4028000000000000` | unchanged ✓ |
| rv5-h-nf | `0x4008000000000000` | `0x4028000000000000` | unchanged ✓ |
| **rv5-h-f** | **`0x0`** | **`0x0`** | `0x4008…` / `0x4028…` |
| **rv5-nh-f** | **`0x0`** | **`0x0`** | `0x4008…` / `0x4028…` |
| rv5-nh-nf | `0x0` | `0x0` | still `0x0` — by design, see 77 |

Measured identically through a bare processor and through
`ProcessorManager::run()`, which is the path `MainWindow` drives. Padding
every dependent pair with four `nop`s made all five models correct, which
is what identified it as a hazard rather than an arithmetic fault.

Fixed in `6912b0c`, with the tests in `9ce7f61`
(`test/fp_int_source_hazard_test.cpp`, every case at producer distance 0,
1, 2 and 3 on all five models).

### Three defects, one root

Five bits of an instruction are read as both an x index and an f index,
and the datapath decided which one it meant by comparing `funct7` against
bare constants.

**1. The read bypassed forwarding, twice.** The FP execute path read
`registers_.ReadGpr(rs1)` before the forwarding mux and then **again
after it**, under a comment that called the second one a "re-apply
GPR-read override" — so a forwarded value would have been discarded even
if one had existed. And with forwarding enabled the hazard unit returns
`STALL_NONE` for everything but load-use (`rv5s_hdu.cpp`: *"All other
hazards … are solved by the forwarding unit"*), so the stall that makes
`h_nf` correct was deliberately suppressed. The override is gone; the
read now goes through `forwardedIntegerSource()`, which is the integer
path's own rule — EX/MEM, then MEM/WB, then the register file, with the
`rd != 0` guard — in one shared place so the two cannot drift.

**2. An R4-type is not a funct7, and this hit every model.** `fmadd`,
`fmsub`, `fnmadd` and `fnmsub` carry `rs3 << 2 | fmt` in bits 31:25. So
`rs3 = f26` reads `0b1101000`/`0b1101001` and `rs3 = f30` reads
`0b1111000`/`0b1111001` — exactly the four patterns that meant "this
instruction's rs1 is an integer register":

| | before | after | correct |
|---|---|---|---|
| `fmadd.d f4, f1, f2, f26` with 3, 5, 7 | **`0x401C000000000000`** (7.0, the value of f26) | `0x4036000000000000` | 22.0 |
| `fmadd.s f4, f1, f2, f30` with 3, 5, 7 | **`0x40E00000`** (7.0f) | `0x41B00000` | 22.0f |

It returned the addend because rs1 was replaced by `x[1]`, which was 0,
and `0*5+7 = 7`. **rvss, `h_nf` and `nh_nf` were wrong here too** — four
failing assertions each in the red run — so this half is not a pipeline
bug at all. The named predicate
`instruction_set::readsIntegerSource()` requires opcode `0b1010011`
before looking at funct7, and replaces all fourteen hand-written copies
(`rvss_processor.cpp`, `rv5s_processor_base.cpp`, and all four variants).
Same family as the writeback collision in 61, at the other end of the
datapath.

**3. Neither write-enable flag says which register file.** The control
unit sets `reg_write` for every OP-FP instruction and `freg_write` for
every F/D instruction, while `rd` and `frd` carry the same five bits. So:

| | before | after |
|---|---|---|
| `fcvt.d.l f5, t1` then a consumer reading **x5** | **`0x43D0070000000000`** — f5's bit pattern converted as an integer | `0x4008000000000000` |
| `fcvt.l.d t0, f6` (writes x5) then a consumer reading **f5** | **wrong** | correct |

`producerWritesGpr()` and `producerWritesFpr()` ask the instruction
instead, mirroring the writeback decision, and the FPR mux skips rs1
entirely when rs1 is an integer register.

`MEM_WB_Register` gained `prev_instruction` for this: at that stage
`prev_reg_write` and `prev_freg_write` are both set for an F/D
instruction, so the flags alone cannot tell the classes apart.

### Its mirror, and what was deliberately not changed

This entry fixed the FP side: an FP instruction reading an x register.
The integer side had the same hole in the other direction - an ordinary
integer instruction reading an x register whose index matched a pending
f destination - and it was not found until the follow-up stage widened
the test matrix. See **79**, fixed in `f8870d5`.

`h_nf` and `nh_nf` keep reading the architectural register file, which is
correct for their contract — `h_nf` stalls until the value is
architectural, `nh_nf` has no hazard handling by design — and took only
the predicate change. Five controls, each reverting one part of the fix,
fail a different named test; the full set is in the stage report.

---

## 77. `li` of a large constant is a dependent chain, and the no-hazard variants run it anyway

`li` is a pseudo-instruction. For anything outside a 12-bit signed
immediate the assembler expands it into a chain of `lui`, `slli` and
`addi` (`src/assembler/parse_formats/pseudo_formats.cpp`, the `li` arm),
each step depending on the previous, **with no `nop`s between them**.

`rv5-nh-nf` and `rv5-nh-f` have no hazard detection. Measured:

| | rvss | rv5-h-nf | rv5-h-f | **rv5-nh-nf** | **rv5-nh-f** |
|---|---|---|---|---|---|
| `li x5, 0x3FF0000000000000` then read x5 | `0x3FF0…` | `0x3FF0…` | `0x3FF0…` | **`0x0`** | **`0x0`** |
| `li t0, 3` (one `addi`) | 3 | 3 | 3 | 3 | 3 |

So a one-instruction `li` is fine and a multi-instruction one silently
produces garbage — on the two models a student is most likely to pick
when asked to see what a pipeline without interlocks does.

**This is the variants behaving as designed.** A processor with no hazard
detection does not interlock, and the contract says the programmer
inserts the `nop`s. The defect is that nothing says so: the assembler
expands `li` into a chain the chosen processor cannot execute, and
neither the editor nor the run reports anything. Every float test in this
repository builds its constants one byte at a time with four `nop`s
between dependent pairs for exactly this reason
(`test/float_test_support.h`).

**Correction: the rv5-nh-f cell was wrong.** Re-measured with the
out-of-tree `lirepro` harness, both stepped and through `DebugRun`, at
three commits:
- HEAD;
- `424b41d`, where this entry was written;
- `9ce7f61`, before the 76 fix.

At every one, `li x5, 0x3FF0000000000000` leaves x5 =
`0x3FF0000000000000` on nh-f, and so does a consumer back to back
(`addi x6, x5, 0`).

The expansion is `addi x5, x0, 1023; slli x5, x5, 52`
(`pseudo_formats.cpp:213-232`). Every `li` chain is lui/addi/slli: ALU
producers at distance 0, which nh-f's EX/MEM forwarding covers
(`rv5s_processor_nh_f.cpp:279`). So it is **not an nh-f forwarding
defect and not load-use**.

The one thing that did go wrong on nh-f was an *FP* consumer:
`fmv.d.x f1, x5` gave `f1 = 0x3FF` at `9ce7f61`. That was defect 76,
fixed in `6912b0c`. Only the nh-nf cell (x5 = 0) stands. It has no
forwarding, and `li` cannot be padded from the source.

**The pair that genuinely needs a nop on nh-f** is a load (`lb`, `lh`,
`lw`, `ld`, `lbu`, `lhu`, `lwu`, `flw`, `fld`) followed immediately by an
instruction reading its destination. nh-f never calls
`check_data_hazard`, and no forwarding path has the value before the end
of MEM. Measured with `ld x5; addi x6, x5, 0`: nh-f x6 = 0 at distance
0, right at distance 1.

The processor chooser's note for nh-f ("dependent instructions need nops
between them", `processor_choice.cpp:98-99`) therefore overstates it;
that note was deliberately not edited in this stage.

`test/li_forwarding_nh_f_test.cpp` pins both facts: five multi-instruction
constants with a distance-0 consumer, and load-use with one nop, on rvss,
nh-f, h-nf and h-f. It passes at base (there was nothing to fix). Its
control, disabling nh-f's EX/MEM forward to operand A
(`rv5s_processor_nh_f.cpp:279`), fails
`LiForwardingNhF.MultiInstructionLiAndItsConsumerBackToBack`.

Suggested, not implemented: a warning from the assembler when a
pseudo-instruction expands to more than one instruction and the selected
processor has no hazard detection — the expansion already knows how many
instructions it emitted, and `ProcessorManager` already knows the model.
Not done here: it crosses from the assembler into the UI's notion of the
current processor, and it needs its own design.

---

## 78. FIXED: The hazard unit reads every instruction's rs1 as an f index too, and stalls on a bare index match

`check_data_hazard` (`src/processor/rv5s/rv5s_hdu.cpp:39-46`) pulls both
readings out of the same five bits, for every instruction, whatever its
class:

```cpp
uint8_t if_id_rs1  = (instruction >> 15) & 0x1F;   // GPR reading
uint8_t if_id_frs1 = (instruction >> 15) & 0x1F;   // FPR reading, same bits
```

The GPR half is right, and is why `h_nf` was correct throughout 76 — it
sees an FP instruction's integer source and stalls for it. The FPR half
has no such excuse: it compares an **integer** instruction's rs1/rs2
against a pending FP destination, so an index match with no dependency
raises `fpr_hazard` and stalls.

**Measured**, two programs identical but for one register number:

```
    fadd.d f5, f1, f2        # or f9
    addi   s0, t0, 1         # t0 is x5: index 5
```

| | rv5-h-nf | rv5-h-f |
|---|---|---|
| FP destination **f5**, consumer reads **x5** | **32 cycles** | 30 cycles |
| FP destination f9, consumer reads x5 | 30 cycles | 30 cycles |

So the bare index match costs **two cycles** on `h_nf`.

**`h_f` is affected too, and an earlier version of this entry said it was
not.** The claim was that forwarding mode returns `STALL_NONE` for
everything but load-use, so the false positive has no path to a stall.
It has one: a float **load** sets `id_ex_reg_.mem_read`, which is the
load-use branch, and `fpr_load_use` there compares `id_ex_reg_.frd`
against `if_id_frs1` — which for an integer consumer is simply its rs1
bits. Measured, `fld`/`flw` into fN followed by `addi s0, t0, 1` where
t0 is x5:

| | rv5-h-f | rv5-h-nf |
|---|---|---|
| `fld f5` — index 5 collides with rs1 | **21 cycles** | **22 cycles** |
| `fld f9` — no collision | 20 | 20 |
| `flw f5` | **21** | **22** |
| `flw f9` | 20 | 20 |

One cycle on `h_f`, two on `h_nf`, for a dependency that does not exist.
`s0` is `0x5B` (91) in all eight runs.

**It is a performance artefact, not a correctness one**: `s0` is
`0x5B` (91) in all four runs. A program's results do not change, only
its cycle count — which matters here, because cycle counts are the thing
this simulator exists to teach.

The fix is the same shape as 76 and 79: ask what the consumer reads
rather than matching an index. `instruction_set::readsIntegerSource()`
already exists for the rs1 half, and the FPR comparisons should apply
only to instructions that read F registers at those positions.

Not fixed: this stage was told to measure it and leave it. Note that
`stall_cycles_` reads 0 in all four runs, so the counter does not track
these stalls; the cycle count is the measurement.


**Fixed in E5 (`06c9034`; test `3568935`), together with 105.** The hazard unit now asks:
- which of rs1, rs2 and rs3 the consumer really reads, and from which file: `instruction_set::sourceRegisters` (`instructions.cpp:1215`). lui, auipc, jal, fence, ecall and the `csr*i` forms read nothing;
- which file the producer in flight really writes: `producerWritesGpr` / `producerWritesFpr`, on the EX/MEM instruction, a new `EX_MEM::prev_instruction` (`pipeline_registers.h:99`), and the ID/EX instruction for load-use (`rv5s_hdu.cpp:43`, `:85`).

Cycles, measured at the red commit and after. The expected counts come from `~/atlas-verify/e5/gen_hdu.py`: pipeline rules applied to spec read/write sets, not from the code.

| case (`HduFalseStall`) | h_nf before → after | h_f before → after |
|---|---|---|
| `ld x5` → `addi x6, x5, 1` (real) | 25 → 25 | 22 → 22 |
| `fld f5` → `addi x6, x5, 1` | 25 → **23** | 22 → **21** |
| `ld x5` → `fadd.d f6, f5, f7` | 28 → **24** | 23 → **22** |
| `ld x5` → `lui x6, 0x28` | 25 → **23** | 22 → **21** |
| `ld x5` → `auipc x6, 0x28` | 25 → **23** | 22 → **21** |
| `ld x8` → `jal x0, 8` | 28 → **26** | 25 → **24** |
| `flw f5` → `fadd.s f6, f5, f1` (real) | 28 → **26** | 23 → 23 |
| `addi x5` → `lui x6, 0x28` | 25 → **23** | 21 → 21 |
| `fadd.d f5` → `addi x6, x5, 1` | 25 → **23** | 21 → 21 |

**Red** at `3568935`: **13** tests, every changed cell in the table above. The commit message says 14; that is a miscount, and 13 was re-counted by the control.

**Control** (the fix reverted alone, full suite): the same 13 —
- `HduFalseStall/{FldThenIntegerIndex, LdThenFpIndex, LdThenLui, LdThenAuipc, LdThenJal}/{rv5-h-nf, rv5-h-f}`;
- `HduFalseStall/{FlwThenFpUse, AluThenLui, FpAluThenIntegerIndex}/rv5-h-nf`.

The real dependencies still stall exactly as the rules say. The `flw` case's h_nf drop is a further false stall the test caught: the following `addi x6, x0, 6` has 6 in bits 24:20, which matched the fadd's f6.

Values are unchanged on rvss, h_nf and h_f in every case. Livesweep and modelsweep (unpadded hazard chains, all five models) keep their md5s.

The forwarding units still match the immediate bits of lui/auipc/jal and forward an operand that is then discarded (105). That does not change values or timing, and is left as it is.

---

## 79. FIXED: an FP result reached a plain integer consumer

The mirror of 76, in the **integer** forwarding block. 76 fixed the FP
side — an FP instruction reading an x register. This is an ordinary
integer instruction reading an x register whose index happens to match a
pending **f** destination.

`ex_mem_reg_.alu_result` is latched for every instruction
(`rv5s_processor_h_f.cpp`, the EX/MEM latch), the control unit sets
`reg_write` for every OP-FP instruction
(`rv5s_control_unit.cpp:91-93`), and `rd` carries the same five bits as
`frd`. The integer forwarding block asked only `reg_write && rd != 0`,
so an FP producer writing `f5` forwarded its floating-point result into
any consumer reading `x5`.

**Measured** before the fix, in a clean worktree at `424b41d` with only
the test added: **60 failing assertions on rv5-h-f and 60 on rv5-nh-f,
zero on rvss, rv5-h-nf and rv5-nh-nf.** Every producer reached every
consumer kind, at producer distance 0 and 1:

| consumer | role of the colliding register |
|---|---|
| `addi s0, t0, 1` | rs1 |
| `add s0, t5, t0` | rs2 |
| `sd t0, 0(t6)` | store data |
| `ld s0, 0(t0)` | load base |
| `beq t0, t5, skip` | branch operand |

with producers `fadd.d f5`, `fadd.d f10`, `fcvt.d.l f5`, `fmadd.d f10`,
`fld f10` and `flw f5`.

Fixed in `f8870d5`: the two integer forwarding guards in each forwarding
variant now ask `producerWritesGpr()` — the helper 76 already added —
instead of `reg_write` alone. Store-data forwarding reuses `forward_b`,
so the same two guards cover it.

**The guard is not too strict, and that is asserted rather than
assumed.** `FpProducersThatWriteAGprStillForward` covers the three FP
instructions that really do write an integer register — `feq.d` then
`addi`, `fcvt.l.d` then `add`, `fmv.x.d` then `sd` — all of which must
still forward, at distance 0 and 1, and do.

Five controls, one mutation each, each failing exactly one named test:
dropping the guard at the integer EX/MEM or MEM/WB site fails
`FpProducerDoesNotReachAPlainIntegerConsumer`; dropping it at either FP
site, or inside `forwardedIntegerSource`, fails
`AnIndexIsNotARegisterClass`.

Those same controls answer a question 76 left open — whether the
`fcvt.l.d` → `f5` alias passes at distance 2 and 3 because a guard works
or because the producer has gone. Dropping the FP EX/MEM guard fails
**distance 0 only**; dropping the FP MEM/WB guard fails **distance 1
only**. Neither control touches distances 2 and 3, so those pass
because the producer has left the pipeline and the consumer reads the
architectural register file, not because anything guards them.

**Not fixed, and not covered by any test:** `SetActiveWireNames()` in
both forwarding variants (`rv5s_processor_h_f.cpp:128,145` and
`rv5s_processor_nh_f.cpp:121,140`) tests `reg_write && rd != 0` the same
way, so the circuit diagram lights a forwarding wire that is not
forwarding. Cosmetic; no result depends on it.

---

## 80. `stall_cycles_` is a countdown, not a total, and the UI calls it "StallCycles"

`stall_cycles_` (`src/processor/processor_base.h:183`) is used by the
rv5s variants as the **number of stall cycles still owed**, not as a
running total. `RV5StageProcessorHF::Step` sets it to `stalls_needed - 1`
when a hazard starts (`rv5s_processor_h_f.cpp:231`) and decrements it
while the stall is being served (`:220`), so once the pipeline catches up
it is back to **0**.

Measured, the two programs from 78 and from the load-use measurement:
every run that provably stalled — `h_nf` taking 32 cycles where 30 would
do, `h_f` taking 21 where 20 would do — finished with
`stall_cycles_ == 0`. The cycle count is the only evidence a stall
happened.

Who reads it:

* `ProcessorManager::getStallCycles()` (`processor_manager.cpp:404`)
  returns it straight through;
* the processor tab shows it in the VM state table under the key
  **`StallCycles`** (`src/ui/processor_tab/vm_state_table_model.cpp:40`,
  `:92-93`);
* `ProcessorBase::DumpState` writes it to `vm_state.json` as
  `"stall_cycles"` (`processor_base.cpp:557`).

So a student watching that row sees 0 almost always, and a small number
only in the instant a stall is being served. The name promises a total.

Not fixed, and worth saying why it is not a one-liner: `Undo`/`Redo`
save and restore it (`rv5s_processor_base.cpp:897`, `:958`) as part of
the step delta, so changing its meaning changes what those replay. A
cumulative counter would want to be a second field.

### U5 (`ee94683`)

A total now exists beside the countdown, as this entry suggested.
`total_stall_cycles_` counts every cycle h_nf or h_f puts a bubble in
ID/EX, and it is saved in the step delta for Undo and Redo.
`ProcessorManager::metrics()` reports it. The Processor tab's
"StallCycles" row and the Profiler's "Stall cycles" row now show the
total, and n/a on the three models without a hazard unit.
`getStallCycles()` still returns the countdown.

---

## 81. FIXED: the circuit view lit a forwarding wire that was not forwarding

`SetActiveWireNames()` decided which forwarding wires to highlight with
the same bare test the datapath used before 79:

```cpp
if (ex_mem_reg_.reg_write && ex_mem_reg_.rd != 0)            // h_f.cpp:128
if (mem_wb_reg_.prev_reg_write && mem_wb_reg_.prev_rd != 0)  // h_f.cpp:145
```

and the same two in `rv5s_processor_nh_f.cpp:121,140`. `reg_write` is
set for every OP-FP instruction and `rd` carries the same five bits as
`frd`, so `fadd.d f5, …` followed by any instruction reading x5 lit the
integer forwarding path although after 79 nothing travels along it.

**Fixed**, with the same substitution 79 made, at all four sites:
`producerWritesGpr(…instruction, …reg_write)` from
`rv5s_forwarding.h:55`, which both files already included.

**There was no FPR site to change.** All four guards cover GPR-indexed
wires, and neither `SetActiveWireNames` lights an FPR forwarding wire at
all — worth recording, because the entry as filed implied there might be.

Measured on h-f and nh-f, union of `active_wires_` over every cycle,
before → after. The three wires are the only CONDITIONAL ones:
`P2_to_FDU_rs1`, `P2_to_FDU_RS2` and `P4EB_to_FWD_unit` are in the
constructor's backbone (`h_f.cpp:68-70`) and are on regardless, which is
why the original entry's list of four was half backbone.

| producer, then a consumer reading t0 (x5) | `FDU_to_FMUX1_cntrl` | `FDU_to_fMUX2` | `FDU_to_FMUX3` |
|---|---|---|---|
| `fadd.d f5`, adjacent | 1 → **0** | 1 → **0** | 1 → **0** |
| `fadd.d f5`, two nops apart | 1 → **0** | 0 → 0 | 1 → **0** |
| `addi t0`, adjacent | 1 → 1 | 1 → 1 | 1 → 1 |
| `addi t0`, two nops apart | 1 → 1 | 0 → 0 | 1 → 1 |
| `fcvt.l.d t0`, adjacent | 1 → 1 | 1 → 1 | 1 → 1 |
| `fcvt.l.d t0`, two nops apart | 1 → 1 | 0 → 0 | 1 → 1 |

`fcvt.l.d` is the case that stops the fix over-reaching: it is an F
instruction that really does write the integer register t0 (funct7
`1100001`), and `producerWritesGpr` recognises it, so its wires stay
lit.

Covered by `test/forwarding_wire_test.cpp`. No Spy was needed:
`active_wires_` (`processor_base.h:193`) and `SetActiveWireNames()`
(`:288`) are both public, and `StepAndNotify` calls the latter every
cycle (`rv5s_processor_base.cpp:69`).

Still **not run in the GUI** — the assertion is about the contents of
`active_wires_`, which is what `CircuitScene::updateCircuitState` reads
(`circuit_scene.cpp:156-184`); nobody opened a window and watched a wire
go dark.

Two things found beside it, both open: the distances at which these
wires light are not the distances at which the machine forwards (95),
and nothing checked that a lit name is a wire that exists (93).

---

## 82. FIXED: Undo into the middle of a program, then continue, lost every register write

Found while testing that `MEM_WB_Register::prev_instruction` survives an
Undo. It does. This was a different defect, and an older one: measured
identical at `47ff007`, before any commit on the branch that added that
field.

```
    li t0, 3
    fcvt.d.l f1, t0
    fmadd.d f4, f1, f1, f1
```

| run, `rv5-h-f` | pc | cycles | retired | x5 | f1 | f4 |
|---|---|---|---|---|---|---|
| straight, 10 steps | 40 | 10 | 3 | **3** | `0x4008…` | `0x4028…` |
| step 3, **undo 1**, step 8 — before | 40 | 10 | 3 | **0** | **0** | **0** |
| step 3, **undo 1**, step 8 — after | 40 | 10 | 3 | 3 | `0x4008…` | `0x4028…` |

Undoing **to the start** replayed correctly and undoing the **last** few
cycles replayed correctly, which is why the two existing undo tests
missed it; an Undo that landed in the middle and was then continued
finished with the right PC, the right cycle count and the right retired
count and the wrong architectural state.

### What it really was

`RV5SControlUnit::GetAluSignal` (`src/processor/rv5s/rv5s_control_unit.cpp:105`)
discarded its `ALUOp` argument — it was `(void)ALUOp;`, with a comment
saying the boolean "is ignored in this design" — and switched on the
**member** `alu_op_`, declared in
`ControlUnit` (`src/processor/control_unit_base.h:53`) and written only
by `SetControlSignals()`, which only `pipeline_decode()` calls
(`rv5s_processor_base.cpp:199`).

`Step()` runs the stages backwards — WB, MEM, EX, ID, IF
(`rv5s_processor_h_f.cpp:203-256`) — so the Execute stage read the row
the **previous** cycle's decode left behind. Correct while the machine
only ever moves forwards, and invisible for exactly that reason. It is
the same "the cycle runs backwards" arrangement that
`MEM_WB_Register::prev_*` exists for (`rv5s_processor_base.cpp:440-455`),
except that `prev_*` lives in a pipeline register and `alu_op_` does not.

`RV5StageStepDelta` and `PipelineRegisterChange`
(`rv5s_processor_base.h:9-27`) carry the four pipeline registers and the
counters, **not `control_unit_`**. So `Undo()` (`:853-916`) restored
every pipeline register byte for byte and left `alu_op_` holding the
undone cycle's row. Traced on `rv5-h-f`, the straight run and the replay
at the same cycle:

```
straight  cyc=2 CU.alu_op=1 | ID/EX 00300293 rd=5 rw=1 imm=3 asrc=1 aop=1
UNDO      cyc=2 CU.alu_op=3 | ID/EX 00300293 rd=5 rw=1 imm=3 asrc=1 aop=1
```

Every pipeline register matches; `alu_op_` is 3 where it should be 1.
The replayed `addi t0, x0, 3` then took ALUOp row 3 instead of row 1 and
latched `ex_mem_reg_.alu_result = 0`. x5 = 0 follows, then f1 = 0.0 by
forwarding, then f4 = 0.

**It was not only registers.** On a program that stores, the same wrong
row produced a wrong address:

```
straight  cyc=8 CU.alu_op=0 | EX/MEM 10703023 alu=0x0000000000000100   # sd t2, 256(x0)
replay    cyc=8 CU.alu_op=1 | EX/MEM 10703023 alu=0x0000000000000001
```

Row 1 with `sd`'s funct3 (`0b011`) is `SLTU`, and `SLTU(x0, 256)` is 1,
so the store went to **address 1** and overwrote the program's own
instruction bytes; the later `ld` read them back as data
(`x28 = 0x130000001305A003`).

Three things that were suspected and are **not** the cause, each checked
in the code: the redo stack **is** cleared on a new step
(`finalize_step_delta`, `rv5s_processor_base.cpp:150-154`); register
changes are recorded as (old, new) pairs (`:617`, `:701`, `:750`) and
re-applied correctly in both directions; and no write-enable or
write-back latch is mis-restored.

### Measured, before and after

Every `(N, k)` with `1 ≤ k ≤ N ≤ T`, in two sequences — `step N, undo k,
step (T−N+k)` and `step N, undo k, redo k, step (T−N)` — compared
against a straight run of `T` cycles on all 32 GPRs, all 32 FPRs, 512
bytes of memory, the PC, the cycle count, the retired count,
`stall_cycles_` and `branch_mispredictions_`. Cells that ended somewhere
other than the straight run:

| program (T) | cells | rvss | nh-nf | nh-f | h-nf | h-f |
|---|---|---|---|---|---|---|
| the reported program, padded (16) | 272 | 0 | **15** | **15** | **15** | **15** |
| the reported program, unpadded (12) | 156 | 0 | **10** | **19** | **13** | **19** |
| a store and a load back (21) | 462 | 0 | **10** | **10** | **10** | **10** |
| a loop with a taken branch (36) | 1332 | 0 | 0 | 0 | 0 | 0 |

After the fix every one of those cells is 0, on all five models and all
four programs. **RVSS never had it**: it has no pipeline, so decode and
execute run in the same `Step()` and the member is always the row the
instruction in EX wants.

The failures land on particular cycles, the ones where the undone
decode's row differs from the row the replayed EX needs: cycles 2 and 7
for the padded program, 7 and 12 for the store program, and 2, 3 or 5
for the unpadded one depending on the model. Five of the ten store-
program cells on each variant also lost the stored byte and corrupted
the text segment.

**Every failing cell was `step → undo → step`.** `step → undo → redo →
step` never failed, because `Redo` leaves the machine at cycle N, which
is exactly where the last forward decode left `alu_op_` — the lost state
happened to already hold the right value. That is why
`test/rv5s_undo_redo_test.cpp`, which only ever does Step → Undo →
**Redo**, never caught it, and the UI offers precisely the sequence that
breaks: undo a cycle, then press Step.

The same matrix driven through `ProcessorManager` — `main_window.cpp:379-381`
→ `processor_manager.cpp:278, 313, 317` → `StepAndNotify()` / `Undo()` /
`Redo()`, i.e. what the toolbar buttons call — reproduces it with the
same landing cycles, and is clean after the fix. That matrix has to stop
at the drain point: `ProcessorManager::step()` calls `RequestStop()` once
`StepAndNotify()` reports the program exhausted
(`processor_manager.cpp:282-286`), and `RequestStop()` is a full
`StopAndReset()` (`processor_base.cpp:190-212`), so stepping past the end
through the UI path wipes the processor by design.

### The fix

`ID_EX_Register::alu_op` (`pipeline_registers.h:71`) already holds the
same row, latched at decode (`rv5s_processor_base.cpp:243`) and restored
by `Undo` with the rest of the register. The new
`RV5SControlUnit::GetAluSignalFor(uint32_t instruction, uint8_t alu_op)`
takes the row as an argument and holds the table;
`GetAluSignal(uint32_t, bool)` keeps its virtual signature and delegates
with `alu_op_`, so `ControlUnit` and RVSS are untouched. All fourteen
rv5s call sites pass `id_ex_reg_.alu_op`: twelve live (three in each of
`rv5s_processor_h_f.cpp`, `h_nf.cpp`, `nh_f.cpp`, `nh_nf.cpp`) and two in
`rv5s_processor_base.cpp:782, :818`, inside `execute_float` and
`execute_double`, which have no callers.

Nothing about the ALU row now survives a cycle boundary, so there is
nothing for a snapshot to miss. One deliberate behaviour change: on a
stall ID/EX is a bubble with `alu_op = 0`, where `alu_op_` kept the
stalled instruction's row, so a bubble's `alu_result` can differ. A
bubble carries `rd = 0` and `reg_write = false`, so nothing forwards or
writes back from it; the suite and the live sweep are the check.

`test/rv5s_undo_continue_test.cpp` sweeps the whole matrix. Controls, in
a throwaway worktree at the fix commit: reverting **one** call site
(`rv5s_processor_h_f.cpp:363`) fails `rv5-h-f` alone, 10 cells per
program; reverting all twelve reproduces the table above exactly;
bending one bit of the oracle fails all 272 of 272 cells on all five
models, so the comparison is live.

---

## 83. FIXED: The cache's own undo history is never called, so Undo doubles the counters

**Fixed in Phase 1b (`b2f7d26`).** Every layer records what a step
changed: each cache returns a `CacheChange` (lines, counters, its
geometry generation), main memory a `MainMemoryChange` (the first change
to each byte), and the processor keeps both in its own step record
(`StepDelta::memory_system_change`). Undo and Redo restore them directly,
without counting as accesses. The old 100-entry `UndoBuffer` is gone.
Exception: Undo past a cache reconfigure, see **163**. Tests:
`test/cache_undo_test.cpp` (step k / undo j / step j and redo j equal an
uninterrupted run in registers, memory, raw main memory, and L1, L2 and
I$ counters and lines, on all five models; 20 cases failed before) and
`test/memory_history_test.cpp`. The text below is the original finding.

`Cache` has a per-step undo history — `beginStep`, `commitStep`,
`undoStep`, `redoStep` (`src/processor/cache/cache.cpp:329, 339, 358,
368`, declared `cache.h:118-121`, with a comment saying one entry is
pushed per processor step so "the history stays in step with the
processor's"). **Nothing calls any of the four**, in `src/` or in
`test/`. The processors' `Undo` rewinds memory byte by byte through
`memory_controller_.writeByte` (`rv5s_processor_base.cpp:882-890`) —
deliberately through the cache, so the undone value does not linger in a
dirty line — and never touches the cache's line state, its replacement
order or its statistics.

Measured on the store-and-load program, 21 cycles, step 17 / undo 10 /
continue, after the fix for 82, so the architectural state matches
exactly:

| | L1 hit | L1 miss | L2 hit | L2 miss | I$ hit | I$ miss |
|---|---|---|---|---|---|---|
| straight, `rv5-h-f` | 0 | 2 | 0 | 13 | 12 | 4 |
| replay, `rv5-h-f` | **10** | 2 | **9** | **16** | **18** | **7** |
| straight, rvss | 0 | 2 | 0 | 13 | 12 | 4 |
| replay, rvss | **1** | 2 | 0 | **16** | **19** | **7** |

Two things inflate them: the replayed cycles access the cache a second
time, and `Undo`'s own `writeByte` calls count as accesses and allocate
lines. So the cache statistics the UI shows, and anything derived from
them, are not a function of the architectural state once Undo has been
used — they are a function of how the user got there. The architectural
state is correct; only the bookkeeping is not. RVSS has this too.

Not fixed here. The machinery to fix it already exists and is unwired:
the processors would have to call `beginStep()`/`commitStep()` around
each step and `undoStep()`/`redoStep()` from `Undo`/`Redo`, and `Undo`
would then rewind the bytes without going through the cache at all.

**E8 (still open).** Re-checked: the four functions still have no callers. E8's eviction count is in the same history (`CacheChange::old/newEvictionCount`), so wiring the history would rewind it too; until then Undo inflates it like the other counters.

---

## 84. FIXED: the processor chooser matched its own rows by text, and preselected by enum order

The chooser was a `QTreeWidget` with five rows of literal text declared
in `src/ui/dialogs/processor_dialog.ui`, and the selection was turned
back into a `ProcessorType` by comparing the **selected row's text**
against five string literals in the `.cpp`:

```cpp
QString processorType = selectedItem->text(0);
if (processorType == "Single cycle processor")                       // :27
    emit vmSelected(ProcessorType::RVSS);
else if (processorType == "5 statge Processor w/o hazard detection w/o forwarding")
    emit vmSelected(ProcessorType::RV5Stage_NH_NF);                  // :33
...
```

Two faults, neither of which could bite a test, because nothing tested
the dialog:

1. **The strings are the API.** Rewording a row, fixing its spelling, or
   translating it makes the chain fall through every arm and emit
   nothing at all - the dialog closes, `vmSelected` never fires, and the
   processor silently does not change. Three of the five rows read
   "5 **statge**", so the typo could not be corrected without breaking
   the dialog.
2. **The preselect assumed the .ui's row order was the enum's.**

```cpp
ui->treeWidget->setCurrentItem(ui->treeWidget->topLevelItem(static_cast<int>(currentVMType)));
```

   Reordering the rows in Designer, or inserting a model into
   `ProcessorType` anywhere but the end, would open the dialog showing a
   different processor from the one that is loaded. Nothing asserted the
   two orders agreed.

**Fixed.** The tree is gone. Two radio buttons and two checkboxes
describe the processor by what it HAS, and the relation between three
check marks and five models is four free functions with no Qt in them,
`src/processor/processor_choice.{h,cpp}`:

```cpp
ProcessorType   processorTypeFor(bool pipeline, bool hazard, bool forwarding);
ProcessorChoice processorChoiceFor(ProcessorType type);
const char     *processorDescription(ProcessorType type);
const char     *processorNote(bool pipeline, bool hazard, bool forwarding);
```

`test/processor_choice_test.cpp` pins all eight combinations and the
round trip for all five types without constructing a widget;
`test/processor_dialog_test.cpp` drives the dialog offscreen. There is no
string comparison and no `static_cast<int>` preselect left anywhere.

Controls, on patched copies out of tree at the fix commit:

| control | red tests, of 25 |
|---|---|
| (a) `(pipeline, hazard, no forwarding)` returns `NH_NF` instead of `H_NF` | **4** - `ProcessorChoice.EveryCombinationOfTheThreeControlsMapsToOneModel`, `.TheInverseRoundTripsForEveryProcessorType`, `ProcessorChooserDialog.TheRoundTripThroughSingleCycleKeepsTheModel`, `.OkEmitsTheModelTheControlsSpellOut` |
| (b) the check boxes ignore the radio state and stay live | **2** - `ProcessorChooserDialog.ItOpensShowingTheProcessorThatIsLoaded`, `.SingleCycleGreysTheBoxesWithoutClearingThem` |
| (c) the status label is not refreshed on a change | **2** - `ProcessorStatusLabel.ItFollowsEveryProcessorChange`, `.TheFiveLabelsAreAllDifferent` |

The two checkboxes are greyed, not cleared, when Single-cycle is
selected, so Pipeline -> Single-cycle -> Pipeline returns the same model.
Opened on Single-cycle they are greyed but **ticked**: ticking Pipeline
then lands on hazard detection + forwarding rather than on
`RV5Stage_NH_NF`, the variant that silently evaluates a dependent chain
to zero (entry 77).

The note under the controls is entry 77's "suggested, not implemented"
warning in its cheapest form - not an assembler diagnostic, just a line
in the chooser saying what the chosen combination costs. Each clause is
this code's behaviour: with forwarding the hazard unit stalls only on a
load-use (`src/processor/rv5s/rv5s_hdu.cpp:82-104`); without it, until
the producer has written back (`:106-117`); and
`rv5s_processor_nh_nf.cpp` and `rv5s_processor_nh_f.cpp` never call
`check_data_hazard` at all.

---

## 85. FIXED: The Profiler's own counters are dead: one is never written, one only grows, and nothing resets either

`Profiler` (`src/profiler/profiler.h`) keeps three maps and a count
array. Two of the four are not maintained.

**`getLineExecutionCount()` always returns 0.** It reads
`m_lineNumberToExecutionCounts` (`src/profiler/profiler.h:52`), and that
member is only ever cleared (`src/profiler/profiler.cpp:15`) and read
(`:47-48`). Nothing in `src/` writes it. The counting happens on the far
side of the signal, in a member of the same name belonging to a
different class:

```cpp
void ProfilerEditor::incrementLineExecutionCountSlot(int lineNumber)
{
    m_lineNumberToExecutionCounts[lineNumber]++;   // profiler_editor.cpp:113
}
```

read back by the gutter at
`src/ui/profiler_tab/execution_count_gutter_column.h:39-40`. So the
numbers exist, but only inside the widget that draws them; the Profiler's
public accessor for them is a constant zero. Measured during this stage:
`test/processor_switch_profiler_test.cpp` had to count signal emissions
instead, because the accessor could not distinguish "profiling works"
from "profiling is unplugged".

**`m_instructionTypeCounts` accumulates across loads.**
`setLineNumberToInstructionTypeMapping` clears
`m_lineNumberToinstructionType` but not the count array, then increments
into it (`profiler.cpp:57-69`). `ProcessorManager::loadProgram` calls it
on every load (`processor_manager.cpp:86`), so loading the same program
twice reports every instruction type twice. The commented-out
`setInstructionTypeCounts` just above it (`profiler.cpp:25-38`) did start
with `m_instructionTypeCounts.fill(0)`.

**Nothing clears either.** `Profiler::Reset()` (`profiler.cpp:13-18`) is
the function that would, and it has **no callers** anywhere in `src/` or
`test/`. `ProfilerTab` connects `profilerReset` to
`ProfilerTab::resetProfilerView`, whose body is empty
(`profiler_tab.cpp:68-71`).

**`updateInstructionTypeCountsSignal` has a connection and no emitter.**
`ProfilerTab` connects it to the table model
(`profiler_tab.cpp:37-38`); the only `emit` of it in the tree is inside
the commented-out block at `profiler.cpp:37`. The instruction-type table
is therefore filled once at construction
(`profiler_tab.cpp:26-28`) and never updated.

**Read, not run**, except for the first point, which the stage's test
exercised directly. Not fixed here: this is a UI-stage branch and the
profiler is its own piece of work. The shape of the fix is to make
`Profiler` the one that counts - have `processorClockedSlot` increment
its own map before emitting - and to call `Reset()` from `loadProgram`.

Separately, `processorClockedSlot` subscripts with `operator[]`:

```cpp
int executedLine = m_instructionNumberToLineNumber
[static_cast<unsigned int>(processorState.lastExecutedPC / 4)];   // profiler.cpp:75-76
```

so a PC with no mapping - `INVALID_PC / 4` on any pipeline bubble -
inserts a new entry and reports line 0 rather than being skipped.

### Fixed in U5 (`d47dbcc`, `be73b34`; tests `4205d96`, `0ef563a`)

All four defects, and three more that the red test found:
- The counts accumulated: `d47dbcc` zeroes them on each mapping.
- `updateInstructionTypeCountsSignal` had no emitter: `d47dbcc` emits it.
- The profiler now owns the line counts (`be73b34`). It counts
  **retirement**, from the change in `ProcessorState::instructionsRetired`,
  with the retiring PC in `ProcessorState::retiredPC`.
- Undo takes the undone retires back, and Redo (flagged by
  `ProcessorManager::redo`) replays them.
- `find` replaces `operator[]`, so a bubble's PC no longer counts as line 0.
- `Reset()` is called by `loadProgram` and `changeProcessor`, and
  `resetProfilerView` clears the gutter.

The three found on the way:
- Undo and Redo emit `processorClockedSignal`
  (`rvss_processor.cpp:1109`, `:1177`; `rv5s_processor_base.cpp:1124`,
  `:1185`), so each added a count.
- A Run that is stopped emits one more clock, which also added a count.
- The pipelines counted `id_ex_reg_.pc`, which a taken branch can still
  flush.

Measured by `ProfilerLineCounts` (25 cases, 20 red at `0ef563a`): the
line counts add up to InstructionsRetired after every Step, Undo and Redo,
on all five models.

---

## 86. A pipelined `Run()` stops dead on a breakpoint `LoadProgram` planted, and the GUI only escapes it by accident

`ProcessorBase::LoadProgram` ends every load by planting a breakpoint at
the address one past the last instruction:

```cpp
program_size_ = counter;
AddBreakpoint(program_size_, false); // address      // processor_base.cpp:256-257
```

`RVSSProcessor::Run()` never reaches it: its loop is
`while (!stop_requested_ && program_counter_ < program_size_)`
(`rvss_processor.cpp:117`), so it exits the moment the PC gets there.

`RV5StageVM_Base::Run()` keeps going while the pipeline drains:

```cpp
while (!stop_requested_ && (program_counter_ < program_size_ || !is_pipeline_drained()))
```
(`rv5s_processor_base.cpp:11`). Those drain cycles run with
`program_counter_ == program_size_`, which **is** the planted
breakpoint, so the loop sets `pause_requested_`, emits
`processorPausedAtBreakpointSignal` and waits on
`pause_wait_condition_` (`:20-33`) with nobody to resume it.

**Measured.** A test that called `ProcessorManager::run()` after
`loadProgram` hung on every rv5s model; four `gdb` backtraces taken five
seconds apart were identical, all parked in
`QWaitCondition::wait` inside `Kites::RV5StageVM_Base::Run()`. RVSS
completed the same program in 0.04 s.

**The GUI does not hit this, for a reason that is not the breakpoint's.**
`MainWindow::tryParseAndLoadProgram` calls
`setBreakpoints(editor->getBreakpoints())` immediately after
`loadProgram` (`main_window.cpp:896-897`), and
`ProcessorBase::SetBreakpoints` **clears the list first**
(`processor_base.cpp:428-435`). So the planted breakpoint is wiped on
every load, by a call made for an unrelated purpose. Remove or reorder
that one line and every pipelined Run in the window stops at the end of
the program instead of finishing.

**`kites-cli` would hit it, and cannot be used to show it.** `ExecuteLoad`
calls `manager.loadProgram` and then clears only its own
`state.breakpoints` (`command_handler.cpp:188-191`); nothing pushes an
empty list down to the processor, and `CommandType::RUN` calls
`manager.run()` directly (`:277`). So `load <file> --vm rv5-h-f` then
`run` has nothing to wipe the planted breakpoint with. That is **read,
not run**: the REPL never gets that far, because it segmentation-faults
during startup - see entry 87.

Not fixed here. Two candidate fixes, neither obviously right without
knowing what the planted breakpoint is for: stop planting it and let the
loop condition end the run, or have the rv5s loop ignore a breakpoint at
`program_size_` while draining.

**final/tidy:** once 87 was fixed the CLI hit this exactly as predicted. The
CLI now does what the window does - `setBreakpoints` after every load (batch
mode, the REPL's initial load and its `load` command) - which wipes the
planted breakpoint. The core is unchanged: `LoadProgram` still plants it, and
any other caller of `run()` after `loadProgram` must still clear it.

---

## 87. FIXED: `kites-cli` segmentation-faults on startup: a QCoreApplication cannot hold a QGraphicsScene

`cli/main.cpp` constructs a **`QCoreApplication`**
(`cli/main.cpp:51`, included at `:14`), not a `QGuiApplication`. `ProcessorManager`'s
constructor builds a processor (`processor_manager.cpp:40`), every
processor's constructor builds its circuit scene
(`rvss_processor.cpp:34` and the four rv5s equivalents), and
`CircuitScene` derives from `QGraphicsScene`
(`src/ui/processor_tab/circuit_scene.h:15`), which requires a
`QGuiApplication`.

Measured, under `run_hermetic.sh`, piping `load examples/ex_mem_fwd.s
--vm rvss` / `run` / `exit` into it: exit status **139** (SIGSEGV) with
no output at all, i.e. before a single command is read. The backtrace:

```
#0  QtPrivate::QPodArrayOps<QGraphicsScene*>::emplace<...>   libQt6Widgets
#1  QGraphicsScenePrivate::init()                            libQt6Widgets
#2  Kites::CircuitScene::CircuitScene(QObject*)
#3  Kites::RVSSCircuitScene::RVSSCircuitScene(QObject*)
#5  Kites::RVSSProcessor::RVSSProcessor()
#7  Kites::ProcessorFactory::RegisterVM<Kites::RVSSProcessor>(...)::{lambda()#1}
```

This is the same root cause that `AGENTS.md` records for the test
harness - "constructing any RVSS/RV5S processor builds a QGraphicsScene,
which crashed with SIGSEGV when uninitialized in headless environments" -
fixed there by giving `test/test_main.cpp` an offscreen `QApplication`
(`test_main.cpp:75-76, 104`), and never fixed in `cli/main.cpp`.

`kites_cli` is built with `-DDISABLE_GUI` (`CMakeLists.txt:140`), but
`DISABLE_GUI` does not guard the circuit scene: `processor_base.h:199`
holds a `std::unique_ptr<CircuitScene>` unconditionally.

**Pre-existing**, not introduced by any recent branch: the same input
gives exit 139 on `experiments/post-ribbon` as well. Not fixed here -
the cheap fix is an offscreen `QApplication` in `cli/main.cpp`, the
honest fix is to stop making the simulator own a widget.

**Fixed (final/tidy), the cheap way.** `cli/main.cpp` sets
`QT_QPA_PLATFORM=offscreen` when it is unset and makes a `QApplication`.
With that, entry 86 became reachable from the CLI and was hit at once (every
rv5s batch run hung), so the CLI now also pushes an empty breakpoint list
after each load, as the window does - see 86. The simulator still owns a
widget. `test/cli_smoke_test.cpp` runs the built `atlas-cli` on
`examples/scheduler/load_use_original.s`: 11 cycles on rv5-h-f, 14 on
rv5-h-nf, and a REPL load/run.

---

## 88. Every theme fills a Disabled palette group that the stylesheet makes unreachable

`ThemeManager` builds a `QPalette` for each theme and fills the
`QPalette::Disabled` group deliberately:

```cpp
p.setColor(QPalette::Disabled, QPalette::WindowText, mutedForeground);  // theme_manager.cpp:338
p.setColor(QPalette::Disabled, QPalette::Text,       mutedForeground);  // :340
p.setColor(QPalette::Disabled, QPalette::ButtonText, mutedForeground);  // :342
```

and then the theme stylesheet opens with

```qss
QWidget {
    background-color: {{background}};
    color: {{foreground}};        /* template.qss:11-17 */
    ...
}
```

A Qt stylesheet `color` applies to the widget in **every** state. Once
`QWidget { color: … }` is set, the Disabled palette entry above is never
consulted for any widget that does not have an explicit `:disabled` rule
of its own. The buttons do have one (`template.qss:112`, `:143`, `:362`,
`:454`, `:525`, numbered after the rule added below), which is why a
disabled ribbon command visibly recedes.
Nothing else does.

**Measured.** Offscreen grabs of the processor chooser with the two
option check boxes disabled and then enabled, cropped to the same
rectangle around the two rows, mean luminance:

| theme | before: disabled / enabled | after: disabled / enabled |
|---|---|---|
| kites-dark | 45.2 / 45.2 (delta **0.0**) | 38.9 / 44.1 (delta -5.1) |
| kites-light | 231.1 / 225.5 (delta +5.6) | 235.4 / 226.9 (delta +8.5) |

A dimmer disabled row means a lower number on the dark background and a
higher one on the light. Before the fix the dark theme rendered the two
states **identically**; the light theme's small residual difference is
the indicator alone, which Fusion draws from the palette rather than
from the stylesheet. The label - the part a reader actually sees - did
not change in either.

Partly addressed: `QCheckBox:disabled { color: {{mutedForeground}}; }`
was added at `template.qss:31` for this stage, because the processor
chooser greys two check boxes and that has to be visible. The
**indicator** is still drawn at full contrast - adding a
`QCheckBox::indicator` rule would replace Fusion's drawing of the box
and the tick entirely, which is a theme job and not this one's.

Still unreachable for `QRadioButton`, `QLabel`, `QLineEdit`,
`QComboBox`, `QTableView` and every other class without a `:disabled`
rule. The general fix is one block listing the classes, or dropping
`color` from the blanket `QWidget` rule and letting the palette do its
job - the second is correct and the larger change.

---

## 89. FIXED: both data panels put their controls below the data they described

The Memory tab's `QGridLayout` had `memoryTableView` at `row 0, colspan 5`
and every control on `row 2` - the `Display Type:` label and its combo,
the `Search Memory` label, the search box and the Search button
(`memory_tab.ui:22-69` before this stage). The register panel had
`sectionsContainer` at `row 0` and `Display Type` at `row 1`
(`register_container.ui:16-46`). Both therefore read bottom-up: the
control that says how a column is formatted sat as far from that
column's header as the panel allowed.

Measured offscreen at 1200x800, in panel coordinates, before and after:

| | before | after |
|---|---|---|
| memory table | y=9..577 | y=49..617 |
| Display Type combo | y=585..615 | y=11..41 |
| Byte order combo | (did not exist) | y=11..41 |
| search box | y=586..613 | y=12..39 |
| Search button | y=583..617 | y=9..43 |
| register sections | y=9..581 | y=45..617 |
| register Display Type | y=587..617 | y=9..39 |

**Fixed**, in the `.ui` files only. The memory controls moved into a
nested `QHBoxLayout` on `row 0` with the table beneath, a nested box
rather than renumbered grid columns because the row gained two widgets
and the search box should take the slack; the register combo moved to
`row 0` with the sections beneath. Neither `.cpp` needed a line changed:
both address their widgets through `ui->`, never by position.

Object names are unchanged, which matters more than it looks. Each of
these controls has a ribbon twin, and the five tests that pin that sync
in both directions - `RibbonStage3.MemoryDisplayBaseReachesTheComboAndTheModel`
(`ribbon_navigation_test.cpp:951`), `.MemoryDisplayBaseMirrorsBackFromTheCombo`
(`:1001`), `.MemorySearchPressesTheTabsOwnButton` (`:1025`),
`.RegisterDisplayBaseReachesTheComboAndTheModel` (`:1126`) and
`.RegisterDisplayBaseMirrorsBackFromTheCombo` (`:1165`) - all reach their
widgets by objectName, so they went on passing unchanged and were the
regression net for the move.

`test/memory_layout_test.cpp` asserts the geometry rather than `.ui` row
numbers, because a row index is not what a reader sees: a widget can be
on row 0 and still be drawn last inside a nested layout. It also ties
the sync to the geometry - the widget the ribbon drives is asserted to be
the one now at the top - so the two cannot drift apart.

---

## 90. FIXED: the Double Word column had one byte order, no way to change it, and no label saying which

`MemoryModel::data` read the Double Word cell with
`MemoryController::readDoubleWord_d`, which reaches
`MainMemory::readGeneric` and assembles the eight bytes
little-endian (`main_memory.cpp:79`), and showed the result unchanged.
The header said `"Double Word"` and nothing else, so the eight bytes
`01 02 .. 08` read back as `0x807060504030201` with no indication that
that was a choice at all.

**Fixed as a display setting and nothing more.** `ByteOrder` lives in
`src/ui/common/display_base_types.h` beside `Base`, because it is the
same kind of thing - how a number is written, not what the number is -
and it reaches exactly one place, the Double Word arm of
`MemoryModel::data`. When Big is selected the already-read value is
passed through `qbswap` **before** formatting, so the reversal holds in
hex, decimal and binary alike. The header names the order in both states,
`"Double Word (LE)"` / `"Double Word (BE)"`, rather than marking only the
unusual one.

What deliberately did **not** change, and is asserted in
`test/memory_endian_test.cpp`: the bytes in memory, the Byte 0-7 columns
(still in address order), the high-address-at-top row order
(`memory_model.cpp:189`), and `MainMemory`/`Cache` byte assembly, which
stay little-endian and must not become parameterised by this. Nothing
under `src/processor` knows the enum exists, and the A/B engine
transcript was byte-identical across the change.

The cache counters cannot move either, and for a reason worth recording:
the model reads through the `_d` family (`memory_model.cpp:237, 254`),
which bypasses L1 and L2 entirely (`memory_controller.cpp:69-87`), so
**displaying memory has never touched a cache statistic**. The test pins
that rather than assuming it.

One thing this stage broke and fixed inside itself: with ten columns
under `QHeaderView::Stretch`, `"Double Word (LE)"` did not fit and
rendered as `"...Word (LE)"` - the suffix added to remove an ambiguity
produced one. Caught by the after-screenshot, not by a test. Column 1 is
now sized to its contents, the same per-section override the register
tables already use (`register_container.cpp:114-116`), and
`MemoryPanelLayout.TheDoubleWordHeaderIsWideEnoughToReadInBothOrders`
asserts the section is at least as wide as the text it has to draw.

Cells are not editable, and nothing in the application is: no model in
`src/ui` implements `flags()` or `setData()`. If editing is ever added,
the rule the big-endian view needs is that an edit must be un-swapped
before it reaches `writeDoubleWord`, or that the Double Word cell is
read-only while the view is big-endian and edits go through the
unambiguous Byte 0-7 columns.

---

## 91. A `MemoryTab` that is never shown has exactly one row, and a test can mistake that for centring

`MemoryTab`'s constructor calls `m_memoryModel->setRowsVisible(1)`
(`memory_tab.cpp:72`) and the real count only ever arrives from
`MemoryTableView::resizeEvent` → `MemoryTab`'s `resized` handler
(`memory_table_view.cpp:21-25`, `memory_tab.cpp:85-94`), which needs the
widget to be shown and laid out.

So a `MainWindow` constructed in a test but never `show()`n leaves the
memory model one row tall. `MemoryModel::data` computes its row offset as
`((((m_rowsVisible * 8) / 2) / 8) * 8) - row * 8` (`memory_model.cpp:189`),
which is 0 for a single row - so row 0 *is* the central address, and
`setCentralAddress(0x100)` appears to put `0x100` on row 0.

It does not. `setCentralAddress` centres (`memory_model.cpp:118-124`), and
in a shown window the same search puts `0x100` in the middle with row 0
showing **`0x160`** - measured while writing
`MemoryPanelLayout.TheRibbonStillDrivesTheWidgetsThatMovedToTheTop`,
which first carried the row-0 assertion copied from
`ribbon_navigation_test.cpp:1057` and failed on it.

That existing assertion is not wrong today, because that test never shows
its window. It is **fragile**: adding a `show()` to
`RibbonStage3.MemorySearchPressesTheTabsOwnButton` would break an
assertion about search, for a reason that has nothing to do with search.

Not changed here - it is someone else's test and it passes. The fix, when
that file is next touched, is to assert that the searched address is
somewhere in view and that the view moved, which is what the new test
does.

---

## 92. A rewritten `.ui` can be skipped by the next incremental build, and the binary keeps the old layout

Measured, while running this stage's negative control (c), which moves
the Memory tab's controls row back below the table:

1. the `.ui` was rewritten and `ninja -C build-tests -j4` run once;
2. ninja reported work and linked `kites_test`;
3. `ctest` passed **15 of 15** - including the three geometry tests that
   exist precisely to catch that move;
4. running ninja a second time, by hand, rebuilt the autogen step, and
   the same `ctest` invocation then failed the expected three:
   `MemoryPanelLayout.EveryControlIsAboveTheTable`,
   `.TheByteOrderControlIsInTheTopRowBesideDisplayType` and
   `.TheRibbonStillDrivesTheWidgetsThatMovedToTheTop`.

So the first build linked a binary built from the **old**
`ui_memory_tab.h`. Pushing the `.ui`'s mtime forward before building
(`touch -d '+1 minute'`) makes one pass enough, every time, which points
at CMake's AUTOUIC deciding by timestamp whether to re-run `uic`: a
`.ui` rewritten within the same second as the previous autogen run can
compare as not-newer. The exact rule inside AUTOUIC was **not** read -
what is measured is the behaviour above and that a timestamp bump fixes
it.

Why it matters beyond the control: edit a `.ui`, rebuild, run the app,
and the window can come up with the previous layout. The build reports
success, nothing warns, and the natural conclusion is that the edit was
wrong. It also means a `.ui`-only change can pass CI on a warm build
directory and behave differently on a cold one.

Not fixed here. The reliable workaround is a second `ninja` pass, or
removing `<build>/kites_core_autogen` before building, after any `.ui`
edit. A real fix belongs in the build files and wants someone to read
what AUTOUIC actually compares.

---

## 93. FIXED: nothing checked that a wire name a processor lights is a wire that exists

The circuit view highlights by **name**. Each processor appends strings
to `active_wires_` and `CircuitScene::updateCircuitState`
(`circuit_scene.cpp:156-184`) turns on every `WireItem` whose
`getName()` is in that list:

```cpp
if (wireList.contains(wire->getName()))
    wire->setActive(true);
```

A name no wire carries lights nothing and says nothing - no warning, no
log line, no crash. It is indistinguishable from "that signal was not
active this cycle", which is the one thing a teaching diagram must never
be ambiguous about.

Measured across the five models, by extracting every
`active_wires_.append("…")` from each `.cpp` and comparing with its
scene JSON:

| model | distinct names | JSON wires (named / unnamed) | appended with no wire | drawn, never lit |
|---|---|---|---|---|
| rvss | 21 | 22 (22 / 0) | **3** | 4 |
| nh-nf | 44 | 44 (44 / 0) | 0 | 0 |
| h-nf | 36 | 46 (19 / **27**) | **24** | 7 |
| nh-f | 43 | 53 (52 / 1) | 0 | 9 |
| h-f | 45 | 57 (57 / 0) | 0 | 12 |

**The three rvss names are fixed.** `RF_to_ALUMUX` was a case typo of the
drawing's `RF_to_ALUMux` - the neighbouring `Imm_to_ALUMUX` really is
spelled with the capitals, which is presumably how it happened - so the
register file's output into the ALU mux had never lit at all.
`IM_to_PC_pc` and `PC_to_IM_instruction` are deleted: all 22 wires in
that drawing are named, so neither could have referred to an unnamed
one, and the two wires they plausibly meant are already on the same
always-active list - `IM_to_RF_rs1_whole` and `PC_to_InstrMem`. Across
all eight scene files the closest names are `PC_to_IM` and `IM_to_P1`,
which are the **pipelined** drawings' names for those two wires.

**The gate is `test/wire_name_gate_test.cpp`.** It is a lint written as a
test, because that is where this project's gates live. It reads the
`.cpp` and the JSON from disk - no hand-copied name list - and checks its
own extraction: the number of `active_wires_.append(` occurrences must
equal the number of string-literal arguments it matched, so a name built
at run time would fail the gate rather than be quietly missed. It reads
the source rather than a running processor for two reasons: no single
program reaches every branch of `SetActiveWireNames`, so a run-time
union would under-report; and `kites_test` does not link the compiled
`.qrc`, so a resource path does not resolve there.

The drawn-but-never-lit set is asserted per model as an exact baseline
too. Those are not defects on their own - a drawing may carry wires the
highlighting does not model - but a wire that silently stops being lit,
or a new one nobody wired up, is now noticed.

h-nf's 24 unmatched names are recorded as a KNOWN set instead of being
fixed: see 94. No JSON was edited in this stage.

---

## 94. `H_NF_Processor.json` leaves 27 of its 46 wires unnamed, so two thirds of what h-nf computes lights nothing

`RV5StageProcessorHNF::SetActiveWireNames` appends 36 distinct names.
`H_NF_Processor.json` holds 46 wires of which **27 have an empty
`name`**, leaving 19 named. Twenty-four of the 36 names match nothing,
including backbone wires the model considers always active:
`PCMux_to_PC`, `P1_to_Control_RF_andall`, `RF_to_P2_UP`, `Imm_to_P2`,
`ALU_to_P3`, `HDU_to_P1` and eighteen more. The full list is in
`test/wire_name_gate_test.cpp`'s `kKnownUnmatchedHNf`.

The other four drawings are in much better shape: nh-nf and h-f name
every wire, nh-f leaves one unnamed.

So on the hazard-detection-without-forwarding model - the one a student
picks to watch interlocks - most of the diagram cannot light. The
processor is computing the right answer and sending it to a drawing that
has nowhere to put it.

**This is data work on the drawing, not a code fix**, which is why this
stage asserts the current set exactly rather than changing it: naming 27
wires means deciding which drawn line is which, and the only honest way
to do that is with the drawing in front of you. The gate's exact-set
assertion means progress on it is noticed - the test fails if the list
shrinks as well as if it grows.

There is no editor for these files in the tree, and the directory also
holds `H_NF_Processor copy.json`, `NH_NF_Processor - Copy.json` and an
unused `SSE.json`, so whoever picks this up should start by working out
which file is authoritative.

(final/tidy: the two copies were in no `.qrc`, no source and no test, and
were deleted. `SSE.json` is still listed in `circuit_designs.qrc` and was
left alone. The authoritative files are the ones the `.qrc` lists.)

---

## 95. FIXED: the MEM/WB forwarding wires light one instruction too late - and so did most of the diagram

Separate from 81, and found by the test written for it.

`SetActiveWireNames` runs **after** the whole `Step()`
(`rv5s_processor_base.cpp:68-69`). By then `pipeline_decode` has already
reloaded `id_ex_reg_` with the instruction that will execute **next**
cycle, while the MEM/WB guard still reads `mem_wb_reg_.prev_*`
(`rv5s_processor_h_f.cpp:153`, `rv5s_processor_nh_f.cpp:147`). Those
`prev_` fields are a snapshot taken in `pipeline_memory`
(`rv5s_processor_base.cpp:440-445`) so that **execute** can see the
value that was written back in the same cycle - they are correct during
EX and one stage stale where this function actually runs.

Measured on h-f, union of `active_wires_` over every cycle, producer and
consumer separated by 0 to 3 `nop`s:

| nops between | does the machine forward? | `FDU_to_FMUX1_cntrl` | `FDU_to_fMUX2` | `FDU_to_FMUX3` |
|---|---|---|---|---|
| 0 | yes, EX/MEM | 1 | 1 | 1 |
| 1 | **yes, MEM/WB** | **0** | **0** | **0** |
| 2 | no, already written back | **1** | 0 | **1** |
| 3 | no | 0 | 0 | 0 |

So the MEM/WB half of the forwarding diagram is dark exactly when that
path is in use, and lit one instruction later when the value is already
architectural and nothing forwards. The `fMUX2` column is 0 at two nops
because that arm's rs1 branch appends only `P4EB_to_FWD_unit` and
`FDU_to_FMUX1_cntrl` (`rv5s_processor_h_f.cpp:155-159`).

Pinned, not fixed:
`ForwardingWires.TheMemWbGuardFiresOneInstructionTooLate` asserts the
current behaviour in both directions, so correcting it fails the test and
whoever does it finds this entry. The fix is presumably to read
`mem_wb_reg_` rather than `mem_wb_reg_.prev_*` in this function only,
leaving the datapath's use of `prev_*` alone - but that is a change to
what the diagram draws and wants its own evidence, which this stage did
not gather.

### The fix (`83aef6c`)

**The semantic, decided for this stage.** After each Step,
`active_wires_` describes exactly one cycle: the one whose instructions
the editor labels IF, ID, EX, MEM, WB. Those labels come from
`setProcessorState` (`rv5s_processor_base.cpp:158-165` as of this fix), so ID =
`if_id_reg_`, EX = `id_ex_reg_`, MEM = `ex_mem_reg_` and WB =
`mem_wb_reg_`. A conditional wire belonging to stage S is lit if and
only if the instruction labelled S uses it. The backbone is unchanged.

**The audit found far more than the MEM/WB arm.** `Step()` runs WB → MEM → EX → ID → IF.
- `pipeline_memory` copies `mem_wb` into `mem_wb.prev_*` before
  overwriting it (`base.cpp:517-527`).
- Each model's `pipeline_execute` does the same for `ex_mem.prev_*`
  (`h_f.cpp:418-437`, `h_nf.cpp:261-280`, `nh_f.cpp:360-379`,
  `nh_nf.cpp:254-273`).

So after the step:
- `ex_mem.prev_*` is the instruction labelled **WB**;
- `mem_wb.prev_*` is the one that has **already retired**.

Every condition that read a `prev_*` field was one generation stale:
- h_f's memory-read and writeback wires (`prev ‖ current`, so lit one
  cycle too long);
- nh_f's memory-read, writeback and branch wires (`prev` alone, so dark in
  the right cycle and lit in the next);
- all of nh_nf's MEM and WB wires;
- the MEM/WB forwarding arm on h_f and nh_f.

Three other groups were stale for the same underlying reason:
- `Imm_to_P2` and nh_f's `Control_to_P2_*` are **ID**-stage wires but read
  `id_ex_reg_`.
- The hazard-unit wires read `stall_fetch_and_decode_`, which says that
  the step **just run** stalled. They were therefore lit in the bubble's
  cycle, not in the cycle where the hazard is detected.
- nh_nf's branch wires read `ex_mem` and `mem_wb` (one stage late), and
  its `mem_wb` opcode test used an **8-bit** mask, `0b11111111`, which
  includes bit 7. A branch whose imm[11] is set never matched.

**What changed** (only `SetActiveWireNames`, plus const queries on `RV5StageVM_Base`):
- Every `prev_*` read now reads the current register. For the MEM/WB
  arm, `mem_wb_reg_`'s `instruction`, `reg_write` and `rd` are exactly
  what `pipeline_memory` copies into `prev_*` at the start of the next
  step, which is what EX then forwards from. The datapath's own use of
  `prev_*` is untouched.
- ID-stage wires decode `if_id_reg_` on a **fresh** `RV5SControlUnit`
  (`idStageControl()`). A NOP decodes to all false, as `pipeline_decode`
  treats it. `control_unit_` is never touched.
- The hazard-unit wires ask whether the **next** step stalls
  (`hazardUnitWillStall`). It is the same `check_data_hazard` call
  `Step()` makes, on the IF/ID, ID/EX and EX/MEM values those stages will
  have left by the time it runs. That covers a flush resetting IF/ID, and
  EX moving ID/EX into EX/MEM with the old fields as `prev_*`.
- `ALU_zerores_to_P3` is an EX wire, lit for a branch in EX whether or
  not it will be taken.
- The PC-mux wires follow what the mux selects:
  - the AND-gate path when a taken B-type is in MEM (the condition
    `pipeline_memory` redirects on);
  - PC+4 otherwise;
  - **neither** in a jump's EX cycle. A JAL/JALR redirects from EX, and no
    drawing has that path.

  On h_f, h_nf and nh_f, `ANDGate_lower_entry` stays grouped with the
  taken case, as the code had it. nh_nf keeps its own split (lower entry
  and target for any branch in MEM, the AND output for a taken one).

**Evidence:**
- `ForwardingWires.TheMemWbGuardFiresExactlyWhenTheMachineForwards`
  replaces the pinning test: the wires are lit at 0 and 1 nops, dark at 2
  and 3, on h_f and nh_f. The three tests that reached the MEM/WB arm at
  two nops now reach it at one.
- `test/wire_timing_test.cpp` has two tests:
  - **Trace:** add, lw, sw, a taken beq, a not-taken bne, jal and fadd.d,
    each alone in nops on h_f. Each cycle's conditional set is compared
    with a written per-stage rule table. It proves the wires follow this
    register-timing rule for those instructions on that model. It is the
    same code reading written down twice, so it cannot prove that the
    rule is the textbook's or that a name matches the line it is drawn
    as.
  - **Cross-checks:** on all four pipelined models and four programs, what
    the diagram shows after step k is compared with what the machine does
    in step k+1. The hazard-unit wires are lit ⇔ the PC holds. The AND
    output is lit ⇔ a misprediction is counted. `ALU1_to_PCMuxUp` is lit
    ⇔ no redirect. `mem_wb` after k equals `mem_wb.prev_*` after k+1.
- Mutation controls: restoring the old hazard-unit condition fails the
  cross-check, and restoring the old `ALU_zerores_to_P3` condition fails
  the trace.
- The processor is unchanged:
  - the action transcript md5 is identical
    (`a2c336b34fd64cf5b810af16a9603d66`);
  - livesweep (10,295 lines) and modelsweep (281,138 lines) are identical
    before and after;
  - the Undo-continue matrix is 0 differing over 6,550 cells (four
    programs × five models).

**What the code does that this stage recorded but did not change.** The
control unit sets `reg_write` for every OP-FP instruction, so h_f's
writeback wires light for `fadd.d`, an FP write. On h_nf most of this is
invisible anyway: 24 of its 36 names have no drawn wire (94).

---

## 96. FIXED: `RVSSProcessor::SetActiveWireNames` never truncates, so Undo and Redo leave stale wires lit

Every model is supposed to start each cycle from the constructor's
always-active backbone and add this cycle's wires to it. The four
pipelined models do - `rv5s_processor_h_f.cpp:87` resizes, and
`nh_nf.cpp:78`, `nh_f.cpp:74` and `h_nf.cpp:63` erase back to
`always_active_wires_count_`.

RVSS does not. Its clear is commented out:

```cpp
// first clear the current list
// TODO * we dont have to clear wire that will always be active
// active_wires_.clear();          // rvss_processor.cpp:69-72
```

Of its four callers only one compensates. `StepAndNotify` erases
**after** emitting (`rvss_processor.cpp:1215-1216`), which is why an
ordinary Run - whose loop is `StepAndNotify` - behaves. `DebugRun`
(`:1133`), `Undo` (`:1283`) and `Redo` (`:1351`) call
`SetActiveWireNames` and emit without erasing before or after.

Measured: on a loaded, stepped RVSS, calling `SetActiveWireNames()`
twice grows `active_wires_` the second time, while all four pipelined
models return the same size.
`WireNameGate.OnlyTheSingleCycleModelFailsToTruncateItsWireList` pins
exactly that.

The consequence for Undo and Redo is **read, not run**: this stage did
not drive the toolbar. From the code, each press adds this state's wires
again without removing the previous ones, so on the single-cycle model a
wire that was active once stays lit, and the list grows with every
press. `CircuitScene::updateCircuitState` does a `QList::contains` per
wire per update (`circuit_scene.cpp:170`), so the cost grows with it.

Not fixed here. The fix is one line - the same `erase` the four
pipelined models already do - but it changes what the diagram draws on
every Undo, and the right stage for that is the one that looks at the
circuit view with a window open.

### The fix (`68aaa3e`)

`RVSSProcessor::SetActiveWireNames` now erases back to
`always_active_wires_count_` at the top, as the pipelined models do. The
erase after the emit in `StepAndNotify` is still there and is now
redundant.

`test/rvss_wire_list_test.cpp` has one test per emitting path:
- StepAndNotify after an Undo;
- DebugRun, which must not keep a load's `Control_to_MemRead` lit in the
  next instruction's cycle;
- Undo twice;
- Redo twice.

All four failed before the change.
`WireNameGate.OnlyTheSingleCycleModelFailsToTruncateItsWireList` became
`EveryModelTruncatesItsWireList`.

Driving it showed something the read-only entry above could not: see 97.

---

## 97. RVSS Undo and Redo do not restore the control unit, so the single-cycle wires describe the wrong instruction

`RVSSProcessor::Undo` and `Redo` rewind the registers, the PC and
memory, and then call `SetActiveWireNames`
(`rvss_processor.cpp:1283, :1351`). That function reads only
`control_unit_`'s getters (`:88-112`), which neither path restores. After
an Undo, the conditional wires therefore show the last instruction
**decoded**, not the state undone to.

Measured, with a throwaway test against `68aaa3e`:
- program: `lw t0, 0(x0)` then `addi t1, x0, 2`;
- `Control_to_MemRead` is lit after the `lw` step and dark after the
  `addi` step, as it should be;
- it is **still dark after Undo** back to the `lw` state (pc 4).

Not fixed here. The pipelined models do not have this problem: their
wires read the pipeline registers, which Undo restores, and those
registers carry the control bits. The single-cycle model keeps no
per-step copy of its control signals.
Re-decoding the instruction at `program_counter_ - 4` on Undo/Redo, or
adding the control bits to the step delta, are both possible. Either one
changes what Undo draws, which wants its own stage.

---

## 98. Several "conditional" wires are also in the backbone, so their conditions never show

Each model's constructor appends an always-on backbone, and
`SetActiveWireNames` appends conditional names on top. Some names are in
both lists, so the drawing shows them lit every cycle whatever the
condition says:
- h_f, 7 of its 26 distinct conditional names: `P2_to_P3_MEMControl`,
  `P2_to_P3_WBcontrol`, `P3ALUres_to_DMup`, `RdP4_to_FU`,
  `P4EB_to_FWD_unit`, `P2_to_FDU_rs1`, `P2_to_FDU_RS2`;
- h_nf, 3 of 21: `P2_to_P3_MEMControl`, `P2_to_P3_WBcontrol`,
  `P3ALUres_to_DMup`;
- nh_f, 5 of 22: `P3ALUres_to_DMup`, `RdP4_to_FU`, `P4EB_to_FWD_unit`,
  `P2_to_FDU_rs1`, `P2_to_FDU_RS2`;
- nh_nf, 0 of 22.

The counts come from the same extraction as `wire_name_gate_test.cpp`.

So on h_f the EX-stage control wires into EX/MEM, and the forwarding
unit's inputs, look permanently busy. The forwarding tests already rely
on this: they assert only on the three FDU outputs because the inputs
are backbone (`forwarding_wire_test.cpp`,
`TheBackboneWiresAreOnWhateverTheGuardDecides`).

Not changed. Removing a name from the backbone changes what every cycle
draws, and it is a question about the drawing: should an idle control
wire be dark? That belongs with the frame review, not with the timing
fix.

---

## 99. Stopping a paused run makes the old processor clock once more, and that clock arrives queued after a processor switch

When a Run or Debug Run is stopped, `RV5StageVM_Base::Run` emits
`processorClockedSignal` once more as it leaves its loop
(`rv5s_processor_base.cpp:51-56`, "to get rid of any highlights"). That
emit happens on the **worker** thread. `ProcessorManager` receives it by
DirectConnection (`processor_manager.cpp:74-75`), so its slot runs there
too, and anything the slot emits towards the UI is **queued**.

The sequence on the toolbar path is Stop, then choose a processor:
1. The worker runs that last clock.
2. `changeProcessor` replaces the processor, and with it the circuit
   scene.
3. Only then does the UI thread drain the queue, carrying the old
   processor's state.

**Measured for the stage selection, fixed there.** The first version of
U4b's `selectedStagesSignal` handler applied the value it carried. The
test `StageHighlight.AProcessorChangeCarriesTheSelectionIntoTheNewScene`
saw the new scene receive the old processor's EX selection (`4`) after
the switch, where `0` was right. The handler now asks the manager for
its current selection when the event is delivered
(`main_window.cpp:201`), so a late delivery applies the state as it is
now.

**Not checked for the editor's stage labels.** `updateEditorHighlightSignal`
takes the same route with the same PCs. Whether that leaves the old
labels drawn after a switch was not run. It depends on what
`processor_state_` holds at that final emit, which this stage did not
measure.

---

## 100. The single-cycle stage cell shows the wrong instruction after Undo

U4b fills the circuit view's one CI cell for RVSS from
`current_instruction_` at `last_executed_pc_`
(`rvss_processor.cpp:66-71`). That is the instruction the wires describe.
`current_instruction_` is set only by `Fetch` (`:183`). `Undo` and `Redo`
(`:1228`, `:1297`) rewind the PC and registers but not that field or the
control unit.

So after an Undo the CI cell, like the wires (97), shows the last
instruction **fetched**, not the one undone to. This is the same root
cause as 97, and it would be fixed the same way: carry the decoded
instruction in the step delta.

Read, not run. The single-cycle test steps forward only
(`StageTable.SingleCycleShowsOneCellWithTheInstructionJustExecuted`).

---

## 101. FIXED: rvss's exit service ended the whole process

`RVSSProcessor::HandleSyscall`'s `SYSCALL_EXIT` case called `exit(0)`
(`rvss_processor.cpp:516` at base `19cf41f`). A program ending with
`li a7,10; ecall` on rvss therefore killed:
- the GUI;
- `kites-cli`, before it dumped its registers;
- the test binary. ctest then reported the test as **passed**: status 0,
  and no "FAILED" in the output.

Found while answering 66, because the plan was to make the pipelines
"behave like rvss", and that part of rvss could not be copied.

Fixed in `e2eeacf`. The service (now `ProcessorBase::ServeSyscall`)
prints the same two lines and sets the same `output_status_`, then calls
`StopForProgramExit()`. The program stops with its state intact, as 67
settled for nh-nf.

The ecall tests carry an `atexit` guard that turns a future `exit()`
during a run into status 1. The control that puts `exit(0)` back fails
35 of the 40 ecall rows.

---

## 102. FIXED: stepping onto an exit `ecall` deadlocked the UI thread

`ProcessorManager::step()` calls `StepAndNotify()` on the UI thread, and
`StepAndNotify()` holds `step_mutex_`. On rv5-nh-nf an ecall reached that
way called `RequestStop()`. `StopFromRunLoop()` declined, because no
Run() loop owns the thread. `StopAndReset()` then took `step_mutex_`
again (`processor_base.cpp:156` at base). A `QMutex` is not recursive,
so the thread deadlocked.

Measured at base: `SteppingOntoAnExitEndsTheProgramWithoutHanging/rv5-nh-nf`
hit its 10 s watchdog.

Fixed in `e2eeacf`/`03e4c9d`. `StopForProgramExit()`
(`processor_base.cpp:749`) only records the exit when it is not on the
run thread. Both `StepAndNotify()`s then return false
(`rv5s_processor_base.cpp:82`, `rvss_processor.cpp:1014`), and
`ProcessorManager::step()` takes its existing end-of-program path (67).

Control, routing the exit back through `RequestStop()`: all five
stepping rows hang at the watchdog.

---

## 103. FIXED: rv5s computed `auipc` (and so `la`) without the PC

The rv5s control unit sets `reg_write` for AUIPC but neither `alu_src`
nor any PC input (`rv5s_control_unit.cpp:54-57`). The ALU adds
`reg1_data` and `reg2_data`, which are whatever the immediate's bits
decode to as rs1/rs2. It never computes `pc + (imm << 12)`.

Measured on all four rv5s variants with
`la x10, w; ld x5, 0(x10)` (`w` a `.dword` in `.data`): x5 =
`0x0005051310000517`. Those are the program's own first two instruction
words (`auipc x10, 0x10000`; `addi x10, x10, 0`), i.e. the load read
address 0. rvss loads `0x1122334455667788`.

No test used `la` on a pipeline. E1's tests loaded the data base with
`li` (a single `lui`) instead.

### Fixed in E2 (`5791228`; tests `c08b87d`)

**Root cause.** The rv5s control unit gives AUIPC `reg_write` and
`alu_op 0`, and no `alu_src` and no PC operand
(`rv5s_control_unit.cpp:54-57`). Every variant feeds the ALU
`reg1_data` plus `reg2_data` (`h_nf.cpp:225`, `h_f.cpp:317`,
`nh_f.cpp:251`, `nh_nf.cpp:223`). For auipc those "registers" are
immediate bits 19:15 and 24:20, so the result was reg[x] + reg[y], and
0 in practice. Each variant already overrode the ALU for **lui** after
the fact; none did for auipc. All four shared the bug.

**The fix.** One helper, `RV5StageVM_Base::auipc_result`
(`rv5s_processor_base.h:130`), returns `pc + sext32(imm << 12)`. Each
variant applies it right after its lui override (`h_f.cpp:389`,
`h_nf.cpp:249`, `nh_f.cpp:343`, `nh_nf.cpp:252`). The writeback switch
already wrote AUIPC.

**Measured** with the `lirepro` harness, all five models:

| program | rvss | rv5s before | rv5s after |
|---|---|---|---|
| `nop x3; auipc x5,0; auipc x6,1; auipc x7,0xfffff` | 0xc, 0x1010, 0xfffffffffffff014 | 0, 0, 0 | same as rvss |
| `beq x0,x0,L; …; L: auipc x5,0` | 0x10 | 0 | 0x10 |
| `la x5, v` (`.data` +8), then `ld` | 0x10000008, 7 | 0x8, 0x1300000013 | 0x10000008, 7 on nh-f/h-nf/h-f |

On nh-nf, `la` stays wrong after the fix, by design. It expands to
`auipc` + `addi` with no gap between them, a chain nh-nf cannot run
(the same as a multi-instruction `li`, 77).

**Tests.** `test/pc_relative_test.cpp`, 44 tests, one per owed (case,
model). The expectations come from `~/atlas-verify/pcrel/gen.py`, out of
tree: address = 4·index, data label = `0x10000000` + offset, branch
outcomes from Python's own comparisons. Every test also asserts
agreement with rvss. The cases:
- auipc at three PCs, including a negative upper immediate;
- `la` of two `.data` labels;
- jal, jalr, j, jr and ret links and targets;
- all six branches, taken and not taken, forward and backward;
- jalr after an ALU or a load producer at distance 0, 1 and 2.

**Red** (tests only, `c08b87d`): 11 of 44 fail. Those are
`AuipcAtSeveralPcs`, `LaOfADataLabel` and `JumpsLinkAndLand` (whose
jr/jalr targets come from auipc) on the four pipelines. Branches and
jalr at every distance already passed.

**Control** (the fix reverted alone, out of tree): the same 11 names fail.

---

## 104. FIXED: rv5-nh-nf drops a CSR instruction without latching EX/MEM (and the pipelines ignore CSR instructions)

`RV5StageProcessorNHNF::pipeline_execute` returns early for any SYSTEM
instruction other than ecall/ebreak (`rv5s_processor_nh_nf.cpp:216-220`)
and calls `execute_csr()`, which is empty on every rv5s variant
(`rv5s_processor_base.h:124`).

Because it returns before latching EX/MEM, the previous EX/MEM contents
go through MEM again. The CSR instruction itself never reaches writeback
or retires.

Before 66, ecall took the same early return. That path is gone (66).
The CSR one is left as found.

### Measured in E2 (no code changed)

**What assembles.**
- Only `fflags`, `frm` and `fcsr` are CSR names
  (`registers.cpp:133-137`).
- `cycle` and `instret`, a numeric address (`csrrw x5, 0x003, x6`), and
  the pseudo-instructions `csrr` and `csrw` all fail to parse.
- So cycle and instret could not be measured at all.

**What runs.** The six forms on the three CSRs, padded. Each cell is rd
(the old value) / the read-back with `csrrs x7, csr, x0` / the CSR's
final value. Each program first writes a starting value: 6 for
`csrrs`/`csrrsi`, 7 for `csrrc`/`csrrci`.

| form | rvss (fflags, frm, fcsr alike) | rv5-nh-nf, nh-f, h-nf, h-f |
|---|---|---|
| `csrrw x5, c, x6` (x6 = 5) | 0 / 5 / 5 | 0 / 0 / 0 |
| `csrrs x5, c, x6` (from 6, x6 = 1) | 6 / 7 / 7 | 0 / 0 / 0 |
| `csrrc x5, c, x6` (from 7, x6 = 2) | 7 / 5 / 5 | 0 / 0 / 0 |
| `csrrwi x5, c, 5` | 0 / 5 / 5 | 0 / 0 / 0 |
| `csrrsi x5, c, 1` (from 6) | 6 / 7 / 7 | 0 / 0 / 0 |
| `csrrci x5, c, 2` (from 7) | 7 / 5 / 5 | 0 / 0 / 0 |

- **rvss** implements all six read-modify-write forms correctly on its
  three CSRs. They are three separate slots (72, point 1).
- **The four pipelines** execute every CSR instruction as a no-op. The
  CSR is never written and rd is never written. `execute_csr()` is
  empty (`rv5s_processor_base.h:124`).

**nh-nf's early return, traced.** The program is `addi x5,x0,1;
csrrw x0,fcsr,x0` (`00100293`, `00301073`), using the `lirepro` trace
mode:
- The csrrw never reaches MEM or WB.
- The `addi` sits in EX/MEM for two cycles (3 and 4) and passes WB
  twice (cycles 4 and 5).
- h-nf passes the csrrw down the pipe as a no-op.

The retired count is the same on both, 11, because the duplicate
retires in the csrrw's place. Architectural state is unchanged by the
duplicate (an idempotent re-write one cycle later). The stage view and
the per-instruction retire attribution are wrong.

Fix nothing here (E2's instruction). Still open.


### Fixed in E4 (`2de270b`, pseudos `c6934ac`; tests `e2b2214`, `abfd621`, `ec0d1ad`, `728f68b`)

**Aliasing.** `fflags` = `fcsr[4:0]` and `frm` = `fcsr[7:5]`; `fcsr`
reads 8 bits (`registers.cpp:77`, `:94`). This holds on all five models.

**Served at writeback, serializing, like an ecall.**
`serve_csr_at_writeback` (`rv5s_processor_base.cpp:811`, called at
`:688`):
- everything older has retired, so rs1 comes from the register file;
- the CSR is read and written there, and rd gets the old value;
- the spec's rules apply: `csrrw(i)` with rd = x0 does not read, and
  `csrrs`/`csrrc(i)` with rs1 = x0 (uimm 0) do not write;
- the younger stages are flushed and refetched from pc + 4.

nh-nf's early return and the empty `execute_csr()` are gone
(`rv5s_processor_nh_nf.cpp:210`).

**FP flags are written at retirement.** An F/D op's status now travels in
EX/MEM and MEM/WB (`pipeline_registers.h:122`, `:192`;
`latch_fp_status`, `rv5s_processor_base.h:138`). It is written to
`fflags` at writeback with an Undo record (`rv5s_processor_base.cpp:699`).
Before, it was written in EX, so an op flushed behind a CSR read had
already raised its flags; the E1 ecall comment recorded the same leak.

**Pseudos.** `csrr`, `csrw`, `csrs`, `csrc`, `csrwi`, `csrsi` and `csrci`
are one arm (`pseudo_formats.cpp:973`). Each expands to a single CSR
instruction with rd or rs1 = x0. They are in the docs, and the docs
harness now reports a CSR unit's csr field (`instruction_docs_test.cpp:198`).

**Tests:**
- **`test/csr_test.cpp`** (`~/atlas-verify/e4/gen_csr.py`, a Python fcsr
  model). 8 programs with 313 stored results each, padded on all five
  models and unpadded on rvss/nh-f/h-nf/h-f:
  - all six forms on all three CSRs from 0x00 and 0xFF;
  - the x0 rules;
  - aliasing;
  - an FP op before and after a `frm` write (`.s` and `.d`);
  - an `fflags` read with an `fdiv` directly behind it.
- **`test/csr_pseudo_test.cpp`:** 21 encodings plus one execution program.
- **`test/csr_undo_test.cpp`:** two programs × 5 models. Step to the end
  then Undo to the start, and step k / undo j / step j against an
  uninterrupted run; the snapshot includes `fflags`/`frm`/`fcsr`.

**Red:**
- at `e2b2214`, 64 tests (re-counted at that commit):
  - 59 CSR-program failures: SixForms ×3, ZeroRegisterRules and Aliasing
    on every model, padded and unpadded (rvss included, since it had no
    aliasing); FrmOrdering s/d on the pipelines;
  - the 5 `CsrUndo …FpFlagsAndFrm` cases (115);
  - the leak case passed there, trivially;
- the pseudos: all 6.

**Controls:**
- the commit reverted (rvss's lines excluded, since 115/108 rewrote
  them): 69 fail. That is the same 59 CSR-program failures as at
  `e2b2214`, rvss's included (aliasing is reverted), plus
  `CsrUndo …FpFlagsAndFrm` on all five (the retirement record is
  reverted too), plus the pseudo program on 5;
- flags written in EX again, everything else kept: 7 fail.
  `YoungerFpOpDoesNotLeak_Unpadded` fails on nh-f/h-nf/h-f, and
  `CsrUndo …FpFlagsAndFrm` on the 4 pipelines;
- the pseudos reverted: 6 fail.

The leak case first had a store between the read and the `fdiv`, so the
`fdiv` was not yet in EX. That control passed it, which led to the
correction in `728f68b`.

**Gate rows.** modelsweep changed exactly 120 rows: the six CSR forms × 5
cases on each of the four pipelines. Every new value equals rvss's.

`cycle`/`instret` and numeric CSR addresses are recorded under 117, not
implemented.

---

## 105. FIXED: The hazard unit stalls lui, auipc and jal on their immediate bits

`check_data_hazard` reads bits 19:15 and 24:20 of every instruction as
rs1 and rs2 (`rv5s_hdu.cpp:39-40`). For lui and auipc those are bits of
the 20-bit immediate, and for jal of the jump offset; none of the three
reads a register. It is the GPR half of 78, which recorded the FPR half.
`readsIntegerSource` is right for these three (false;
`instructions.cpp:1169-1189`), but the HDU never asks it.

**Measured** (`lirepro`, debug run, cycles). `lui x6, 0x28` and
`auipc x6, 0x28` have 5 in bits 19:15; `jal x0, 8` has 8 in bits 24:20.
Each is placed right after a producer of that register number ("hit") or
of x7 ("miss"):

| | rv5-h-nf hit / miss | rv5-h-f hit / miss |
|---|---|---|
| ALU producer, then lui | 22 / 20 | 20 / 20 |
| ALU producer, then auipc | 22 / 20 | 20 / 20 |
| ALU producer, then jal | 24 / 22 | 22 / 22 |
| `ld` producer, then lui | 22 / 20 | **21** / 20 |
| `ld` producer, then auipc | 22 / 20 | **21** / 20 |
| `ld` producer, then jal | 24 / 22 | **23** / 22 |

That is two false stall cycles on h-nf and one on h-f after a load. The
values are identical hit and miss (x6 = `0x28000` on all five), so this
is timing only.

On the forwarding variants the forwarding units also match those bits
(`nh_f.cpp:270-300`). The forwarded operand is then discarded: lui and
auipc override the ALU result, and jal's link and target do not use it.
No value changes. Not fixed: E2 records it.


**Fixed in E5 (`06c9034`; test `3568935`), together with 105.** The hazard unit now asks:
- which of rs1, rs2 and rs3 the consumer really reads, and from which file: `instruction_set::sourceRegisters` (`instructions.cpp:1215`). lui, auipc, jal, fence, ecall and the `csr*i` forms read nothing;
- which file the producer in flight really writes: `producerWritesGpr` / `producerWritesFpr`, on the EX/MEM instruction, a new `EX_MEM::prev_instruction` (`pipeline_registers.h:99`), and the ID/EX instruction for load-use (`rv5s_hdu.cpp:43`, `:85`).

Cycles, measured at the red commit and after. The expected counts come from `~/atlas-verify/e5/gen_hdu.py`: pipeline rules applied to spec read/write sets, not from the code.

| case (`HduFalseStall`) | h_nf before → after | h_f before → after |
|---|---|---|
| `ld x5` → `addi x6, x5, 1` (real) | 25 → 25 | 22 → 22 |
| `fld f5` → `addi x6, x5, 1` | 25 → **23** | 22 → **21** |
| `ld x5` → `fadd.d f6, f5, f7` | 28 → **24** | 23 → **22** |
| `ld x5` → `lui x6, 0x28` | 25 → **23** | 22 → **21** |
| `ld x5` → `auipc x6, 0x28` | 25 → **23** | 22 → **21** |
| `ld x8` → `jal x0, 8` | 28 → **26** | 25 → **24** |
| `flw f5` → `fadd.s f6, f5, f1` (real) | 28 → **26** | 23 → 23 |
| `addi x5` → `lui x6, 0x28` | 25 → **23** | 21 → 21 |
| `fadd.d f5` → `addi x6, x5, 1` | 25 → **23** | 21 → 21 |

**Red** at `3568935`: **13** tests, every changed cell in the table above. The commit message says 14; that is a miscount, and 13 was re-counted by the control.

**Control** (the fix reverted alone, full suite): the same 13 —
- `HduFalseStall/{FldThenIntegerIndex, LdThenFpIndex, LdThenLui, LdThenAuipc, LdThenJal}/{rv5-h-nf, rv5-h-f}`;
- `HduFalseStall/{FlwThenFpUse, AluThenLui, FpAluThenIntegerIndex}/rv5-h-nf`.

The real dependencies still stall exactly as the rules say. The `flw` case's h_nf drop is a further false stall the test caught: the following `addi x6, x0, 6` has 6 in bits 24:20, which matched the fadd's f6.

Values are unchanged on rvss, h_nf and h_f in every case. Livesweep and modelsweep (unpadded hazard chains, all five models) keep their md5s.

The forwarding units still match the immediate bits of lui/auipc/jal and forward an operand that is then discarded (105). That does not change values or timing, and is left as it is.

---

## 106. FIXED: rv5s executed `srai` with a shift of 32 or more as `srli`

RV64 `srai` keeps shamt[5] in bit 25. The rv5s ALU control tests
`funct7 == 0b0100000` (`rv5s_control_unit.cpp:187`). With shamt >= 32,
funct7 is `0b0100001`, the test fails, and the instruction runs as SRLI.
rvss is right; the Python oracle agrees with rvss.

Smallest repro, padded:

```
addi x6, x0, -1
srai x5, x6, 32      # rvss 0xFFFFFFFFFFFFFFFF; all four rv5s 0x00000000FFFFFFFF
```

The ISA sweep found 6 such programs per pipeline: shamt 32 and 63 with
x6 = -1, INT64_MIN and INT32_MIN. `srli` and `slli` are unaffected. `sraiw`
could not be tested (109). Not fixed in E2.

**Fixed in E3 (`c53dc4d`; test `b0fbdb1`).** The check now reads funct6,
bits 31:26 (`rv5s_control_unit.cpp:191`), as rvss does. The W path
(`sraiw`) was already right: its shamt has five bits.

`test/shift_immediate_test.cpp` covers slli/srli/srai at every shamt
0..63 and slliw/srliw/sraiw at 0..31, with three inputs, on all five
models, against a Python oracle (`~/atlas-verify/e3/gen_shift.py`); 90
tests.
- **Red:** 8 tests, `sraiMsb1Lsb1` and `sraiAllOnes` on the four
  pipelines. That is 256 wrong results, exactly shamt 32..63 for each.
  The positive input cannot tell srai from srli.
- **Control** (the fix reverted alone): the same 8 names.
- **Sweep after E3:** 0 srai divergences.

---

## 107. FIXED: rvss rounded double-precision ops in whatever mode the last FP load left

Two defects compound:
1. **rvss never maps a dynamic rounding mode for doubles.**
   `RVSSProcessor::ExecuteDouble` passes the instruction's rm field
   through unchanged (`rvss_processor.cpp:378`). `ExecuteFloat` maps
   rm = 0b111 (DYN, the assembler's default) to `frm`, and so do all
   four pipelines for both widths.
2. **`Alu::dfpexecute` leaks the host rounding mode.** For an unknown rm
   (7 among them) it leaves the mode as it finds it (`alu.cpp:757-773`).
   Its `AluOp::ADD` case is the address add of `fld`/`fsd`, whose
   *funct3* (`0b011`) has just been applied as a rounding mode (RUP).
   That case returns before the mode is restored (`alu.cpp:780-787`),
   so the whole process stays in round-toward-+inf.

So on rvss, any double op with the default rm after an `fld` rounds up.
Measured, `fadd.d` of 1.0 and the smallest denormal:

| | rvss | rv5s (all four) | RNE (Python) |
|---|---|---|---|
| operands moved in with `fmv.d.x` | `0x3FF0000000000000` | same | `0x3FF0000000000000` |
| one `fld` executed first | **`0x3FF0000000000001`** | `0x3FF0000000000000` | `0x3FF0000000000000` |

The ISA sweep found this in 27 programs per pipeline across fadd.d,
fsub.d, fmul.d, fdiv.d, fsqrt.d and the D conversions. For example,
`fcvt.l.d` of -1.5 gives -1 on rvss and -2 on the pipelines; -2 is
correct for RNE.

~~The leak is process-wide~~ **Corrected in E3:** the leak is per
thread, not process-wide. C11 gives the floating-point environment
thread storage duration. It lands on whichever thread executes the
instruction: the Run worker, or the GUI thread itself when the user
steps (`ProcessorManager::step()` runs `StepAndNotify()` on the UI
thread). Not fixed in E2.

### Fixed in E3 (`224cccb`; test `9592fb0`)

1. `RVSSProcessor::ExecuteDouble` maps rm = 0b111 to `frm`
   (`rvss_processor.cpp:390`), as `ExecuteFloat` does (`:348`).
2. A `RoundingModeGuard` (`alu.cpp:365`) restores the calling thread's
   mode on every return path of `fpexecute` and `dfpexecute`
   (`alu.cpp:393`, `:776`). The hand-written restores are now
   redundant and were left in place.

108 (fcsr after D ops) is untouched.

`test/double_rounding_test.cpp` has 771 tests, from
`~/atlas-verify/e3/gen_dround.py`:
- 59 DYN cases after an `fld`, against Python's IEEE doubles (RNE);
- 94 explicit rtz/rdn/rup/rmm cases on fadd.d/fmul.d/fcvt.l.d, against
  an exact `Fraction` rounding. RMM ties are left out (113);
- the 32 explicit-rm conversion encodings (114);
- a check per model that the host thread's rounding mode is unchanged
  after a run, starting from each of the four modes.

**Red** (`9592fb0`), 191 tests:
- 107: 20 DYN cases on rvss, 25 non-tie RMM cases on all five models
  (inheriting the leaked round-up), and the 5 host-mode tests;
- 114: 141 tests (below).

**Control** (107's fix reverted alone): 65 tests. That is the 20 DYN
cases on rvss, 40 non-tie RMM cases (fadd 15, fcvt.l.d 15, fmul 10) and
the 5 host-mode tests. The explicit fcvt.l.d RMM cases now count here,
because 114 is fixed.

**Sweep after E3:** 0 non-fcsr divergences. The 27 programs of E2's
107 class agree.

**Gates:** livesweep and modelsweep each changed exactly 14 rvss rows:
`fcvt.{l,lu,w,wu}.d` of 2.5 and 7.25, and `fdiv.d B` / `fsqrt.d B`.
Every new value equals Python's RNE result (2.5 → 2, 7.25 → 7,
7.25/2.5 = `0x4007333333333333`, √7.25 = `0x40058A68A4A8D9F3`).

---

## 108. FIXED: rvss does not write `fcsr` after a double-precision op; the pipelines do

`RVSSProcessor::ExecuteDouble` computes `fcsr_status` but never stores
it. Only `ExecuteFloat` calls `WriteCsr(0x003, …)`
(`rvss_processor.cpp:372`). The four pipelines write the status after D
ops as well.

So after any double-precision op that raises a flag, fcsr reads 0 on
rvss and 1 on the pipelines. The ISA sweep found 232 programs per
pipeline where fcsr differs; every one is a D op. It is the plumbing
that 72 describes, but 72 does not record that the models *disagree*. A
fix for 72 has to cover rvss's double path too. Not fixed in E2.

**E3 re-run** (6393 programs, now including explicit-rm D programs): 487
programs per pipeline differ from rvss, and every differing field is
fcsr. This is now the only kind of rvss-vs-pipeline divergence in the
sweep. Still open, tied to 72.


### Fixed in E4 (`3fe85ea`; test `d54808e`)

`ExecuteDouble` writes its status through `WriteFpStatus`, as
`ExecuteFloat` does (`rvss_processor.cpp:419`). That is still 72's bool,
replacing.

`test/double_flags_test.cpp` (`~/atlas-verify/e4/gen_dflags.py`) runs 11
D ops, with `fflags` set to 31 before each. The expected 1/0 comes from
exact Fraction arithmetic and the IEEE special cases.
- **Red:** the rvss case only (it read 31 after every op).
- **Control** (reverted): the same 1.

**Sweep:** rvss vs pipelines differed in `fcsr` on 487 programs per
pipeline after E3, and on 0 now, in any field, over 12448 programs.

---

## 109. FIXED: the base RV64 W instructions did not assemble (and their immediates read as 0)

`addw subw sllw srlw sraw addiw slliw srliw sraiw` are in the
encoder's table (`instruction_string_map`, e.g. `instructions.cpp:203`
and `:238`) but not in `instruction_syntax_map` (`instructions.cpp:763`).
The parser looks the mnemonic up there with `operator[]`
(`parser.cpp:420-421`), gets an empty syntax list, and rejects every
operand form. `addw x5, x6, x7` fails to parse on every model. So do
the old names `fmv.s.x` and `fmv.x.s`.

The M-extension W forms (`mulw divw divuw remw remuw`) are in the syntax
map and work. `negw` and `sext.w` still work, because the pseudo path
emits `subw`/`addiw` without the parser (`pseudo_formats.cpp:415`).

Found by the ISA sweep: 433 of its 4935 programs could not be assembled.
Those are the 11 mnemonics above, plus `fclass.s`/`fclass.d`, which are
known (52). Not fixed in E2.

### Fixed in E3 (`f43ed4f`; test `63ebb5b`)

Fixing the table exposed a **second defect**: `ImmGenerator` had no
case for OP-IMM-32 (`0b0011011`). So every addiw/slliw/srliw/sraiw
immediate read as **0** on all five models. `sext.w` (immediate 0)
hid it.

The fixes:
- the nine syntax rows (`instructions.cpp:778`);
- OP-IMM-32 in `ImmGenerator`'s I-type group (`processor_base.cpp:365`);
- the W shift-immediates limited to 0..31 (RV64 reserves shamt[5];
  `i_m_formats.cpp:106`);
- the instruction docs and the editor's instruction list now offer the
  nine, as `InstructionDocs`' two pinning tests require.

The old names `fmv.s.x`/`fmv.x.s` still do not assemble; they were left
alone.

`test/w_forms_test.cpp` has 202 tests, from `~/atlas-verify/e3/gen_w.py`:
- 29 encodings against a spec-layout encoder;
- 40 programs on all five models against a Python RV64IM oracle:
  32-bit wrap, sign extension, register shift counts 0/31/32/63, shamt
  0/31, rd = x0, rs1 = rd, and the M-extension W forms and negw/sext.w
  as regression cases;
- shamt 32 rejected.

**Red:** 142 of 202. That is every case using the nine, plus the
encoding and range tests. The 60 regression tests passed.

**Control** (the fix reverted alone): 147 failing. These are the same
cases, plus the 5 `LiExpansion` tests, because the 110 fix's `addiw`
needs the immediate.

**Sweep after E3:** the W forms run in 2498 oracle programs (63
mnemonics) with 0 mismatches. The only W errors left are the
deliberately rejected shamt 32/63.

---

## 110. FIXED: `li` of 0x7FFFF800..0x7FFFFFFF loaded 0xFFFFFFFF7FFFFxxx

`emitLi32` splits a 32-bit value as
`upper = (v + 2048) >> 12; lower = v - (upper << 12)`
(`pseudo_formats.cpp:182`). For `0x7FFFFFFF`, `upper` is `0x80000`.
`lui` sign-extends that to `0xFFFFFFFF80000000`, and `addi -1` leaves
`0xFFFFFFFF7FFFFFFF`. RV64 needs `addiw` here (or another split) for a
value whose rounding carries into bit 31.

Found by the oracle: the only oracle mismatch in 2144 programs that ran.
It is identical on rvss, nh-f, h-nf and h-f; nh-nf cannot run `li`'s chain
at all (77). Smallest repro: `li x5, 0x7fffffff`.

Not fixed in E2. Every value in [0x7FFFF800, 0x7FFFFFFF] is presumably
affected the same way; only 0x7FFFFFFF was run.

### Fixed in E3 (`fb99a32`; test `f6a216f`)

After a `lui`, the 32-bit step emits **`addiw`** instead of `addi`
(`pseudo_formats.cpp:212`), the standard RV64 sequence. A lone 12-bit
value keeps `addi rd, x0, imm`.

**Audit** (`~/atlas-verify/e3/li_audit.py`, out of tree), over 6161
values: the boundaries ±2^11, ±2^31, ±2^32 and ±2^63 (±3), the whole of
0x7FFFF800..0x7FFFFFFF and its negatives, and 2000 seeded random 64-bit
values. Each expansion's words are decoded and emulated in Python; that
emulation is nh-nf's check. Each value also runs on rvss, h-f, h-nf and
nh-f.

| | wrong (emulation) | wrong on each of rvss/h-f/h-nf/nh-f |
|---|---|---|
| before | **2048**: exactly 0x7FFFF800..0x7FFFFFFF | 2048 |
| after | 0 | 0 |

The expansion-length histogram is identical before and after
({1: 17, 2: 4119, 3: 15, 4: 1, 5: 9, 6: 55, 7: 3, 8: 1942}). **0 values
changed instruction count.**

`test/li_expansion_test.cpp`: 86 values on rvss, h-f, h-nf and nh-f,
plus a count check against the pre-fix counts.
- **Red:** 18 of 86 values on all four models; the count test passed.
- **Control** (the fix reverted alone): the 4
  `ValueReachesTheRegister` tests.

---

## 111. FIXED (call, tail): `call` and `tail` did not assemble; `la` takes only `.data` labels

- **`call` and `tail`.** Both are listed as valid
  (`instructions.cpp:368-369`) and in `instruction_syntax_map`, but
  `pseudo_formats.cpp` has no arm for either. `call f` fails to parse on
  every model.
- **`la` of a `.text` label.** The parser rejects it with "Expected:
  Label defined in .data section" (`pseudo_formats.cpp:72-76`). That is
  deliberate in the code; RISC-V's `la` takes any symbol.

E2's control-flow tests use `jal ra, f` / `ret` in place of `call`, and
data labels for `la`. Not fixed in E2.

### Fixed in E3 (`50a3ec4`; test `203029b`)

- **call and tail.** They go through the `j` arm
  (`pseudo_formats.cpp:930`), so the range check and back-patching are
  shared: `call f` = `jal ra, f` and `tail f` = `jal x0, f`. That is one
  instruction with ±1 MiB reach, by the user's choice over auipc + jalr.
  The instruction docs and the editor list now offer both.
- **la of a `.text` label** stays unsupported. Its editor diagnostic now
  reads "la needs a label defined in .data; '<name>' is not a .data
  label" (`pseudo_formats.cpp:76-78`). It used to say only "Invalid
  label reference". It cannot always say ".text", because the parser
  runs in one pass and the label may be defined below the `la`.

`test/call_tail_test.cpp` has 7 tests:
- a backward call, a nested call saving ra, a tail out of a called
  function, and a top-level tail, on all five models (padded). The
  links and landings come from `~/atlas-verify/e3/gen_call.py`
  (4 × index);
- the jal encodings;
- the `la` message.

**Red:** all 7. **Control** (the parser change reverted alone): all 7.
Reverting only the JSON edits fails
`InstructionDocs.TheSupportFlagMatchesWhatTheAssemblerDoes`, which shows
that test is sensitive.

---

## 112. FIXED: Undoing an ecall read does not give the input back, so stepping it again hangs

**Fixed in Phase 1b (`09c0425`).** `StepDelta` carries the line a read
consumed. Undo puts it back at the front of the input queue
(`ReturnConsumedInput`), and Redo takes it again (`RetakeConsumedInput`).
The 10 step/undo/step cases in `test/ecall_undo_test.cpp` that hung
before now pass on all five models, plus
`StepKUndoJRedoJThenRunToTheEndMatchesAnUninterruptedRun`. The text below
is the original finding.

`ServeSyscall`'s read pops the line it consumed from `input_queue_`
(`processor_base.cpp:656`). Neither undo record has a slot for it:
`StepDelta` (`processor_base.h:64`) has none, and `RV5StageVM_Base::Undo`
(`rv5s_processor_base.cpp:987`) and `RVSSProcessor::Undo`
(`rvss_processor.cpp:1018`) restore registers, memory, the PC and the
pipeline, not the queue.

After Undo past a read, stepping forward again re-executes the read,
which finds the queue empty and waits forever (the untimed `input_cv_`
wait).

**Measured** on all five models (`test/ecall_undo_test.cpp`): with the
read's step inside the undone range, every step-k/undo-j/step-j
sequence hung at the test's 3 s watchdog. That is rvss from k = 21 and
the pipelines from k = 25, the step that serves the read. Those
sequences are now skipped and counted in the test: 21 on rvss and 25 on
each pipeline, with 110 and 138 others checked.

Everything else about Undo across an ecall holds:
- step to the end, then Undo to the start, restores the full state for
  print, read and exit on all five models;
- the E1 writeback flush and redirect replay exactly;
- an out-of-tree steprewind matrix over print, read and exit gives 15
  rows, 14,450 cells (Undo and Redo), 0 differing. The input is fed
  repeatedly there, which masks this entry on purpose.

**Not fixed:** the fix needs `StepDelta` to carry the consumed line and
both Undo implementations, and Redo, to put it back. All of that is
outside the code E1 added, which was E2's limit for this part.

---

## 113. RMM (round to nearest, ties to max magnitude) is not implemented

rm = `0b100` hits `default: break` in both `Alu::fpexecute` and
`Alu::dfpexecute` (`alu.cpp:388-390`, `:770-772` before E3). No rounding
mode is set, so the operation runs in whatever mode the thread is in,
which is nearest-even after 107's fix. RMM and RNE differ only on an
exact tie, so every RMM result off a tie is right and every tie goes
to even instead of away from zero.

Found while writing 107's explicit-mode tests (E3). Ties computed exactly
with `Fraction` by `~/atlas-verify/e3/gen_dround.py`:

| instruction | RMM (spec) | here (RNE) |
|---|---|---|
| `fadd.d` 1.0 + 2^-53, rmm | `0x3FF0000000000001` | `0x3FF0000000000000` |
| `fadd.d` -1.0 + -2^-53, rmm | `0xBFF0000000000001` | `0xBFF0000000000000` |
| `fcvt.l.d` 2.5, rmm | 3 | 2 |
| `fcvt.l.d` 0.5, rmm | 1 | 0 |
| `fcvt.l.d` -0.5, rmm | -1 | 0 |

`test/double_rounding_test.cpp` asserts RMM only off ties. Not fixed,
by decision: `fenv` has no RMM, so it needs software rounding.

---

## 114. FIXED: the explicit rounding-mode forms of eight D conversions did not assemble

The rounding-mode syntax row of eight conversions named the opposite
operand classes from their plain row (`instructions.cpp:961-974` before
E3):

| mnemonics | had | needs |
|---|---|---|
| `fcvt.w.d`, `fcvt.wu.d`, `fcvt.l.d`, `fcvt.lu.d` | FPR, GPR, RM | GPR, FPR, RM |
| `fcvt.d.w`, `fcvt.d.wu` | GPR, FPR, RM | FPR, GPR, RM |
| `fcvt.s.d`, `fcvt.d.s` | GPR, FPR, RM | FPR, FPR, RM |

So `fcvt.l.d x5, f6, rtz` never parsed. The single-precision rows were
right. Found while writing 107's explicit-mode tests: there was no way
to ask fcvt.l.d for rtz.

**Fixed in E3 (`56aaa97`; test `9592fb0`).** The eight rows are fixed
(`instructions.cpp:963`).
- **Red:** 141 tests. That is the encoding test (32 encodings against a
  spec-layout encoder) and 140 explicit-mode fcvt.l.d cases (rtz/rdn/rup
  on 8 values × 5 models, plus 20 non-tie rmm).
- **Control** (reverted alone): the same 141.

---

## 115. FIXED: Undo did not restore the flags an FP op wrote

On every model an F/D op wrote `fcsr` outside the step delta: rvss in
`ExecuteFloat`, the pipelines in EX. Undoing the op left its flags
behind.

**Measured** with `CsrUndo.StepToTheEndThenUndoToTheStart/FpFlagsAndFrm`
(red at `e2b2214`). After undoing every step, `fcsr` was `0x10`, not 0,
on all five models.

**Fixed:**
- the pipelines, by 104's retirement write (`rv5s_processor_base.cpp:699`);
- rvss in `773ffcc` (`WriteFpStatus`, `rvss_processor.cpp:422`).

Each records the `fcsr` change.

**Control:** rvss's record removed. That case fails on rvss only.

---

## 116. FIXED: FP loads and stores clear `fflags`

`flw`, `fsw`, `fld` and `fsd` go through the FP execute path for their
address add, and that path writes its status (0) to `fflags`. RISC-V
loads and stores never touch the flags.

**Measured** after E4, the same on rvss, nh-nf and h-f: `fdiv.s 1, 0`
then `fsw` takes `fflags` from `0x02` to 0, and an `fld` after it leaves 0.

| | pipelines | rvss |
|---|---|---|
| before E4 (from the code, not measured) | all four: each variant's execute path wrote its status after the address add | only `flw`/`fsw` (`ExecuteFloat`); `ExecuteDouble` wrote nothing (108) |
| since E4 (measured: `fsw`, `fld`) | the same, now at writeback | all four |

Note: the isasweep programs that end in `fsd` therefore show
`fcsr = 0`.

It is 72's "replace", reaching instructions that should raise nothing.
A fix belongs with 72 (accrue): OR-ing a 0 status changes nothing.
Recorded, not fixed.


**Fixed in E5 by 72's accrual (`5940e0f`).** A load or store's status is 0, and OR-ing 0 changes nothing. No special case was needed.

Measured after E5 on all five models (`Fflags/Accrual`): `fdiv.s 1, 0` then `fsw` leaves `fflags` at `0x08`. So does `fsw`, `flw`, `fsd`, `fld` after it. `fdiv.d 1, 3` then `fsd`, `fld` leaves `0x01`. Before E5, `fsw` took it to 0.

---

## 117. FIXED: `cycle`, `instret` and numeric CSR addresses do not assemble

Only `fflags`, `frm` and `fcsr` are CSR names (`csr_to_address`,
`registers.cpp:170`).
- `csrr x5, cycle` and `csrrs x5, 0xC00, x0` fail to parse.
- The register file has slots for every address, but nothing counts
  into `cycle`/`instret`.

Recorded in E4 as decided, not implemented. `rdcycle`/`rdinstret`
would need both the names and live counters.

### Fixed

In `a25be3b` (Phase 1a). Test: `test/csr_counters_test.cpp` (26).

- **Names.** `cycle` (0xC00) and `instret` (0xC02) are accepted at the
  four CSR operand sites only (`counter_csr_to_address`). They are not
  lexer keywords, so labels named `cycle:` and `instret:` still work.
  `rdcycle rd` / `rdinstret rd` are `csrrs rd, 0xC00/0xC02, x0`.
- **Numbers.** Accepted only for a CSR Atlas implements: 0x001-0x003,
  0xC00, 0xC02. Any other address in 0..0xFFF is "CSR 0x340 is not
  implemented in Atlas"; above 0xFFF is "CSR address out of range".
- **Read-only.** Writing an address with bits [11:10] == 0b11 is a parse
  error, e.g. "cycle (0xC00) is read-only": csrrw/csrrwi always write,
  csrrs/csrrc(i) and csrs/csrc(i) when rs1/uimm != 0. `csrr` and
  `rdcycle` stay legal.
- **Live values** (`ProcessorBase::ReadCsrLive`):
  - `instret` is the count before the reading instruction retires (the
    Zicsr rule), on every model.
  - `cycle` is read where the model serves the CSR instruction: **rvss in
    execute**, before that step is counted; **the pipelines in
    writeback**, before that cycle is counted.

Pinned on all 5 models for `addi` x3; `csrr x5, instret`; `csrr x6,
cycle`; `rdinstret x7`; `rdcycle x8`:

| model | x5 (instret) | x6 (cycle) | x7 (instret) | x8 (cycle) |
|---|---|---|---|---|
| rvss | 3 | 4 | 5 | 6 |
| rv5s HF, HNF, NHF, NHNF | 3 | 12 | 5 | 22 |

On the pipelines instruction 3 reaches WB in cycle 7; each CSR
instruction flushes the younger stages and refetches pc + 4, so the next
reaches WB 5 cycles later (7, 12, 17, 22).

---

## 118. The livesweep and modelsweep gates cannot see flags or cycles

Each record reads one target register: GPR or FPR, from `ReadGpr`/`ReadFpr` (`harness/livesweep/main.cpp:67`, `harness/modelsweep/main.cpp:87`). Neither reads `fcsr` nor the cycle count.

So E5's flag change (72) and stall change (78/105) left both md5s unchanged. That is right, since no register value changed, but it also means neither gate could have caught a regression in flags or timing.

What covered those instead:
- `Fflags`, `HduFalseStall`, `rv5s_control_flow_test`;
- the isasweep, which compares `fcsr` across all five models and checks `fflags` against `fpo.py` after each F/D op.

Recorded (E5); the harness is out of tree.

---

## 119. BY DESIGN: A CSR instruction is not a producer to the hazard unit

**Decided in Phase 1b (`a86c3d9`): by design.** The pipelines serve a CSR
instruction at writeback, write rd there, and flush and refetch
everything younger, so no reader of rd is in flight when it is written.
A `reg_write` for SYSTEM would add stalls and forwarding for readers the
flush discards anyway. Proven by
`CsrCounterValues.ACsrResultReachesTheInstructionsRightAfterIt` on all
five models with no padding (`csrr x5, instret; addi x6, x5, 1`, and
readers at distance 2, as both operands, as store data and as a branch
operand). The text below is the original question.

**Asked, not decided (E6).** The control unit sets no `reg_write` for SYSTEM (`rv5s_control_unit.cpp`, no `0b1110011` case). So `producerWritesGpr` returns false for `csrrw`/`csrrs`/`csrrc` and their `i` forms, although each writes rd in the integer file.

Today that is harmless. `serve_csr_at_writeback` (`rv5s_processor_base.cpp:814`) writes rd itself and flushes IF/ID, ID/EX and EX/MEM. So no reader of rd can be in flight when it is written, and the E6 sweep shows 0 differences for `csrrs` as a producer at every distance.

`test/hazard_tables_test.cpp` pins today's view with this reason. The question for you: keep it that way, which is cheapest and relies on the flush, or give SYSTEM a `reg_write` that writeback ignores, so the table matches the spec on its own?

---

## 120. FIXED: `ebreak` assembles to `0x00001073`, a CSR instruction

**Asked, not decided (E6).** The encoder's row has funct3 `001` (`instructions.cpp:579`, and `:55`). The spec's `ebreak` is `0x00100073`: funct3 0, imm 1. The disassembler already expects the spec form (`instructions.cpp:1716`).

As assembled, `ebreak` executes as `csrrw x0, 0x000, x0`, a write of 0 to CSR 0 (ustatus), and nothing else happens.

Fixing the encoding changes what an `ebreak` does on every model. The models test SYSTEM with funct3 0 for the syscall path, so it would then be served like an `ecall` unless that path checks imm. What should `ebreak` do (halt, breakpoint, or nothing)? That is a design decision.

`test/hazard_tables_test.cpp` checks the table on the spec word and prints the assembled word.

### Fixed

In `405ab74` (Phase 1a): `ebreak` encodes through the I3 table with
funct12 = 1, giving `0x00100073`. Decided: it retires as a no-op on every
model (the syscall path serves only imm == 0, and the pipelines do not
flush for it). Pausing the run like a breakpoint is Phase 1b.
Done in Phase 1b (`0199a38`): a Run pauses after an `ebreak` retires, as
at a breakpoint, and the status bar says `Paused at ebreak (line N)`; the
pipelines serve it at writeback and flush like `ecall`. In `atlas-cli` the
REPL returns to its prompt on it and batch mode prints it and goes on
(**167**, `docs/CLI.md`). Tests: `test/ebreak_test.cpp`.
`hazard_tables_test.cpp` now uses the assembled word. Test:
`test/ebreak_test.cpp` (13).

---

## 121. FIXED: an FP store claimed to write the f register named by its imm[4:0]

Decode sets `freg_write = isF || isD` for every F/D instruction (`rv5s_processor_base.cpp:326`). `producerWritesFpr` returned true for every non-OP-FP opcode (`rv5s_forwarding.h`). So `fsw`/`fsd` looked like a producer of f[bits 11:7], which for a store is imm[4:0].

Measured before the fix (`fsw f1, 8(x11)` then `fadd.s f3, f8, f8`, against the same program reading f9):

| | rvss | h_nf | h_f | nh_f | nh_nf |
|---|---|---|---|---|---|
| f3 | 5.0 | 5.0 | **`0x10800408`** | **`0x10800408`** | 5.0 |
| cycles (f9 control) | 25 steps | **31** (29) | 29 (29) | 29 (29) | 29 (29) |

On the forwarding models this was a **wrong value**: the store's address was forwarded into f8. On h_nf it was a 2-cycle false stall.

**Fixed in E6 (`a439f33`; red `5e93ccf`):** `producerWritesFpr` returns false for opcode `0100111`.

**Tests:**
- `Spec/HazardTables…/fsw` and `…/fsd`;
- `Distance0/HazardSweepSubset…/fsw-then-*` and `…/fsd-then-*`;
- the E6 sweep, with `sw`/`sd`/`fsw`/`fsd` producers (imm[4:0] = 5).

Neither E5's 9 cases nor any padded sweep could see it.

---

## 122. nh-f: `jalr x5, 279(x5)` three instructions after `feq.s x5` runs away

**Open (E6).** Found by the hazard sweep (`~/atlas-verify/e6/hazsweep`, program `p32939`). The sequence is `feq.s x5, f9, f13` (x5 = 1), three `addi` fillers, then `jalr x5, 279(x5)`, whose target is the label right after it.

| | result |
|---|---|
| rvss, h_nf, h_f, nh_nf | x5 = the link, 280 |
| nh_f | never ends (20000 steps); x5 stays 1 |

Only this combination fails. Each of these is right:
- the same with `jalr x20` (rd ≠ rs1);
- k = 0, 1, 2;
- `fcvt.w.s`, `fmv.x.w` or `fclass.s` as the producer.

At k = 3 the producer has retired, so this is inside nh_f's contract. Not investigated further in E6.

---

## 123. A writeback-served instruction costs 4 bubbles, not 3

**Recorded, and asked (E6).** A redirect's target is fetched the cycle **after** the resolving stage (`rv5s_processor_base.cpp:493-495`):

| redirect resolved in | bubbles |
|---|---|
| EX (jumps) | 2 |
| MEM (taken branches) | 3 |
| WB (CSR instructions, and `ecall`, served at writeback since E1/E4) | 4 |

The E6 prompt's rule said 3 for CSR and ecall. The sweep measured 4 for every CSR instruction (the first run's uniform +1 per CSR). The analytic model uses 4, consistently with the code's own convention. `ecall` goes through the same redirect, but it was **not measured**: the sweep has no ecall.

Whether a WB-resolved redirect should fetch in the same cycle, which would make it 3, is a design question.

---

## 130. A no-write-allocate store miss reaches the next level as four byte writes

**Recorded, and asked (E8).** On a store miss under no-write-allocate, `Cache::writeGeneric` forwards the value **one byte at a time** (`cache.cpp:551-564`, `m_nextLevelMemoryRef.writeByte` per byte). When the next level is the L2, each byte is a separate L2 access: one missed `sw` is counted as **four** L2 accesses, and under the L2's own no-write-allocate all four are misses.

Found by the E8 cache lab (`~/atlas-verify/e8`), which compares every level with a textbook model where one store is one access:

| benchmark, rvss, L1 write-through + no-write-allocate | L2 hits | L2 misses |
|---|---|---|
| matmul_ijk, simulator | 184 (dm256) | **783** |
| matmul_ijk, model | 184 | 207 |

783 - 207 = 576 = 192 missed stores x 3. Every configuration with write-through + no-write-allocate shows the same +576 on both matmul benchmarks. The loads-only benchmarks and the write-back + write-allocate configuration agree exactly. The L1 counts are right: the L1 counts the store once.

The byte loop exists for a store that straddles two lines with one of them cached. A fix would forward one sized write when no byte of the access is cached. That changes the L2 numbers the UI shows, so it is a question: should one store be one L2 access?

---

## 131. `CacheConfig::lineCount` holds the number of sets, and the UI's "2^n Lines" sets it

**Recorded (E8).** `Cache::reconfigure` passes `newConfig.lineCount` to `setupCache` as the **set count** (`cache.cpp:80`), and `getConfig` returns `m_setCount` in it (`cache.cpp:791`). The Cache tab's "2^n Lines" spin box fills that field (`cache_config_widget.cpp:75`). So "Lines" means sets, and the total number of lines is sets x ways.

What the tab shows is consistent with that:
- the "Size" field is sets x ways x line bytes, **in bytes** (`cache.cpp:708`, shown at `cache_config_widget.cpp:127`);
- the table has sets x ways rows (`cache_model.cpp:47`).

A 1024-byte cache with 16-byte lines is therefore 64 rows whatever the associativity: 64 sets x 1 way, 32 x 2 or 16 x 4. Only the label and the field name are wrong. The E8 probe and `test/cache_lab_test.cpp` comment it where they build a `CacheConfig`. Renaming the field is out of scope for E8.

---

## 132. The pipelines count wrong-path instruction fetches in the instruction cache

**Recorded (E8).** Every pipeline's `pipeline_fetch` reads the instruction cache on every cycle that is not stalled (for example `rv5s_processor_h_f.cpp:290`). A stalled cycle does not refetch (`:283`). So the instructions fetched behind a taken branch, which are flushed later, are counted as accesses.

Measured on the cache lab (I$ 64 sets x 4 ways x 16 B; the same on all four pipelines):

| benchmark | taken branches | rvss I$ hits | extra pipeline I$ accesses |
|---|---|---|---|
| stride_1 | 1023 | 10249 | +2046 |
| temporal_repeat | 255 | 2590 | +504 |
| matmul_ijk / jik | 574 | 15089 | +1134 |

That is **2 per taken branch**, except where the fall-through is past the end of the program; no fetch happens there. All extra accesses hit here, because the fall-through lines are already cached, so misses equal rvss. In a program whose wrong path touches a new line, they would also cause misses and evictions.

This is what the hardware would do, so it is not called a bug. A lab that quotes I$ figures should take them from rvss or say which model.

---

## 133. There is no random replacement policy

**Recorded (E8).** `ReplacementPolicy` is LRU, FIFO or Custom (`cacheconfig.h:19-24`). A random policy would be a Lua script or a new built-in. The lab compares LRU and FIFO only. `examples/custom-replacement-scripts/` now has `lru.lua` and `fifo.lua`, which give exactly the built-in counts (`CacheLabLuaPolicy.*`), beside the original `lfu.lua`.

---

## 134. FIXED: `examples/cache_test_simple.asm` never ends

**Fixed in Phase 1c** (`fix(examples): three cache examples end with the exit ecall`). E8
kept the self-loop, as asked then; Phase 1c asked for an exit. The program now ends with
`addi a7, x0, 10` and `ecall`, the exit call, so a Run returns: 9 cycles on rvss, 13 on
rv5-h-f. What it shows is unchanged: a store, then a miss and three hits on the same word
(t2 to t5 hold 5 on every model but nh_nf, which handles no hazards). `cache_test_2.s` and
`custom_policy_lfu_read_1000.s` (**166**) end the same way now.
`ExamplesEnd.EveryExampleEndsWithinTheCycleCap` (`test/examples_terminate_test.cpp`) runs
every program in `examples/` on all five models and fails if one is still running after
40,000 cycles. Before the change it failed on exactly these three, on every model. The text
below is the original finding.

**Was recorded (E8).** It ends with `end: beq x0, x0, end`, a self-loop, so Run does not return. It is kept in place, as asked. The cache-lab programs in `examples/cache_lab/` end by running off the end of the program.

---

## 140. FIXED: The window has no way to give an ecall read its input

`ProcessorBase::ServeSyscall`'s read service (`SYSCALL_READ` = 63)
waits on `input_queue_` (`processor_base.cpp:648-652`).
`ProcessorBase::PushInput` (`processor_base.h:364`) fills that queue,
and its only callers are `ProcessorManager::pushInput`
(`processor_manager.cpp:382`) and `kites-cli`'s `input` command
(`command_handler.cpp:265`). Nothing in `src/ui/` calls either. So a
program that reads from stdin in the window waits until Stop. Stop does
end it, because the wait also wakes on `stop_requested_` (`:651`).

**Measured** in U5 by `GuiRunSmoke.AnEcallReadWaitsAndStopEndsIt`, on all
five models. 500 ms after Run, the run action still reads "Stop", and
Stop returns the window to idle. The read itself, with pushed input, is
covered without the window by `test/ecall_syscall_test.cpp`.

Not fixed: it needs an input widget (the log panel, or a prompt on
`VM_STDIN_START`). That is a UI feature, not this stage's crash.

### Fixed in U6 (`1e0eea3` red, fix in the commit after it)

**What the window showed before:** none of a program's output.
`ServeSyscall` printed only to `std::cout`, for print int, float, double
and string (`processor_base.cpp:535-613`) and for write to fd 1
(`:700-724`). `LogPanel` (`src/ui/log_panel/log_panel.h:12`) is never
constructed in `src/`. So in the window, output went to the terminal
that launched the app, or nowhere.

**Now:**
- An **Output** dock (`src/ui/output_panel/output_dock.*`) sits in the
  bottom area, tabbed with Problems, with a toggle in the View menu.
- `programOutput` is read-only and receives `programOutputSignal`, which
  carries exactly the text the program printed. `std::cout` is unchanged,
  so kites-cli and the tests still read it.
- When a read is about to wait, `inputRequestedSignal` enables the
  `programInput` line. Enter calls `ProcessorManager::pushInput` and
  echoes the line.
- Both signals reach the window through `Qt::QueuedConnection`.
- The panel is cleared on every Run, Debug Run and reload
  (`tryParseAndLoadProgram`). Stop still ends a wait, and the input line
  closes.

**Measured** by `GuiRunSmoke` on all five models: Prints, ARunRead,
StopWhile and SteppingOntoARead, 20 cases, all red before.

---

## 141. FIXED: `fence`, `fence_i`, `fmv.s.x` and `fmv.x.s` are listed as instructions but do not assemble

All four are in the assembler's tables:
- `fence` and `fence_i` are in `valid_instructions`
  (`src/common/instructions.cpp:363`), `PseudoInstructions` (`:445`)
  and `instruction_syntax_map` (both `O` and `PSEUDO`, `:838-839`,
  `:870-871`), and `getExpectedSyntaxes` documents `fence`.
- `fmv.s.x` and `fmv.x.s` are in `instruction_string_map`
  (`:330`, `:332`), as old names of `fmv.w.x` and `fmv.x.w`.

None of them assembles. `fence` gives "Invalid instruction type: fence",
and nothing in `src/assembler/` handles it. The two `fmv` aliases give
"Failed to parse file". So completion and the docs offer four
mnemonics the assembler rejects.

**Measured** in U5 by `test/profiler_instruction_type_test.cpp`, which
enumerates every mnemonic in those maps. All four are pinned there as
"listed but rejected" (`kListedButRejected`). If one starts to assemble,
its case fails until it is given a profiler type.

Not fixed: assembler work, outside a UI stage.

### Fixed

In Phase 1a: `fmv.s.x` / `fmv.x.s` in `58eeac7` (see **54**); `fence`,
`fence.i` and `fence_i` in `94d40cb`, encoded through the I3 table
(`fence` = `0x0FF0000F`, pred = succ = iorw; `fence.i` = `0x0000100F`).
The models already decode opcode 0001111 as a no-op. `fence` with
explicit operands (`fence rw, rw`) is not supported yet and says so.
`kListedButRejected` is gone. A no-op is not enough for `fence.i`: see
**162**. Tests: `test/fence_test.cpp` (11),
`test/fmv_alias_test.cpp` (5). The unused `fence` / `fence_i` rows in
`PseudoInstructions` are removed in the Phase 1a docs commit.

---

## 142. FIXED: Stepping the last instruction resets the processor in the same step

`ProcessorManager::step()` calls `RequestStop()` whenever
`StepAndNotify()` returns false (`processor_manager.cpp:338-349`).
`RequestStop()` runs `StopAndReset()`, which ends in `Reset()`
(`processor_base.cpp:191-215`, `:154-158`).

Both families return false on the step that **completes** the program,
not on the step after it:
- rvss returns `program_counter_ < program_size_` after the step
  (`rvss_processor.cpp:1041`);
- rv5s returns false once the PC is past the end and the pipeline has
  drained (`rv5s_processor_base.cpp:83`).

So the step that retires the last instruction also wipes the registers,
the counters and the Undo history. Entry 67 (and the note under 83)
describes a reset when stepping *past* the end. It happens one step
earlier than that.

**Measured** in U5 on the 24-instruction loop of
`test/profiler_line_counts_test.cpp`, through `ProcessorManager::step`:
- rvss: retired reads 23 after step 23, then 0 after step 24;
- h_f: 23 after cycle 32, then 0 (and cycle 0) after cycle 33.

In the window, a Debug Run stepped to its end leaves every register
reading 0 and an Undo with nothing to undo, on all five models. This was
found by a probe in `gui_run_smoke_test.cpp`, removed before commit.

Not fixed: the end-of-program policy belongs with 67, and the change
needs a stop that does not reset. The tests that step stop one retire
short of the end, and say why.

### Fixed in U6 (`ff33d8c` red, fix in the commit after it)

When a program ends, the processor stops and keeps its state, whichever
way the program ended. 67's U6 section has the stop path.

**`ProcessorBase::ProgramEnded()`** is true when either holds:
- the PC is past the end (and, on a pipeline, the pipeline has drained:
  the `RanOffTheEnd` override);
- or an exit was served in a cycle that has not been undone. That is
  `exit_cycle_`, the cycle count once the exit's step completed, so Undo
  un-ends the program and Redo re-ends it.

**In the window:**
- the status label (`runStatusLabel`) says "Program finished", or
  "Stopped" after the user pressed Stop;
- Step stays disabled;
- Undo and Redo are enabled after any finished run.
Run or Debug Run again reloads and resets, as before.

**Measured:** before the fix, `ProgramEnd` (15 cases) and three new
`GuiRunSmoke` cases (15) were red, 30 of 30. Every stepped end read
retired 0, cycles 0 and zero registers. Steps after it executed the wiped
memory (retired 1, cycles 5 on h_f).

---

## 143. An ecall or CSR instruction costs four cycles on the pipelines, not the three the comments say

`serve_ecall_at_writeback` says "The cost is the flush: three bubbles per
ecall" (`rv5s_processor_base.cpp:814`). E4's CSR service is placed the
same way. The header of `rv5s_processor_nh_nf.cpp:7-8` gives JAL/JALR
"1 bubble" and a B-type "2 bubbles".

Measured in U5 by `ProfilerCounters` (`test/profiler_counters_oracle_test.cpp`),
the same on all four pipelines:

| | lost cycles | rule: decided in stage S loses S-1 |
|---|---|---|
| taken branch (MEM) | 3 | 3 |
| jal (EX) | 2 | 2 |
| ecall, CSR (WB) | 4 | 4 |

So the machine follows one consistent rule. A redirect never fetches its
target in the same cycle, so every younger instruction is lost, plus that
cycle's fetch slot. The comments undercount by one. The U5 brief's "3
bubbles" for ecall and CSR came from the same comment.

Not changed: the behaviour is consistent, and only the comments are wrong.
Fixing them is engine-side.

---

## 144. FIXED: Stepping onto an ecall read froze the window

A manual Step runs on the UI thread: the Step action calls
`ProcessorManager::step` (`main_window.cpp`, `setUpExecutionActions`),
which calls `StepAndNotify`. A step that serves a read (a7 = 63, fd 0)
with no input queued then waits in `input_cv_.wait`
(`processor_base.cpp`, `SYSCALL_READ`) on that thread. Nothing can type
the input, and Stop cannot be pressed: the window is frozen.

**Measured** in U6 at `1e0eea3`. `SteppingOntoAReadAsksForInputInsteadOfFreezing`
hit ctest's 60 s timeout on all five models. gdb on h_f showed thread 1
in `std::condition_variable::wait`, reached through `ServeSyscall`,
`serve_syscall_at_writeback`, `pipeline_writeback`,
`RV5StageProcessorHF::Step`, `StepAndNotify`, `ProcessorManager::step`
and the Step action's lambda.

**Fixed:**
- `ProcessorBase::NextStepWaitsForInput()` asks first. It is true when
  the next step serves an ecall with a7 = 63 and a0 = 0 and the input
  queue is empty. Every older instruction has retired by then, so a7/a0
  are final.
  - rvss: the instruction at the PC (`NextStepServesEcall`, read with
    `peekByte`).
  - rv5s: the ecall in MEM/WB, which writeback serves next (override in
    `rv5s_processor_base.h`).
- When it is true, the Step action opens the Output panel's input line
  instead of stepping. The held step runs as soon as the line is entered.

A Run, or a resumed Debug Run, waits on the worker thread as before, and
the input line serves it the same way.

## 145. A taken branch "flushes the two instructions behind it", but costs three cycles

The Profiler's tooltip for Branch mispredictions
(`processor_manager.cpp`, `ProcessorManager::metrics`) says a taken
branch "flushes the two instructions behind it". That is true of what
the machine holds: when the branch is in MEM, `pipeline_memory` resets
IF/ID and ID/EX, the two younger instructions. But the same cycle's
fetch is skipped as well (`fetch_and_advance_pc`, `rv5s_processor_base.cpp:519-523`):
the target is fetched the cycle after. So a taken branch costs three
cycles, as E6's analytic model has it (+3), not two.

The T1 ExecutionTrace draws that skipped fetch the way a textbook
diagram does: the instruction at the PC is in IF that cycle and is
squashed with the other two. Its `redirect.squashed` therefore has three
slots for a branch, two for a jump (resolved in EX) and four for a
CSR instruction or ecall (served in WB, see 143). The Profiler's new
"Flushed cycles" row counts those slots.

**Open:** the mispredictions tooltip's "two instructions" is left as it
is (T1 changes no existing text). The Flushed cycles tooltip says three.

## 146. The hazard unit stalls a wrong-path instruction, and Stall cycles counts it

On h_nf, an instruction fetched after a taken branch can stall in ID on
a dependence, one or two cycles, before the branch reaches MEM and
flushes it. (h_f could do the same behind a load; none of T1's programs
shows it, so that is not measured.) `total_stall_cycles_` counts those
cycles, so Stall cycles includes stalls of instructions that never
retire. They cost nothing extra: they overlap the branch's three lost
cycles.

**Measured** in T1 by the generated timing programs
(`test/timing_cases.inc`): gen24, gen58, gen60 and gen63 on h_nf. In
gen24, `addi x5, x7, 1` after `beq x8, x8, L4` waits one cycle in ID,
then the branch squashes it. The machine and the trace both count the
cycle (the trace's stall total equals the Profiler's on every program).
The Python rules count only the stalls of instructions that retire, so
`execution_trace_test.cpp` compares those.

**Open, a design question:** should Stall cycles count only stalls that
cost a cycle? The trace keeps both visible: the stalled cell of a
squashed row is drawn stalled and then crossed out.

## 147. FIXED (final/polish): The Profiler's counter names elide in its narrow pane

T1 added a third column to the Profiler's counter table: Source, with
[Measured] or [Modelled] (WP-05). The table sits in a pane about 250 px
wide at a 1400 px window. With the names sized to their contents, the
Source column pushed Value out of view. So Value and Source are now
sized to their contents and the name column takes the rest and elides:
"Instructions retired" reads "Instr…" and the indented split rows
("load-use", "RAW, no forwarding") are shortened too.

Seen in the T1 offscreen shots (`~/atlas-shots/t1-grid/profiler_*.png`).

**Open:** widening the pane (the splitter's start sizes) or moving the
tag into a tooltip are layout decisions left to the user. Every row's
tooltip starts with its tag and says what the number is.

**147.1 (final/polish), the pane widened.** The user decided: after the
Processor tab's counters moved to the Profiler, the Profiler pane must fit
at the default window width. `ProfilerTab` now splits the source and the
numbers 55 / 45 (splitter start sizes 550 / 450, stretch 11 / 9, so the
proportion holds on resize); the right pane was about 284 px of 1,046 and is
now about 461. At a 1400 x 900 window every column of the counter table,
the instruction-type table and the four "More metrics" tables is shown
whole, with no horizontal scroll: the names no longer elide, and the
Hottest loops table shows Share again with its full headers. The window's
minimum size is unchanged (762 x 616). Pinned by
`ProfilerLayout.EveryTableFitsAtTheDefaultWindowWidth` and
`ProfilerLayout.TheWindowsMinimumSizeIsNoLargerThanBefore`.

## 148. FIXED: Jumping forward on the timing grid after Run or Undo stopped dead

After a Run to the end and a jump back (the grid's "Jump to cycle"),
jumping forward did not move. `TimingGridPanel::jumpChunk` used Step for
every forward move, and Step is disabled once the program has ended;
Redo, which was enabled and held the undone cycles, was never tried. On
h_f the store loop of the new tests stayed at cycle 111 of 222.

**Fixed in T3** (`src/ui/timing_grid/timing_grid.cpp`): a forward jump
triggers the window's own Redo action while it advances the machine,
then Step for the rest. No engine change. Pinned by
`Models/TimingGridJump.*` on all five models:
`RunThenBackToTheMiddleThenForwardToTheEnd` (registers, memory, PC,
cycles and the exported trace JSON byte-identical after the round trip,
`dropped() == 0`), `PartialRedoThenStepMatchesAStraightRun` (60 Steps,
30 Undos, jump to 80 equals a straight run to 80, trace included),
`ForwardClampsAndNoOps` and `ForwardOnANeverRunProgramSteps`.

## 149. FIXED: A bare ProcessorManager threw on a checkout without test/vm_state/

`ProcessorManager`'s constructor builds an `RVSSProcessor`, whose own
constructor writes `vm_state/registers_dump.json` and the state dump.
Only `MainWindow`'s constructor called `setupVmStateDirectory()`, so on a
fresh checkout `ExecutionTrace.{UndoTruncatesAndRedoReRecordsTheSameCycles,
JsonRoundTrip, ExportWritesTheFile, RvssRecordsOneOccupiedStagePerCycle}`
and the three `ProfilerProvenance` tests threw "Unable to open file".
Earlier runs leave `test/vm_state/` behind, which hid it.

**Fixed in T3** (`src/processor/processor_manager.cpp`): the constructor
calls `setupVmStateDirectory()` before it creates the first processor.
Checked with the folder moved aside and in place.

## 150. FIXED: The GUI tests flake under `ctest -j`: they share `test/vm_state/temp.asm`

**Fixed in Phase 1c** (`fix(tests): each test process has its own vm_state and temporary
directory`). `globals::setStateRoot()` (`src/common/globals.cpp`) sets `invokation_path` and
every `vm_state/` path from one root, in one place. They still start at the working
directory, so the app is unchanged (**64**). `test/test_main.cpp` gives each test process its
own root and its own `TMPDIR`, inside the settings sandbox it already made per process. It
also makes `vm_state/` there before any test runs, as `test/vm_state/` already existed: many
tests assemble without making it, and the assembler writes its error dump there. A first try
without that failed 174 tests (`Unable to open file: .../vm_state/errors_dump.json`). The
temporary directory also covers five test files that wrote fixed names under `/tmp`
(`atlas_map_errors.json`, `atlas_nav_errors.json`, `atlas_pe_*.s`, `atlas_*_errors.json`,
`atlas_stream_parse_error_test.s`), which were shared the same way.

Measured on a 24-thread machine:
- **Before**, `ctest -j 8` three times on `main`: 3, 3 and 2 failures, 121 to 136 s each.
  The failures were `GuiRunSmoke.EveryProgramRunsToTheEndWithTheRightRegisters` (nh_nf, h_f),
  `GuiRunSmoke.SteppedToTheEndTheWindowKeepsTheFinalState` (nh_nf),
  `TimingGridGui.TheGridIsTheHandDrawnDiagram/2`,
  `CacheLabExpected.MeasuredInTheCacheTab` (dm1024 matmul_jik, stride_16), and
  `ResetRace.AfterStopTheProcessorIsInTheResetState` twice, with
  `Failed to parse file: .../test/vm_state/temp.asm`.
- **After**, three runs in a row: 4,643/4,643 each, in 107, 108 and 107 s. Serially, 4,643/4,643
  in 769 s. `test/vm_state/temp.asm` was not written during those runs, and no `/tmp/atlas_*`
  file appeared.

Tests: `TestIsolation.*` (`test/test_isolation_test.cpp`). Before the fix, three of its four
tests failed: the two that check the directories are the process's own, and
`TheVmStateDirectoryExistsBeforeAnyTestRuns`, against the first try. `scripts/test.sh` and the
`linux-test` preset now run 8 at a time (`docs/TESTING.md`). A test process can still leave an
empty sandbox behind (**169**). The text below is the original finding.

**Was open.** Every test process runs with working directory `test/`, and
`invokation_path` is the working directory, so all of them share
`test/vm_state/`. A Run in the window writes the editor's text to
`temp.asm` and assembles it back (`main_window.cpp`, around line 1039);
`ProcessorManager::loadProgram(std::string)` does the same.

**Measured in T3.** With the T1 and T3 GUI tests at `ctest -j24`, 1 to 4
tests fail per run, all in `Pipelines/TimingGridGui.*` and
`Models/TimingGridJump.*`; serially 0 in 8,560 repeats. An `LD_PRELOAD`
shim that logged every open of `temp.asm` (pid, test, ns time) over 8
runs showed, in 8 of the 17 failures, another test process opening it
for writing between the failing test's write and its read, 130 to 450 us
apart. Examples: `TheGridIsTheHandDrawnDiagram/nh_nf` overwritten by
`TimingGridJump.ForwardClampsAndNoOps/rvss`;
`TheGridIsTheHandDrawnDiagram/h_nf` by
`TimingGridJump.RunThenBackToTheMiddleThenForwardToTheEnd/nh_nf`. A
clobber by a test writing the same program did not fail. The other
failures are consistent with a truncation during the read itself, which
the shim does not time. Failing tests draw a program they never typed
(a taken branch in a load-use test) or an empty one.

Run ctest serially (`docs/TESTING.md`). A fix would give each test
process its own `vm_state/`, or a `RESOURCE_LOCK` on the GUI tests.

## 151. A long timing-grid jump: 3.3 s down to 1.7 s; the 1 s target is not met

Jumping from cycle 16,843 to 8,421 of `examples/cache_lab/matmul_ijk.s`
on h_f (8,422 Undos, offscreen window) took 3.27 s, with event-loop
turns up to 80 ms. Measured split: Undo alone 0.20 s (24 us each); the
per-cycle slots inside each Undo 0.75 s more; then 1.9 s of queued
timing-grid refreshes, one grid rebuild per cycle.

**Changed in T3** (`timing_grid.cpp`): the grid does not refresh while a
jump is in flight and refreshes once when it lands, and each chunk is
8 ms of moves (`kJumpChunkMs`) rather than 200 moves. Now 1.72 s back to
8,421 and 1.6-1.7 s forward to 16,843, longest turn 14 ms.

**Open:** the rest is the manager's per-cycle work inside every Undo
(about 0.62 s: the Profiler's counters, the editor and disassembly
highlight mapping, stage selection), the window's highlight receivers
(about 0.13 s) and about 5 ms of repaint per turn. Reaching 1 s would
mean deferring that per-cycle work in `ProcessorManager` during a jump,
which T3 did not change.

## 152. FIXED: The timing grid's explanation outlived its trace

Seen in the T4 hand-test: Run on h_f and click the stalled cell: "Cycle
6: addi x13, x12, 1 waits in ID because lw x12, x10, 0 ... On this
processor (hazard detection + forwarding) this costs 1 stall cycle."
Switch to h_nf or nh_f and Run: the same sentence stayed under the grid.
The view kept its selection by row and column across grid rebuilds, and
the panel never cleared the text.

**Fixed in T4** (`src/ui/timing_grid/timing_grid.cpp`, `main_window.cpp`):
the panel remembers the explained cell by model, cycle record and
instance id, and clears the selection and sentence when that cell is no
longer drawn (a model switch, a new trace, a reset, an Undo past the
cycle). The window clears it on every Run, Debug Run, reload and model
switch. `trace_explain` was already right on h_nf ("hazard detection, no
forwarding", 2 stall cycles). Pinned by
`Models/TimingGridExplain.ANewRunOnAnotherModelClearsTheExplanation/*`
and `TimingGridExplainReset.*` (9 tests).

## 153. FIXED: The Instruction Type table counted the program, not the run

On the hand-test loop the table read I 6, S 1, B 1, U 1 (each source
line once, sum 9), while Instructions retired was 13 and the editor's
per-line margin summed to 13. The table model showed
`Profiler::m_instructionTypeCounts`, a static count filled at load.

**Not deliberate.** `docs/ARCHITECTURE.md` describes the Profiler as
accumulating instruction types "as the processor is clocked". The static
numbers were asserted only incidentally, by the bounds check in
`profiler_instruction_type_test.cpp` and by known_issues 85's
no-double-count test; both still hold, because
`Profiler::getInstructionTypeCounts()` is unchanged.

**Fixed in T4** (`src/ui/profiler_tab/`): the table is the margin's own
per-line counts summed by each line's type
(`ProfilerEditor::executedTypeCounts`). No new counter, no change to
retire semantics. The margin's counts stay right through Undo and Redo,
so the table does too. Pinned by
`Models/ProfilerTypeTable.{AfterARunTheTableIsTheMarginSummedByType,
UndoAndRedoMatchAStraightRun}/*` on all five models.

## 154. FIXED: Forwarding producers and redirect "by" had instruction word 0 in the trace JSON

In the exported trace, `forwarding[].producer.instruction` and
`redirect.by.instruction` read `"0x00000000"` (their id and pc were
right; `raw[]` and `stall` producers were right). `TraceForward` and
`TraceRedirect` carry no word, and `traceToJson` wrote 0.

**Fixed in T4** (`src/processor/trace_json.cpp`): the word is looked up
by id among that cycle's stage occupants, then the earlier cycles. It
stays 0 only when no record in the trace holds the id; on the 64
generated programs that never happens. Pinned by
`Models/TraceJsonWords.EveryProducerCarriesItsInstructionWord/*` (2,676
references on the four pipelines).

## 155. The Stall cycles rows read "n/a" under a [Measured] tag on nh_f and nh_nf

**Open, cosmetic.** On the models without a hazard unit there is no stall
counter, so Stall cycles and its load-use and RAW split rows show "n/a".
The Source column still says [Measured] on those rows: the provenance
tag is per row (`processor_metrics_model.cpp`), not per value. A
"[n/a]" or empty tag for an absent value would read better; the tooltip
already says why the value is absent.

## 156. Design note: on nh_f a load-use consumer receives the load's address

**Intended hardware behaviour, not a bug; a lab teaching point.** nh_f
has forwarding but no hazard detection. In the hand-test program P1

```
    lui  x10, 0x10        # x10 = 0x10000
    addi x11, x0, 5
    sw   x11, 0(x10)      # mem[0x10000] = 5
    lw   x12, 0(x10)      # x12 = 5
    addi x13, x12, 1      # expected 6
```

the `addi` is in EX while the `lw` is in MEM, before the load's data
exists. The EX/MEM forwarding path carries what EX/MEM holds, the `lw`'s
ALU result, which is the address 0x10000. So x13 = 0x10001 on nh_f, and
6 on rvss, h_nf and h_f. Checked in T4 with the same sequence on
`lirepro` (x5/x6/x7 for x10/x12/x13): nh-f x7 = 0x10001, the others 6.
(nh_nf goes wrong in a different way on this program: without
forwarding the `sw` reads the old x11 and stores 0.) Without a hazard
unit the program must place one independent instruction (or a nop)
between a load and its consumer; the timing grid's explanation says so.

## 157. FIXED: The Cache tab showed the hit rate as a fraction with a percent sign

Seen in the T5 hand-test: `examples/cache_lab/stride_1.s` on L1 (2^n
Lines 4, 2^n Ways 0, 2^n words/line 2, Write Through, Write No Allocate,
LRU) gave Hits 768, Misses 256 and Hit rate "0.75 %".
`CacheStats::hitRate` is a fraction, 0 to 1 (`Cache::updateStats`; the
engine value is pinned at 0.75 by `cache_test.cpp`), and
`CacheConfigWidget::cacheStatsUpdatedSlot` printed it with " %".

**Fixed in T5** (`src/ui/cache_tab/cache_config_widget.cpp`, the one
widget behind all three sub-tabs): the field shows `hitRate * 100` with
two decimals, "75.00 %". The engine value is unchanged. Pinned by
`CacheTabHitRate.{Stride1ReadsSeventyFivePercent,
Stride16ReadsZeroPercent, OneHitInThreeReadsAPercentageWithTwoDecimals}`.

## 158. DONE: The Cache tab's Statistics box shows Evictions

The engine counts evictions (a valid line replaced to make room for a new
one) and `CacheStats::evictionCount` carries it; the box had no field.
**Added in T5**: a read-only "Evictions:" field beside "Size:" (first
row; a new row would have raised the whole window's minimum height by
about 35 px) on all three sub-tabs, tooltip "Valid lines replaced to make room for a new
line.", reset with the other fields on every Run. UI only. Pinned by
`CacheTabEvictions.*` (5 tests, E8 oracle numbers: stride_1 240,
stride_16 60, matmul_ijk 2w256 LRU 827/389/181, FIFO 788/428/220).
Known issue 83 still applies: Undo does not restore the cache counters,
this field included.

## 159. FIXED: The Cache tab showed one write policy and sent another

The E8 survey read the engine's defaults as write-through +
no-write-allocate, 1 set x 2 ways x 16 B, LRU; a fresh window showed
Write hit = "Write Back". **The survey was right and the UI wrong**, in
four ways, all in `src/ui/cache_tab/`:

1. `setConfig` selected combo items by enum value as an index. The Write
   hit list is "Write Back", "Write Through", while
   `WritePolicy::WriteThrough` is 0: write-through was shown as Write
   Back. (Write miss and Replacement Policy happened to be in enum order.)
2. No combo item carried data, so `getConfig` read an invalid QVariant
   and sent 0 for all three policies: write-through, write-allocate,
   LRU, whatever was shown. Choosing Write Back, or FIFO, never reached
   the engine; FIFO ran as LRU.
3. Hence any edit of any field (2^n Lines, say) also switched the
   engine's no-write-allocate to write-allocate.
4. A processor switch builds new caches with the engine defaults, and
   `CacheTab::changeMemoryController` only rebound signals: the screen
   kept the old settings while the engine ran its defaults.

**Fixed in T5**: every combo item carries its enum value (tagged by
label); `setConfig` and `getConfig` use it. On a processor switch the
tab applies what the sub-tabs show to the new caches (a custom
policy's script is reloaded). The engine's defaults are unchanged.
Pinned by `Levels/CacheTabConfig.*` (12 tests, three levels).

Consequence for earlier hand-tests in the window: until T5, a cache
configured in the Cache tab ran write-allocate and LRU whatever the
combos said. Loads-only programs (the stride benchmarks) were not
affected; programs with stores, or FIFO, were. The engine-level E8 tests
and the oracle comparison configure the engine directly and are not
affected.

## 160. The hit rate's unit elsewhere

**Open, nothing to fix today.** `Cache::getHitRate()` and
`CacheStats::hitRate` are fractions (0 to 1); `cache_test.cpp` pins
`getHitRate() == 0.75`. The Cache tab was their only display (157). The
Profiler tab has no cache rows, the CLI (`cli/`) prints no cache
statistics, and no dump or export (`vm_state/*.json`, the trace JSON)
carries the hit rate. Any future display, CLI line or export of it must
multiply by 100 if it adds a "%".

---

## 161. FIXED: rvss overwrites `VM_EXIT` after an exit ecall

**Fixed in Phase 1b (`3940870`).** rvss sets its end-of-step statuses
through `SetStatusUnlessExited()`, which leaves `VM_EXIT` alone once the
exit has ended the program. Tests: `EcallSyscall.ExitLeavesTheStatusAtVmExitAfterARun`
and three more in `test/ecall_syscall_test.cpp`, all five models (the 4
rvss cases failed before). The text below is the original finding.

**Was open, for Phase 1b.** An `ecall` with a7 = 10 sets
`output_status_ = "VM_EXIT"` and `exit_cycle_` in `ServeSyscall`
(`processor_base.cpp:652`, `:660`). The exit itself works on rvss: the
program stops and the instruction after the ecall never runs.

But rvss then finishes the step and sets the status from the PC alone,
replacing `VM_EXIT`:
- `DebugRun`: `rvss_processor.cpp:952-961` writes `VM_STEP_COMPLETED`, or
  `VM_LAST_INSTRUCTION_STEPPED` at the end of the text.
- `Step`: the same pair at `:1015-1024`.

The four rv5s models keep `VM_EXIT`.

**Measured** in Phase 1a (`test/ebreak_test.cpp`, first version): `li a7, 10;
li a0, 3; ecall; addi x5, x0, 7` gives x5 = 0 on all five models, but
`output_status_` is `VM_STEP_COMPLETED` on rvss and `VM_EXIT` on h_f, h_nf,
nh_f and nh_nf.

Who is exposed: anything that reads `output_status_` to learn that the
program exited. On rvss it cannot tell an exit from an ordinary step. The
test checks `exit_cycle_.has_value()` instead, which is right on all five.

Fix idea: leave the status alone in those two branches when the step was
served as an exit (`exit_cycle_` set during the step).

---

## 162. FIXED: `fence.i` does not make stores to code visible

**Fixed in Phase 1b (`575ecc6`), on all five models.** `fence.i` writes
back the L1 data cache's dirty lines (counted as write-backs; the lines
stay valid and clean), and invalidates the whole instruction cache
without counting evictions. On the pipelines it is served at writeback
like a CSR instruction: IF/ID, ID/EX and EX/MEM are flushed and fetch
restarts at pc + 4 (`RedirectKind::FenceI` in the trace). The line
changes go through the step record of **83**, so Undo puts the caches
back exactly. The `FenceI_CurrentLimitation_*` tests are flipped to
`FenceRuns.FenceI_StoreBeforeTheTargetIsFetched` and
`..._StoreAfterTheTargetWasFetched` (x10 = 2 everywhere). Further tests
in `test/fence_test.cpp` cover the write-back, the `fence_i` spelling,
cost, the trace and Undo. The text below is the original finding.

**Was open, for Phase 1b.** Since Phase 1a `fence.i` (and its
spelling `fence_i`) assembles to `0x0000100F` and retires as a no-op on
every model. Zifencei requires that after `fence.i` the hart fetches the
instructions that earlier stores wrote. Atlas does not, for two reasons:

- Fetch reads through `MemoryController::instruction_cache_` (backed by
  L2), while stores go to the write-back `l1_cache_`
  (`memory_controller.cpp:5-10`, `:95-98`). Nothing writes the data cache
  back or invalidates the instruction cache, so a line already in the
  I-cache keeps the old word.
- The pipelines have younger instructions already fetched in IF and ID, and
  `fence.i` does not flush them.

Found by `/code-review` on `main..fix/assembler`.

**Measured** in Phase 1a. Each program stores the word for
`addi x10, x0, 2` over a later `addi x10, x0, 1`, runs `fence.i`, then
reaches the rewritten instruction. The spec answer is x10 = 2.

| probe | rvss | h_f, h_nf, nh_f, nh_nf |
|---|---|---|
| 1. target not fetched before the store, straight-line fall-through | **2** (new word) | **1** (old word, prefetched in IF/ID) |
| 2. target ran once, rewritten, `fence.i`, jump back to it | **1** (stale I-cache line) | **1** (stale I-cache line) |

rvss passes probe 1 only because the target's cache line is first fetched
after the store. Probe 2's jump refetches on every model, so its failure is
the I-cache alone.

Pinned as `FenceRuns.FenceI_CurrentLimitation_StoreBeforeTheTargetIsFetched`
and `..._StoreAfterTheTargetWasFetched` in `test/fence_test.cpp`. Phase 1b
flips both to 2 on every model.

**The fix has three parts:**
1. Pipelines: serve `fence.i` like a CSR instruction, flushing the younger
   stages and refetching from pc + 4 (same cost in bubbles; see **123**,
   **143**).
2. Every model: write back the L1 data cache and invalidate the
   instruction cache on `fence.i`.
3. A cache invalidate that keeps the statistics and works with Undo.
   `Cache::flush()` cannot be used as it is: it calls `reset()`, which
   zeroes the hit, miss, write-back and eviction counts and clears the
   access history (`cache.cpp:675-712`). This is the same cache-Undo code
   as **83**.

`instruction_docs.json` carries a caveat on `fence.i` and `fence_i` that
cites this entry.

---

## 163. Undo past a cache reconfigure is exact for the program, not for the cache counters

**Open, accepted for now.** Undo rewinds the caches from each step's
`CacheChange` (**83**). A change recorded before a cache was reconfigured
belongs to the old geometry, so `Cache::revertStep` refuses it
(`MemorySystemStepChange.RefusedAfterAnyCacheIsReconfigured`). Undo then
falls back to the old byte path: it writes the old bytes back through
the cache. Registers, memory as the program reads it and the PC come
back exactly (`CacheUndo.UndoAfterAReconfigureKeepsTheArchitecturalState`),
but the reconfigured cache's hit, miss, write-back and eviction counts
and its lines are not the ones an uninterrupted run would have: the
fallback's writes count as accesses. A reconfigure already resets the
counters, so this only shows if you reconfigure, step, and undo past the
reconfigure.

---

## 164. Undo does not rewind a custom policy's script state or the live view's last access

**Open, minor.** Undo restores every cache line (valid, dirty, tag, the
LRU timestamp and FIFO insert time) and the counters (**83**). Two things
are not in a step's record:
- A custom (Lua) replacement policy's own variables, if its script keeps
  any. After Undo the script still remembers the undone accesses. The
  built-in LRU and FIFO keep their state in the lines, so they are exact.
- `Cache::m_lastAccess`, the passive record the Cache tab's live view
  reads. It names the last access made, until the next one, even after
  that access was undone. It changes no counter or line.

---

## 165. FIXED: On a pipeline, a breakpoint after a flushing instruction pauses twice

**Fixed in Phase 1c** (`fix(breakpoints): a breakpoint after a flushing instruction pauses
once`). A pipeline still tests a breakpoint when its instruction is about to be fetched, but
not while an older `ebreak`, `ecall`, CSR instruction or `fence.i` is in ID to WB
(`RV5StageVM_Base::nextFetchWillBeRefetched()`). That instruction flushes every younger one
when it retires and refetches from its pc + 4, so the fetch would be discarded and made
again: only the refetch pauses, once, as on rvss. `TakeBreakpointHit()` takes this as
`willBeRefetched` and leaves the breakpoint armed for the refetch. A taken branch or a jump
is different: what it flushes is fetched again only when it is also the target (**168**).
Execution is unchanged: every example on every model gives the same cycles, exit and
registers as before the fix (290 `atlas-cli` runs). Tests: `BreakpointAfterFlush.*`
(`test/breakpoint_after_flush_test.cpp`,
all five models: after an `ecall`, a CSR instruction and `fence.i`, two after an `ecall`,
and after an `ebreak`), which paused twice on every pipeline before the fix. The two
`EbreakRuns` tests named below now expect the rvss pauses on every model. The text below is
the original finding.

**Was open, for a later phase.** The pipelines test breakpoints at **fetch**.
An instruction that flushes the younger stages (`ebreak`, `ecall`, a CSR
instruction, `fence.i`, a taken branch) discards instructions already
fetched, and they are fetched again. A breakpoint on one of those
discarded instructions pauses on the discarded fetch and again on the
refetch. rvss pauses once. Pinned by
`EbreakRuns.ABreakpointWhereTheEbreakLeftTheRunDoesNotPauseAgain` and
`EbreakRuns.ABreakpointElsewhereStillPausesToo` (model-aware). Fix idea:
pause when the instruction reaches ID (or retires), not at fetch.

---

## 166. FIXED: `cache_test_2.s` and `custom_policy_lfu_read_1000.s` never end

**Fixed in Phase 1c**, in the same commit as **134**. Both end with the exit call (`a7` = 10,
`ecall`) where they had `end: beq x0, x0, end`, and compute what they did before.
`cache_test_2.s` leaves the sequential sum, 523,776, in t3 and the strided sum, 32,256, in
t6 on rvss, h_nf and h_f. It takes 9,548 cycles on rvss and 22,280 on h_nf, now the longest
run of any example. `custom_policy_lfu_read_1000.s` loads 111, 222, 333, 111 and 222 into
t2 to t6 on every model but nh_nf. `CustomPolicyTest`, which steps it only until t6 is
loaded, is unchanged. A batch `atlas-cli` run of either now ends with `VM_EXIT` on every
model. The text below is the original finding.

**Was open, for Phase 1c (`fix/tests`).** Found in the Phase 1b re-check of
**56**: both examples end in an intended infinite loop, so a batch
`atlas-cli` run of them only stops at its timeout. Like
`cache_test_simple.asm` (**134**), they should end with an exit `ecall`,
or say in a comment that they loop on purpose.

---

## 167. FIXED: In the `atlas-cli` REPL, `run` never returns after a breakpoint

**Fixed in Phase 1b** (`fix(cli): the REPL returns to its prompt on a pause`). The REPL turns on
`ProcessorManager::setRunReturnsOnPause`: a pause (a breakpoint or an
`ebreak`) ends `Run()` instead of waiting for a resume, the REPL prints
`Paused at breakpoint (line N)` or `Paused at ebreak (line N)` and gives
the prompt back, and the next `run` goes on from there. The REPL no
longer goes on past an `ebreak`; batch mode still does, having no prompt.
The window is unchanged (the setting is off there). Tests, all five
processors: `CliSmoke.TheReplPausesOnABreakpointAndRunGoesOn` (hung
before the fix) and `CliSmoke.TheReplPausesOnAnEbreakAndRunGoesOn`
(failed before: the REPL went on past it). The text below is the
original finding.

**Was open, found in Phase 1b.** The REPL's `run` calls
`ProcessorManager::run()` on the REPL's own thread. At a breakpoint the
run pauses and waits to be resumed, but nothing can resume it: the REPL
is blocked inside `run`. Measured on `fix/runtime`, rvss: `load`,
`add_breakpoint 2`, `run` prints `paused at breakpoint, PC=0x4` and then
hangs until killed. An `ebreak` does not hang, because the CLI goes on
past it (`ContinuePastEbreaks`). Fix idea: print the breakpoint and return
to the prompt, so that `run` or `step` continues from there.

---

## 168. On a pipeline, a breakpoint behind a taken branch or a jump pauses on an instruction that never runs

**Open, recorded in Phase 1c (`fix/tests`); the pause now says so.** A pipeline tests a
breakpoint when its instruction is about to be fetched. Behind a taken branch or a jump,
that instruction is fetched, then flushed, and unless it is also the target it never runs.
rvss never reaches it, so it does not pause there. At the fetch a pipeline cannot always
know: a branch in IF/ID or ID/EX is resolved only in MEM. Measured in Phase
1c: a breakpoint on the instruction after `beq x0, x0, T` or `jal x0, T` pauses once on
every pipeline, with that instruction never run, and never on rvss.

Since Phase 1c the window's run status and the `atlas-cli` REPL say so for such a pause:
`Paused at line N (fetched; may be flushed by the branch)`, or `... by the jump`
(`ProcessorBase::NextFetchRisk()`, `ProcessorManager::breakpointPauseStatus()`). It says
"may": a branch not yet resolved may not be taken. Any other breakpoint pause reads as
before.

Until the PR #3 review the pause also said "may be flushed" on a branch or jump target,
which runs. Measured at `47e08ae`: a breakpoint on the target of a `jal x0, T` that skips
one line, or of a taken `beq` that skips two, paused once on every pipeline, said the line
may be flushed, and the line then ran. That pause came before the step that takes the
branch or jump. That step redirects the PC and fetches nothing, and the PC was the target.
Now the run does not test a breakpoint before such a step
(`RV5StageVM_Base::fetchRedirectsNextStep()`): a target pauses at its own fetch, and a
line skipped before it is fetched no longer pauses at all, as on rvss. At `47e08ae` a
breakpoint two lines behind a jump, or three behind a taken branch, paused once, and one
three lines past a loop's backward branch paused on every pass. `NextFetchRisk()` also
follows targets: a branch or jump whose target lies past it and no further than the PC
goes on to the PC whether it is taken or not, so that pause reads as any other. A `jalr`'s
target needs a register, so a line fetched behind a `jalr` is always said to be risky. A
breakpoint on the line after a `call` pauses twice on a pipeline: when that line is
fetched behind the call, where it says it may be flushed, and when the function returns
to it, where it reads as any other. Tests: `BreakpointAfterFlush.*` (all five models:
behind a taken branch, two behind it, behind a jump; no pause two behind a jump or three
behind a taken branch; one plain pause on the target of a jump and of a taken branch),
`GuiRunSmoke.ABreakpointBehindATakenBranchSaysItMayBeFlushed`,
`CliSmoke.TheReplSaysABreakpointBehindAJumpMayBeFlushed` and
`CliSmoke.TheReplPausesOnceAtAJumpTarget`.

Corrected in the PR #3 review: this entry said that, unlike **165**, nothing fetches such an
instruction again. That is wrong when the instruction is also the target. A taken branch
that skips one line is still in EX when its target is first fetched, as the line after the
skipped one; the branch flushes that fetch, and the target is fetched again. Measured at
`47e08ae`, every pipeline paused on both fetches, first saying the line may be flushed, then
as any other; so did a breakpoint on the line after that target, and one on the line after
a `jal` to the next line. rvss paused once. The fix above removed these double pauses: the
step that takes the branch or jump is not checked, so nothing re-arms the breakpoint between
its first pause and the refetch. One case is left. A taken branch to the very next line is
in ID when that line is first fetched, and the run moves past the line, an ordinary step
that re-arms the breakpoint, before the branch is resolved: a pipeline still pauses on both
fetches there, both times as any other breakpoint. Tests:
`BreakpointAfterFlush.AFetchedTargetOneLinePastATakenBranchPausesOnce`,
`.TheLineAfterThatTargetPausesOnce` and `.AJumpToTheNextLinePausesOnce` (all five models;
each paused twice on every pipeline at `47e08ae`), and
`.ABranchToTheNextLinePausesTwiceOnAPipeline`, which pins the case left. Fix idea: test a
breakpoint when its instruction reaches ID or retires, not when it is fetched.

---

## 169. A test process can leave its settings sandbox behind in the temporary directory

**Open, minor; found in Phase 1c (`fix/tests`).** `test/test_main.cpp` gives each test
process a sandbox, `atlas-test-XXXXXX` in the system temporary directory, and removes it
when `main()` returns. `ThemeCatalogue.ThemesAreListedDarkThenLightByName` leaves it
behind, holding only `config/Atlas/Atlas.conf` with `[theme] id=zed-theme`: one directory
per suite run. `ThemeManager::installTheme()` saves each theme it installs through
`AppSettings`, a static singleton holding a `QSettings`. The test never returns to the
event loop, so the last save (`zed-theme`, the last theme file by name) is still pending
when `main()` returns. `QSettings` writes pending changes when it is destroyed, at static
destruction, after the sandbox is gone, so it makes the directory again. This predates
Phase 1c: the sandboxes of earlier runs, then named `atlas-test-config-XXXXXX`, hold the
same file. A test process that is killed or crashes also leaves its sandbox, with the
seeded `Atlas.conf` in it, as nothing runs to remove it. No test reads a sandbox it did
not make, so runs are not affected. Fix idea: flush `AppSettings` (a `sync()`) in
`test_main` before the sandbox goes.

---

## 170. FIXED: In the window, a breakpoint after a multi-line custom pseudo-instruction pauses on an earlier instruction

**Fixed in the PR #3 review** (`fix(breakpoints): a breakpoint after a multi-line
pseudo-instruction pauses on its own line`). The window assembles the expanded text:
`MainWindow::tryParseAndLoadProgram()` expands the custom pseudo-instructions
(`customPseudoManager::expandPseudoInstruction()`) and assembles the result, so the line
numbers in the `AssembledProgram` are expanded lines. So are the lines
`ProcessorBase::SetBreakpoints()` looks up in `line_number_instruction_number_mapping`. The
window handed the VM the Input pane's source lines. A pseudo-instruction that expands to n
lines moved every breakpoint after it n - 1 instructions earlier: with a two-line
pseudo-instruction on line 2, a breakpoint on line 3 paused before the pseudo-instruction's
second line, on all five models. Since the fix to **8** a use written with ", " expands, so
a common spelling reached it. The window now hands the VM
`EditorTab::breakpointsForExpandedView()`: each breakpoint's first expanded line, where the
Expanded pane puts its dot (`docs/design/editor_shortcuts.md`). `atlas-cli` does not expand
custom pseudo-instructions, so the REPL was not affected. Test:
`GuiRunSmoke.ABreakpointAfterAMultiLinePseudoInstructionPausesOnItsOwnLine` (all five
models), which paused before expanded line 3 before the fix. The line numbers the window
shows for a pause are still expanded lines (**171**).

---

## 171. FIXED: In the window, a pause, a stage highlight and a run error name expanded lines

**Fixed in Phase 2 (`chore/phase2`).** `MainWindow::tryParseAndLoadProgram()` hands
`ProcessorManager::loadProgram()` the expansion map with the program, and the manager maps
each expanded line back through `writtenLine()`: `lineOfPc()` (behind `Paused at ebreak
(line N)` and `Paused at line N (fetched; ...)`), `resolveCurrentSourceLine()` (a run
error's line, now through `lineOfPc()`), and the cursor line's stage selection
(`refreshSelectedStages()`, which compared the cursor's written line with expanded lines).
`EditorTab::highlightLines()` puts the stage labels on the Input pane at
`mappedOriginalLine()` and leaves the Expanded pane's as they are. `atlas-cli` does not
expand, so its map is empty and its lines are unchanged. Tests, on all five models where
they apply: `GuiRunSmoke.APauseAfterAMultiLinePseudoInstructionMarksTheLineYouWrote`,
`...AnEbreakAfterAMultiLinePseudoInstructionNamesTheLineYouWrote` and
`...TheCursorOnALineAfterAMultiLinePseudoInstructionSelectsItsStage`; each named expanded
line 4 (or selected ID) before the fix. A run error has no test of its own: its line comes
from `lineOfPc()`, which the ebreak test covers, and its PC is the wrong one anyway
(**177**). The text below is the original finding.

**Open, found in the PR #3 review.** The window's line numbers for a loaded program come
from `AssembledProgram::instruction_number_line_number_mapping`, which is built from the
expanded text (**170**), and nothing maps them back to the lines the user wrote.
`ProcessorManager::updateEditorHighlight()` gives each stage's line, and
`EditorTab::highlightLines()` puts it on the Input pane unchanged (and on the Expanded pane,
where it is right). `ProcessorManager::lineOfPc()`, behind `Paused at ebreak (line N)` and
`Paused at line N (fetched; may be flushed by ...)`, and
`ProcessorManager::resolveCurrentSourceLine()`, behind the line a run error marks, read the
same mapping. After a custom pseudo-instruction that expands to n lines, each names a line
n - 1 further down the Input pane than the one it means. With no multi-line
pseudo-instruction the two numberings agree. The diagnostics already map back
(`EditorTab::mappedOriginalLine()`). Fix idea: map these lines with `mappedOriginalLine()`
before they reach the Input pane or the status.

---

## 172. A custom pseudo-instruction after a label or before a comment on its line is not expanded

**Open, found in the PR #3 review.** `customPseudoManager::expandPseudoInstruction()` reads
each line as raw text: the first whitespace-separated token is the instruction's name and
every other token an argument. A label in front of the use is taken as the name, so the line
is not recognised. A comment after the use adds its words to the arguments, so they do not
number right and the line is left as written. The assembler then reports the
pseudo-instruction itself. The lexer ends a line at `#` or `;` (`lexer.cpp:429`) and reads
`name:` as a label; the expander does neither. Measured with `two r1, r2` defined as
`addi r1, x0, 1` / `addi r2, x0, 2`, by assembling what the expander returned:

| Line | Expanded to | Assembler |
|---|---|---|
| `two t0, t3` | the two `addi` lines | assembles |
| `two t0, t3 # note`, `two t0, t3# note`, `two t0, t3 ; note` | unchanged | `Unexpected token: two` |
| `loop: two t0, t3`, `loop:two t0, t3` | unchanged | `Unexpected token: two` |
| `two t0,t3#note`, `two t0,t3;note` | `addi t0, x0, 1` / `addi t3#note, x0, 2` | `Invalid syntax` on the second line |
| `# two t0, t3` | unchanged | assembles (a comment) |

The expander runs in the window (`MainWindow::tryParseAndLoadProgram()`), the Expanded pane
(`EditorTab`), the language service and the scheduler's reorder gate. `atlas-cli` does not
expand custom pseudo-instructions. Fix idea: take a leading `label:` and a trailing comment
off the line before matching, and put them back around the expansion (the label on its
first line).

---

## 173. A test that runs a program on its own thread can hang the whole suite

**Open, found in the PR #3 review.** `RunThread` (`test/run_pause_support.h`), which
`ebreak_test.cpp` and `breakpoint_after_flush_test.cpp` use, runs `Run()` on a thread of its
own, and its destructor joins that thread without stopping the run. When a test finds that
the run did not finish in time (`finishesWithin()` is false), the scope it leaves waits in
the destructor for a run that may never end, and the failure is never reported. Nothing
limits a test's time: `gtest_discover_tests` sets no `TIMEOUT`, the project does not
`include(CTest)` (whose `DART_TESTING_TIMEOUT` defaults to 1500 s), and neither
`scripts/test.sh` nor the presets pass `--timeout`. So the test process, and the ctest run
with it, hangs. Measured in the PR #3 review with a scratch test (not committed) that ran
`loop: jal x0, loop` on rvss: `finishesWithin(200ms)` was false, the destructor never
returned, and `timeout 20` killed the process after 20 s. The `RunThread` in
`state_race_test.cpp` stops the run first (`ProcessorManager::stop()`) and does not hang.
Fix idea: call `RequestStop()` in `~RunThread()` when the run has not finished, as
`state_race_test.cpp` does, and give the tests a `TIMEOUT`, so that a hang fails one test.

---

## 174. On Windows, the tests' state and temporary directories can be misnamed

**Open, found in the PR #3 review; not measured (no Windows build here).** Since **150**,
`test/test_main.cpp` gives each test process its own state root and temporary directory,
inside its settings sandbox under the system temporary directory. It passes them on as UTF-8
bytes: `globals::setStateRoot(stateRoot.toStdString())`, and on Windows
`qputenv("TMP"/"TEMP", tempDir.toUtf8())`. On Windows a `std::filesystem::path` made from a
narrow string, and the narrow environment, use the ANSI code page. So when the temporary
directory's path has a character outside ASCII (for example in the user name), the tests can
fail to make `vm_state/`, or write outside the sandbox. `test/test_isolation_test.cpp` reads
the sandbox back the same way (`qgetenv(...).toStdString()`). The application is not
affected: its state root is `std::filesystem::current_path()` (`globals.cpp`). On Linux and
macOS the bytes are read as UTF-8 and the paths are right. Fix idea: make the path from
UTF-16 (`std::filesystem::path(stateRoot.toStdU16String())`), and on Windows set `TMP` and
`TEMP` through the wide environment (`_wputenv_s`).

---

## 175. In the window, a breakpoint below the last instruction pauses at the first instruction

**Open, found in the PR #3 review.** The assembler maps each line up to the last
instruction to one: a comment, a blank line or a label maps to the next instruction, and a
breakpoint there pauses on it. A line after the last instruction, such as a trailing comment
or blank line, is not in `line_number_instruction_number_mapping`.
`ProcessorBase::SetBreakpoints()`, which the window uses, sends such a line to instruction 0
("as operator[] gave"), so the run pauses at the program's first instruction. The window lets
a breakpoint be set on any line of the text (`Editor::toggleBreakpointAtLine()`); `atlas-cli`
refuses such a line (`ProcessorBase::AddBreakpoint()`: "Invalid line number"). Measured in
the PR #3 review with a scratch test (not committed) on `addi x5, x0, 7` / `addi x6, x0, 9`
/ `# c` / a blank line / `next:` / `addi x7, x0, 11` / `# end`: the map is 1→0, 2→1, 3→2,
4→2, 5→2, 6→2, with nothing for line 7. A breakpoint on line 7 paused once on all five
models, before any instruction retired and with x5 still 0. Fix idea: leave such a line out
of the VM's list, as `AddBreakpoint()` does, rather than give it an address.

---

## 176. In the window, a Run clears the mark its run error left

**Open, found while fixing 171.** A run error reaches the window as `runErrorSignal`, whose
handler calls `runFinishedSlot()` (which clears the editor's highlights) and then
`EditorTab::showRuntimeError()`, which marks the line "Runtime Error". On a Run the error
is thrown on the worker thread: `ProcessorManager::run()` catches it and emits
`runErrorSignal`, then `runSlotEpoch()` emits `runFinishedSignal` (`processor_manager.cpp`,
after `run()` returns). Both are queued to the window in that order, so the second
`runFinishedSlot()` clears the mark the first handler made. The message box still shows the
error; the line is not marked. A Step that faults keeps the mark: `step()` runs on the UI
thread and emits no `runFinishedSignal`. Fix idea: do not clear highlights in the
`runFinishedSlot()` that follows a run error, or mark the line after the run has finished.

---

## 177. A run error names the line after the faulting instruction

**Open, found while fixing 171.** `ProcessorManager::resolveCurrentSourceLine()` names the
line of the processor's PC when the error was thrown. On the single-cycle processor
`RVSSProcessor::Fetch()` has already moved the PC on, so a load or store that faults names
the next instruction's line, and none when it is the program's last instruction (the mark
is then left out: `showRuntimeError()` ignores a line of -1). Seen with
`li t4, -8` / `ld t1, 0(t4)` as the last two lines, stepped on rvss: the error box came up
and no line was marked. On a
pipeline the PC is the fetch PC, several instructions past the one in MEM. Fix idea: have
the processor record the PC of the instruction that threw (as `NoteEbreakRetired()` does for
an ebreak) and name its line.

---

## 178. FIXED (Phase 2): The timing grid wrote loads and stores in a form the assembler rejects

**Fixed in Phase 2 (`chore/phase2`).** The timing grid's row labels, the trace JSON's
`"disassembly"` (`traceDisassembly()`, `trace_json.cpp`) and the editor's Disassembly view
(`DumpDisasssembly()`, `utils.cpp`) print the assembler's intermediate code with `ICUnit`'s
`operator<<` (`code_generator.h`). It wrote the fields in storage order: rd, rs1, rs2, imm.
A store came out base register first, `sw x2, 0(x1)` as `sw x1, x2, 0`, and a load as
`lw x3, x1, 0`, as did `jalr` and the FP loads and stores. The assembler accepts none of
these, and the datapath's stage labels (`instruction_set::disassemble()`) already showed
`sw x2, 0(x1)`, so one instruction read two ways in the same window. `operator<<` now lives
in `code_generator.cpp`. An instruction whose first syntax in `instruction_syntax_map` is
`reg, imm(base)` prints that way; every other form is unchanged. Tests:
`test/load_store_disassembly_test.cpp` (`LoadStoreDisassembly.*`), which also checks the
text against `disassemble()` for each load, store and `jalr`.

---

## 179. FIXED (fix/flaky-timing-grid): Timing grid tests waited a fixed time for a deferred refresh

**Fixed on `fix/flaky-timing-grid`.** CI on main failed once in 4,785 tests:
`TimingGridWholeRun.IncrementalMatchesAFromScratchBuild`, "span 0..0 vs 1..1, step at
cycle 1" (run 51073253022). The same tree had passed on PR #4. A Step, Undo or Redo runs
on the UI thread and changes the trace at once, but the timing panel's grid follows two
event-loop turns later: `processorStateChangedSignal` reaches
`TimingGridPanel::scheduleRefresh` queued, and that posts `refresh()` with
`QTimer::singleShot(0)` so a Run's many cycles cost one update. The test stepped, waited
a fixed `spin(5)` and compared the grid with one built from the trace. On a busy machine
one `processEvents()` pass can take all 5 ms with only the first turn done, and the grid
is one cycle behind. Reproduced locally with the test run 200 times while the rest of the
suite looped at `ctest -j 16` (24 hardware threads): 3 failures, two "span 0..0 vs 1..1"
at cycle 1 and one "span 1..21 vs 1..20" after an Undo.

The production design (a coalesced, deferred refresh) is intended; the tests were wrong.
`test/timing_grid_test_support.h` adds `waitForGrid()`, which runs the event loop until
the grid spans exactly the cycles the trace holds (on a single-cycle processor, until the
grid is hidden and empty), and every timing grid test that read the grid, the explanation
or the selection after a fixed wait now waits on that condition instead:
`IncrementalMatchesAFromScratchBuild`, `RowsAreInFetchOrderForManyRunLengths` and
`runToEnd()` in `timing_grid_whole_run_test.cpp`; `runToEnd()`, the Undo-trims-the-drawing
test and the three `TimingGridExplainReset` tests in `timing_grid_gui_test.cpp`. The waits
that remain there read state that is updated synchronously (`currentCycle()`, the
Profiler's type table, the panel after `jumpFinished`, which follows a synchronous
`refresh()`).

**The same pattern elsewhere.**
- `cache_tab_gui_test.cpp` and the shared `cache_window_harness.h` (used by
  `cache_lab_expected_test.cpp`, `cache_lab_record_test.cpp` and
  `cache_miss_causes_test.cpp`) ended `runSource()` with a fixed `spin(50)`,
  "the queued stats update". Fixed: `runSource()` now waits until every
  level's panel shows its cache's hit, miss, eviction and write-back counts
  (`test/cache_stats_test_support.h`), and `CacheTabStatsWait` checks that the
  condition turns false for a panel that lags. A first reading of this wait
  blamed the cache tab's queued `resyncLiveView`; that was wrong for these
  tests, which read the stats fields and the observer's `state().causes`
  (updated on every access), never the resynced live view. The race could not be
  reproduced: with the wait removed altogether, 150 runs of the 8 `CacheTabHitRate`
  and `CacheTabEvictions` tests under `ctest -j 16` load (1,200 executions) all
  passed, so the stats events are normally in before the run looks finished. The
  wait is still a fixed time standing in for a condition, so it is gone.
- **Still open:** `test/stage_highlight_test.cpp:439`, `spin(250)` for the
  circuit's 100 ms wire off-timer. It fails only if one `processEvents()` pass
  stalls through the 150 ms margin.

Checked and safe: the `spin()` calls in `gui_run_smoke_test.cpp` (after
"Resume" the worker has emitted nothing since the pause signal; Step, Undo and
Redo update registers and status synchronously), `reset_race_test.cpp` (the
spins provoke the race; the assertions hold however far the worker got),
`state_race_test.cpp` (a 100 s step delay; a step that is allowed either side of
the pause), `cache_lab_record_test.cpp`'s `spinWindow(100)` (lets a deliberately
slow run get going before Stop; a slower machine makes the run less complete,
which is what the test asserts), and the counted `settle()` loops.

---

## 180. FIXED (fix/flaky-timing-grid): Two cache-miss tests ran dozens of simulations in one process

**Fixed on `fix/flaky-timing-grid`.** On both attempts of CI on PR #5,
`CacheMissCauses.TheSplitMatchesThePythonModel` (63 simulations) and
`OnEveryPinnedLabRowTheCausesAddUpToTheMisses` (28 windows) hit the 300 s
per-test limit. They did not hang: each did all its work in one process, 11 s and
37 s here, 58 s and 112 s on PR #4's CI run, 165 s and 177 s on main's, and over
300 s on PR #5's, where tests 50 to 149 ran about 2.2 times slower than on main's
run for a reason I could not pin down. Each is now a parameterized test, one test
per case (`Python3C/CacheMissCausesPythonModel.*` and
`PinnedLab/CacheMissCausesPinnedRow.*`, 91 tests), named in ctest like the
lab-expected test names the same rows. The cases and checks are unchanged; the
300 s limit is unchanged.

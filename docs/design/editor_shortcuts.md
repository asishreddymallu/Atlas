# Editor keys — Tier 1

What the Editor tab's **Input** pane does with each key, whether Qt already
did it or this work added it, and the test that pins it.

The Output (disassembly) pane is read-only and is a different class
(`DisassemblyEditor`), so none of the implemented keys reaches it at all.
`EditorOutputPane.NoTextChangingKeyReachesIt` sends fifteen of them at it and
checks the text is untouched, and that Ctrl+A and Ctrl+C still work there.

The **Expanded** view is the same class as the Input pane but is set
read-only, so it gets the caret-moving keys and refuses the rest. That is one
guard, not two: every text-changing command checks `isReadOnly()` first
(`EditorKeysReadOnly.AReadOnlyPaneRefusesEveryTextChangingKey`).

## Where the code lives

| | |
|---|---|
| The transformations | `src/ui/editor_tab/editor_commands.h` / `.cpp` — pure functions of document text and a selection, returning one `Edit` (range to replace, replacement, new anchor, new position). No widget, no cursor, no clipboard |
| The keys | `Editor::handleEditingKey()` in `src/ui/editor_tab/main_editor.cpp` |
| Applying an `Edit` | `Editor::applyEdit()` — one `beginEditBlock`/`endEditBlock`, replacing only the named range, so one Ctrl+Z undoes one command |
| The indent unit | `Atlas::editorTabWidth` in `src/ui/common/atlas_editor.h` — the 4 that sets the tab stop distance and that one outdent removes from a space-indented line |

**No QAction and no QShortcut was added.** The window owns exactly seven key
sequences and `EditorShortcutSet.NothingNewBecameAnApplicationShortcut`
asserts that, plus zero `QShortcut` objects, plus that none of the nine new
sequences is owned by an action. Handling the keys in the widget is what
keeps that true. No `ShortcutOverride` handling is needed either: none of
F5, F6, F9, F10, Ctrl+O, Ctrl+S or Ctrl+Shift+M collides with any key below.

## Implemented

| Key | Behaviour | Test |
|---|---|---|
| `Home` / `Shift+Home` | To the first non-whitespace character; from there, or from inside the indentation, to column 0. Shift extends | `EditorCommandsSmartHome.*` |
| `Ctrl+C` (no selection) | Copies the whole line including its newline; the last line gets one added. Marked on the clipboard as a line copy | `EditorKeysClipboard.CopyAndCutWithNoSelectionTakeTheWholeLine` |
| `Ctrl+X` (no selection) | The same, and removes the line | same |
| `Ctrl+V` (no selection, line-copy clipboard) | Pastes the line **above** the caret's line; the caret stays on its own line. Any other clipboard pastes normally | `EditorKeysClipboard.PasteOfALineCopyGoesAboveAndLeavesTheCaretAlone` |
| `Alt+Up` / `Alt+Down` | Moves the touched lines one line, carrying the selection. Nothing at the first or last line | `EditorCommandsMoveLines.*` |
| `Shift+Alt+Up` / `Shift+Alt+Down` | Copies the touched lines above or below. Down moves the selection onto the new copy; up leaves it on the same line numbers | `EditorCommandsDuplicateLines.*` |
| `Ctrl+Shift+K` | Deletes the touched lines; the caret goes to the same column on the line below, clamped. On the last line, to the end of the one above | `EditorCommandsDeleteLines.*` |
| `Ctrl+Enter` / `Ctrl+Shift+Enter` | An empty line below / above, carrying the current line's indentation, caret at the end of it. `Key_Return` and `Key_Enter` both | `EditorCommandsInsertLine.*` |
| `Ctrl+L` | Selects the line including its newline; again, one line more | `EditorCommandsSelectLine.*` |
| `Enter` | Auto-indent: the new line copies the current line's leading whitespace, capped at the caret's column so pressing Enter inside the indentation does not deepen it. No extra indent after a label | `EditorCommandsNewline.*` |
| `Tab` (selection spanning lines) | Indents every touched line by one unit | `EditorCommandsIndent.*` |
| `Shift+Tab` (`Key_Backtab`) | Outdents the current line, or every touched line, by a tab or up to four spaces | `EditorCommandsOutdent.*` |
| `Ctrl+]` / `Ctrl+[` | Indent / outdent regardless of the selection | same two |
| `Ctrl+/` | Toggles comments — see **The two comment characters** below. Blank lines skipped; uncommented if **every** non-blank touched line already starts with `#`, otherwise `# ` goes in at the column of the least-indented non-blank line | `EditorCommandsToggleComment.*` |

**`Tab` with no selection, or with one inside a single line, is unchanged** —
it inserts a tab character, as it always has.
`EditorKeysWiring.TabWithNoSelectionStillInsertsATab` pins that.

## Qt native — pinned, not re-implemented

All in `EditorNativeKeys.*`.

| Key | |
|---|---|
| `Ctrl+Z`, `Ctrl+Y`, `Ctrl+Shift+Z` | undo, redo, redo. All three already worked; nothing was added |
| `Ctrl+A`, `Ctrl+C`, `Ctrl+X`, `Ctrl+V` | with a selection, the ordinary commands |
| `End`, `Ctrl+Home`, `Ctrl+End` | |
| `Ctrl+Left` / `Ctrl+Right`, with and without `Shift` | by word |
| `Ctrl+Backspace` / `Ctrl+Delete` | delete word |
| `Shift`+arrows, `PageUp`, `PageDown` | |

`Home` is **not** in this list. Qt's plain Home goes straight to column 0;
Smart Home replaces it.

## One existing behaviour moved

The completion popup guard in `Editor::keyPressEvent` ignored Enter, Escape,
Tab and Backtab by key, whatever the modifiers were, so `Ctrl+Enter` and
`Ctrl+Shift+Enter` went nowhere whenever a completion happened to be
showing. It now guards only the unmodified keys, which are the ones the
popup uses. `atlas_test` links no instruction resources and so cannot open a
popup — the in-tree case skips and says so, and the check runs in the
out-of-tree `editorrecon` harness, which links them: with a popup open,
Ctrl+Enter inserts a line and a bare Enter still goes to the completer.

## Breakpoints

A breakpoint belongs to a line, and it follows that line. Each one carries a
`QTextCursor` selecting its whole line and the newline after it, which Qt
maintains through ordinary edits; the line commands apply as a single
replacement, inside which anchors collapse, so those remap through the
`EditorCommands::LineMap` each command returns. See
`docs/audit/known_issues.md` issue 18.

| Key / edit | What happens to a breakpoint | Test |
|---|---|---|
| typing inside a line | unchanged | `BreakpointKeysOrdinaryEdits.EnterBackspaceDeleteAndPaste` |
| `Enter` at column 0 | the line moves down with it | same |
| `Enter` mid-line or at the end | stays on the first part | same |
| `Backspace` / `Delete` joining two lines | the joined line keeps exactly one | same |
| deleting a multi-line selection | wholly removed lines lose theirs, a partly kept line keeps its own | same |
| pasting multi-line text | lines below move down | `BreakpointKeysOrdinaryEdits.PastingMultipleLinesShiftsWhatIsBelow` |
| `Alt+Up` / `Alt+Down` | the block and the line it jumped over swap, each carrying its own | `BreakpointKeysLineCommands.EveryCommandCarriesTheBreakpointsItShould` |
| `Shift+Alt+Up` / `Shift+Alt+Down` | the original keeps it, the copy gets none | same |
| `Ctrl+Shift+K` | removed with the line; the rest move up | same |
| `Ctrl+Enter` / `Ctrl+Shift+Enter` | lines shift; insert-above carries the current line down | same |
| `Ctrl+/`, `Tab`, `Shift+Tab`, `Ctrl+]`, `Ctrl+[` | unchanged | same |
| `Ctrl+X` on a whole line | removed with the line | `BreakpointKeysLineClipboard.CutRemovesItAndAPasteAboveShiftsLinesDown` |
| `Ctrl+V` of a line copy | lines below move down | same |
| `Ctrl+Z` / `Ctrl+Y` | left in range; one removed with its line does not come back | `BreakpointKeysUndo.UndoAndRedoLeaveBreakpointsInRange` |
| any key in a read-only pane | neither gained nor lost | `BreakpointKeysReadOnly.AReadOnlyPaneNeitherGainsNorLosesThem` |
| **File > Open** | all cleared — a breakpoint is a line number in the file that was open | `OpenClearsBreakpoints.OpeningAFileDropsThem` |
| setting the document text directly (`setPlainText`, `setRawText`) | the numbers are left exactly as they were | `BreakpointKeysDocumentSwap.LoadingAFileLeavesTheNumbersWhereTheyWere`, `OpenClearsBreakpoints.SetPlainTextOnItsOwnStillLeavesThemAlone` |

Cancelling the Open dialog clears nothing, because the clear sits inside the
`!filename.isEmpty()` branch of the handler. That is a structural guarantee,
not a tested one: `QFileDialog::getOpenFileName` is static and modal, so no
test can drive the cancel.
`OpenClearsBreakpoints.CancellingTheDialogClearsNothing` **documents the
contract and is not a guard** — no mutation of the implementation can make
it fail, and it is not counted as one anywhere. Cancel is covered by that
structure plus a manual check.

### In the Expanded pane

The Expanded pane shows the source with custom pseudo-instructions expanded,
so its line numbers are not the Input pane's.
`EditorTab::breakpointsForExpandedView()` reads the existing
expanded-line → original-line mapping the other way.

| Case | Where the dot goes | Test |
|---|---|---|
| a pseudo-instruction expanding to several lines | the **first** expanded line, once | `ExpandedBreakpoints.APseudoInstructionExpandingToSeveralLinesGetsOneDotOnTheFirst` |
| several expanded lines from one source line | still only the first | `ExpandedBreakpoints.OnlyTheFirstExpandedLineIsTakenEvenWhenSeveralMatch` |
| a source line that produces no expanded line (a comment, a blank) | no dot — there is nowhere to put it | `ExpandedBreakpoints.ABreakpointOnALineThatProducesNoExpandedLineGetsNoDot` |
| no pseudo-instructions, so nothing expands | the same line numbers as the Input pane | `ExpandedBreakpoints.WithNoMappingRecordedTheTwoPanesAgreeLineForLine`, `ExpandedBreakpoints.ShowingTheExpandedViewPutsTheDotsThereAndChangesNothingElse` |

The pane stays interaction-disabled, and the gutter still toggles on the
Input pane only. `MainWindow` hands the VM these same expanded lines, as the
assembler numbers the expanded text: a breakpoint after a pseudo-instruction
that expands to several lines pauses on its own line's instruction
(known_issues 170, `GuiRunSmoke.ABreakpointAfterAMultiLinePseudoInstructionPausesOnItsOwnLine`).

Invariants, asserted after each of 200 random keys from a fixed seed in
`BreakpointKeysInvariants.TwoHundredRandomKeysKeepThemLegal`: never below
line 1, never past the end, never duplicated, and the count never grows.

The pure maps have their own table in `BreakpointMap*`, driven straight off
`EditorCommands::LineMap::mapped()`.

## Find, Replace and Go to line (Tier 2A)

The search itself is `src/ui/editor_tab/find_engine.{h,cpp}` — pure, text in
and offsets out, with its own table in `test/find_engine_test.cpp`. The bar
is `find_bar.{h,cpp}`, the go-to-line overlay is `goto_line_bar.{h,cpp}`,
and `Editor` wires them up. Both overlays are children of the editor's
**viewport**, in no layout, so the viewport is the same size open or closed.

Still no `QAction` and no `QShortcut`: the application owns exactly seven key
sequences and `FindShortcutSet.StillExactlySevenApplicationKeySequences`
asserts it.

| Key | Behaviour | Test |
|---|---|---|
| `Ctrl+F` | Opens the bar and focuses the field, selecting what is in it. Prefills from a selection, but never a multi-line one | `FindKeys.CtrlFOpensAndPrefillsFromASingleLineSelectionOnly` |
| `Enter` (find field) / `F3` | Next match, wrapping | `FindKeys.EnterAndF3WalkForwardAndBackwardAndWrap` |
| `Shift+Enter` / `Shift+F3` | Previous match, wrapping | same |
| `F3` with the bar closed | Opens it and goes to the next match for the last term; with no term, just opens | `FindKeys.F3WithTheBarClosedOpensItAndGoesOn` |
| `Esc` | Closes, returns focus to the editor, leaves the current match selected. In the editor it closes the bar too | `FindKeys.EscClosesLeavesTheMatchSelectedAndReturnsFocus` |
| `Alt+C` / `Alt+W` / `Alt+R` | Match case / whole word / regex, **while focus is in the bar** | `FindKeys.AltCWRToggleTheOptionsFromInsideTheBar` |
| `Ctrl+H` | Opens with the replace row, focus in the find field | `ReplaceKeys.CtrlHOpensTheReplaceRowWithFocusInTheFindField` |
| `Enter` (replace field) | Replace this match, then move on | `ReplaceOne.ReplacesTheCurrentMatchInOneUndoStepAndMovesOn` |
| `Ctrl+Alt+Enter` | Replace All, in one undo step | `ReplaceAll.IsExactlyOneUndoStepAndSaysHowMany` |
| `Ctrl+G` | Go to line. `12` or `12:5`; past the end goes to the last line | `GotoLine.AcceptsALineAndALineColonColumn`, `GotoLine.PastTheEndGoesToTheLastLineAndRubbishDoesNothing` |

`Alt+C`, `Alt+W` and `Alt+R` are handled **in the bar**, not in the editor,
because in the editor `Alt`+letter types that letter — measured on a bare
`AtlasEditor` — and that behaviour is not this feature's to change.

### Behaviours worth stating

- **Finding never touches the undo stack.** Ten next/previous round trips
  and two re-searches leave `document()->revision()`, `isUndoAvailable()`
  and `isRedoAvailable()` exactly as they were
  (`FindIncremental.NoAmountOfFindingTouchesTheUndoStack`). The same for go
  to line (`GotoLine.NeverTouchesTheUndoStack`).
- **Incremental search runs from where the caret was when the bar opened**,
  not from the previous match, so the selection does not crawl forward as
  the pattern grows (`FindIncremental.TypingSelectsTheFirstMatchFromWhereTheBarWasOpened`).
- **Highlights compose, they do not replace.** They are a third list in
  `AtlasEditor::refreshExtraSelections()`, under the diagnostics, so a
  squiggle is never masked and survives the bar closing
  (`FindHighlights.DiagnosticsSurviveDuringAndAfterASearch`). The execution
  highlight is painted in `Editor::paintEvent`, not an extra selection, so
  it composes without any help.
- **Only matches on screen get a selection**; the count is the whole
  document. 2000 matches hand Qt fewer than 200 formats and still read
  "1 of 2000" (`FindHighlights.OnlyVisibleMatchesGetASelectionButTheCountIsTheWholeDocument`).
- **Replace All is one undo step**, applied back to front so an earlier
  offset is never invalidated. `^` → `# ` comments every line, blank lines
  included (`ReplaceAll.CaretReplaceCommentsEveryLineAndTerminates`).
- **Replace is refused in a read-only pane** by the editor, not just by
  greyed buttons (`ReplaceReadOnly.AReadOnlyPaneRefusesToReplace`).
- **Only one overlay is open at a time**, in both directions
  (`GotoLine.EscClosesAndOnlyOneOverlayIsOpenAtATime`).
- **Breakpoints and a replacement that changes the line count**: a line a
  replacement splits keeps its breakpoint on the **last** of the lines that
  come out of it; lines below shift by the change in count; a breakpoint
  whose line is swallowed by a multi-line removal is dropped. This comes
  from the anchors, not a `LineMap` — Replace All is not an
  `EditorCommands` edit (`ReplaceBreakpoints.TheRuleWhenAReplacementChangesTheNumberOfLines`).
- **Esc with the completion popup open** goes to the popup, not the bar.
  `atlas_test` links no `.qrc` and cannot open a popup, so that one is
  measured in the out-of-tree `findshots` harness.
- **Replace, Replace All and Next act on the current text**, not on the last
  search. The highlights are recomputed on a 150 ms debounce, which is right
  for repainting and wrong for acting: an edit followed immediately by any
  of the three would otherwise use offsets from before it. A dirty flag is
  set on every document change while the bar is open and those three
  re-search synchronously first; the debounce is untouched
  (`FindStaleMatches.ReplaceAllUsesTheCurrentTextNotTheLastSearch`,
  `FindStaleMatches.ReplaceOneUsesTheCurrentTextNotTheLastSearch`,
  `FindStaleMatches.NextUsesTheCurrentTextNotTheLastSearch`).
- **The match colours follow a theme change** while the bar is open. An
  extra selection keeps the format it was given, so the colours are rebuilt
  and the highlights repainted on both `themeChangedSignal` and
  `editorThemeChangedSignal`. **There is no in-tree test**: `atlas_test`
  links no `.qrc` and so has no themes to switch between. It is a harness
  check — `findshots` reports the pixels of the new theme's wash on a
  non-current match before and after the switch.

### Limitations

Each is an entry in `docs/audit/known_issues.md`: a regex may match across
lines (21), the search stops at 10000 matches (22), "whole word" means
`[A-Za-z0-9_]` (23), the Output pane has no Find (24), and the breakpoint
rule above (25).

## Auto-closing pairs, bracket matching and zoom (Tier 2B)

The pair rules are pure functions beside the other commands in
`src/ui/editor_tab/editor_commands.h`; bracket matching is `bracketAt()` in
the same place; zoom lives in `src/ui/common/atlas_editor.h` because the
**gutters** are there and a font change has to re-measure them.

Still no `QAction` and no `QShortcut`.

### Pairs

Only `(` `)`, `"` `"` and `'` `'`. **`[` `]` and `{` `}` are deliberately
not paired**: no RISC-V addressing mode or directive uses them, so closing
them would be noise. The rules are driven by the typed **text**, not
`Qt::Key`, so a layout where `(` is not Shift+9 behaves the same.

| Typing | What happens | Test |
|---|---|---|
| an opener where the next character is end of line, whitespace or `)` | the pair goes in, caret between | `EditorPairsOpening.AnOpenerClosesItselfOnlyWhereThereIsRoom` |
| an opener before a word character | just the character — this is what keeps `4(sp)` from becoming `4()sp)` | same |
| a quote after a word character | just the character, so `don't` stays one apostrophe | `EditorPairsOpening.AQuoteRefusesAfterAWordCharacterAndInAComment` |
| anything inside a `#` comment | no pair | same |
| `(` inside a `"…"` string | no pair | `EditorPairsOpening.ParenthesesDoNotPairInsideAString` |
| a closer where that closer is next | steps over it | `EditorPairsClosing.TypingTheCloserStepsOverIt` |
| an opener with a selection | wraps it, selection kept | `EditorPairsSelection.AnOpenerWrapsASelectionAndKeepsItSelected` |
| `Backspace` between an empty pair | both go | `EditorPairsBackspace.BetweenAnEmptyPairBothGo` |

`lw t0, 4(sp)`, `.asciz "a(b"` and `# it's` are typed character by character
in `EditorPairsTyping.TypingRealAssemblyCharacterByCharacter` — the only way
to catch a rule that is right alone and wrong in sequence.

**One `Ctrl+Z` undoes a whole typed pair**, and after a **type-over** it
undoes the pair in one step as well: the type-over inserts nothing, it only
moves the caret, so it puts nothing of its own on the undo stack
(`EditorPairsUndo.OneCtrlZUndoesAWholeTypedPairAndWhatATypeOverDoes`).

A read-only pane types nothing (`EditorPairsReadOnly.AReadOnlyPaneTypesNothingAtAll`).
With the completion popup open the pair keys are unaffected — the popup's
guard covers Enter, Escape, Tab and Backtab only — so pairs apply there too.

Breakpoints do not move for any single-character case; a **multi-line
selection wrap** carries a `LineMap` like every other command
(`EditorPairsBreakpoints.OnlyAMultiLineWrapCarriesALineMap`).

### Bracket matching

| | | Test |
|---|---|---|
| caret beside `(` or `)` | it and its partner are highlighted | `EditorBrackets.TheCaretBesideABracketFindsItsPartner` |
| no partner | that one alone, in the editor's error colour | `EditorBrackets.AnUnmatchedBracketHasNoPartner` |
| partner on another line | **not found, by design** | `EditorBrackets.TheSearchStopsAtTheEndOfTheLine` |
| brackets in comments or strings | ignored, on both ends | `EditorBrackets.CommentsAndStringsAreIgnoredOnBothEnds` |

Updated on `cursorPositionChanged`; when the caret is not beside a bracket
it costs one character comparison and sets nothing. It never touches the
undo stack. Text on the highlight measures 5.37 / 10.16 / 6.05 / 5.18 across
the four themes.

### Zoom

| Key | | Test |
|---|---|---|
| `Ctrl++`, `Ctrl+=` | one step larger | `EditorZoom.EachKeyMovesTheFontByOneStepAndCtrlZeroReturns` |
| `Ctrl+-` | one step smaller | same |
| `Ctrl+0` | back to the configured size | same |
| `Ctrl+wheel` | one step per notch | — (harness; see below) |

Own handling, not Qt's: `QPlainTextEdit::zoomIn()` and `zoomOut()` work on **point**
size and the editor font is set in **pixels**, and measured on a bare editor
none of `Ctrl++`, `Ctrl+=`, `Ctrl+-`, `Ctrl+0` or `Ctrl+wheel` did anything
at all. Handling it here also keeps the gutters in step, which Qt's would
not.

It is a **session delta**. The ceiling is `+18` steps; the floor is
whichever is higher, `-6` steps or the delta that reaches a rendered 5 pt,
because six steps down from a configured 8 pt would be 2 pt. At the
default 11 pt the range is **5 pt (7 px text, 9 px line) to 29 pt (39 px,
51 px)**, and the line numbers fit at every step of it. It never writes
the setting and **does not survive a restart**.
Applies to the Input, Expanded and Output panes — `zoomEnabled()` is opt-in,
so the profiler and compiler views are untouched. It works in a read-only
pane, because it changes nothing in the document
(`EditorZoom.AReadOnlyPaneZoomsToo`), and leaves the document revision, the
undo stack and the breakpoints alone
(`EditorZoom.NeitherTheDocumentNorTheBreakpointsMove`). The gutter follows
(`EditorZoom.TheGutterFollowsTheFont`) and both ends clamp
(`EditorZoom.ItClampsAtBothEnds`).

The find bar and the ribbon do not zoom. The bar does **re-fit** on every
zoom step, though: it is an overlay in a pane that can be narrower than
the row wants, so `FindBar::fitToWidth()` drops previous/next, then the
match count, then the input's minimum, then the toggles rarest first,
rather than letting Qt resolve the squeeze by overlapping them. Every
dropped button's key still works. Measured over width 849/1000/1200 x
replace hidden/shown x zoom 0/+18: 18 overlapping children before, 0
after (`FindBarGeometry.NothingSitsOnTopOfTheInputAtAnyWidth`,
`FindBarGeometry.WideningRestoresTheButtonsItDropped`).

## Not done yet (Tier 2B remainder)

- `Ctrl+D` (add selection to next occurrence) and multi-cursor

## Running the gates

The suite needs nothing special — `test_main.cpp` sandboxes its own
settings, so `ctest --test-dir build-tests` cannot touch
the Atlas settings file under ~/.config however it is launched.

The out-of-tree harnesses do need a wrapper, because they drive the real
`MainWindow` and it writes the theme and font size through to that file.
The wrapper lives beside the harnesses, outside this repository, at
the atlas-verify harness directory, as run_hermetic.sh:

      run_hermetic.sh <command> [args...]

It makes a temporary XDG home, seeds it with `fontSize=11` and
the theme key set to tokyo-night, runs the command, prints the config the run left
behind, and deletes the directory. `--keep` keeps it for inspection.

Every harness invocation goes through it — transcript, the four-theme
smoke, the ink check, the width sweep, findshots, the zoom and font probes
and the find-bar fit probe. See `known_issues.md` 35 for what happened
before it existed.

## The two comment characters

`Lexer::getNextToken()` starts a comment on **either** `#` or `;`:

```cpp
else if (current_char == '#' || current_char == ';')
{
    skipComment();
    return getNextToken();
}
```

Either one, at any column, including with no space before it — measured,
not inferred: `    j loop; j other` yields `OPCODE(j) LABEL_REF(loop)` and
nothing else (`atlas-verify/harness/commentprobe` runs the real lexer over
fifteen lines and prints the token stream).

The editor had **four** independent answers to "is this offset in a
comment", and three of them knew only about `#`.

| Component | Was | Is | Who reads it |
|---|---|---|---|
| `LabelIndex::tokenise()` | `#` only | `#` and `;` | F12, Shift+F12, F2, the Ctrl-hover, the completion label cache |
| `EditorCommands::contextAt()` | `#` only | `#` and `;` | auto-pairs, bracket matching, the completion trigger |
| `EditorCommands::toggleComment()` | `#` only | recognises both | `Ctrl+/` |
| `SyntaxHighlighter` | `#[^\n]*` | both, and steps over strings | the colouring |

So inside a `;` comment: nothing auto-pairs, brackets do not match, the
suggestion list does not open, and the text is coloured as a comment.
Verified in all four real themes through the harness — the `#` tail and
the `;` tail come out the same colour, and so does a character typed into
one.

### What `Ctrl+/` does

It **recognises** a line commented with either character, so `Ctrl+/` on a
`;` line takes the comment off rather than commenting it twice, and a
block that mixes the two counts as commented. It **inserts** `#`.

A `;` line therefore does not round-trip: `Ctrl+/` twice turns
`; j loop` into `# j loop`. That is deliberate — `#` is what the corpus
uses — and it is written down here rather than left to be discovered.

### The alphabet, measured character by character

`Lexer::getNextToken()` ends in `else { skipLine(); return INVALID; }`, so
**any** character it has no branch for makes it abandon the rest of the
line. `LabelIndex::tokenise()` has to agree, and the list was arrived at
by asking the real lexer rather than by reading the dispatch:
`atlas-verify/harness/alphabetprobe` runs it over all 95 printable ASCII
codes, `\t` `\r` `\f` `\v`, and five non-ASCII, twice each — once with
the character in front of the instruction and once on a well-formed line
with a label definition after it, which is what separates "abandons the
line" from "is itself a token".

**The lexer carries on past 73 of the 104 probed characters:**

| | |
|---|---|
| letters | `A`–`Z`, `a`–`z` (ASCII only) |
| digits | `0`–`9` |
| whitespace | space, `\t`, `\r`, `\f`, `\v` |
| punctuation it has a branch for | `_` `,` `(` `)` `.` `-` |

**Nothing followed the character on the other 31:**

```
!  "  #  $  %  &  '  *  +  /  :  ;  <  =  >  ?  @  [  \  ]  ^  `  {  |  }  ~
U+00E9 (é)   U+4E2D (中)   U+00A0 (NBSP)   U+FEFF (BOM)   U+1F600 (emoji)
```

**Three of those 31 are there for a different reason**, and it is worth
being exact about which:

- **`#` and `;`** really do end the line — they start a **comment**, so
  `skipComment()` runs to the end of it. That is `skipLine()`-equivalent
  in effect.
- **`"` does NOT end the line.** It has a branch of its own:
  `stringLiteral()` reads to the next `"` on the same line, and after that
  closing quote the lexer carries straight on. It shows up in the list
  above only because the probe's line is `    j loop " tail:` — the quote
  opens a string that is never closed, so `tail:` is swallowed and no
  definition follows. An unterminated string, not an abandoned line.

So the 31 break down as **23** characters the dispatch has no branch for
at all, plus `#` and `;` (comment), plus `"` (string), plus the five
non-ASCII. Only those 23 — and the five non-ASCII — reach
`else { skipLine(); return INVALID; }`.

`LabelIndex::tokenise()` mirrors all three mechanisms separately: a
string is tracked and skipped over, a comment ends the scan, and an
unknown character ends the scan.

**Disagreements with the index: 0.** In particular there is **no**
character where the lexer carries on and the index abandons, which is the
direction that would matter: that would be a *missed reference*, and a
rename would then leave that use pointing at a name that no longer
exists.

Getting there took two fixes, both in the harmless direction (the index
reporting a reference the assembler never sees):

- **`:`** — `identifier()` swallows a colon **attached** to a name, so the
  only colon that reaches the dispatch is a bare one, and there is no
  branch for it. The predicate allowed `:` unconditionally; it is now
  allowed only while a token is open, which is exactly the attached case.
- **non-ASCII** — the lexer tests *bytes* with `std::isalpha` /
  `isdigit` / `isspace`, so `é`, `中`, a no-break space, a BOM and an
  emoji are all non-letters to it. `QChar::isLetterOrNumber()` and
  `QChar::isSpace()` say the opposite. The predicate is now ASCII-only.

Two differences remain that are **not** about abandoning the line, and
are left alone: on `    , j loop` the lexer makes `j` the reference,
because an identifier straight after a comma is one, and `loop` is then
not; the index calls `loop` the reference. `    j j loop` is the same
shape. Both lines are malformed, and the operand-position rule that
produces the difference is the one the whole index is built on. See
`known_issues` 50.

### Strings, and the things the lexer gives up on

Two more places the editor disagreed with the lexer, both found while
reading it for the `;` work and both measured:

- **There are no single-quoted strings.** `getNextToken()` has no case for
  `'` at all. `.string 'a # b'` measures as `DIRECTIVE(string) INVALID()`.
  The editor still auto-pairs `'` when you type one; that is a typing
  convenience, not a claim about what the assembler reads.
- **A backslash does not escape a quote.** `.string "a\"b"` measures as
  `STRING(a\) INVALID(b) INVALID()` — the string ends at the quote after
  the backslash. `contextAt()` was skipping the escaped character and so
  sat in a string where the assembler sat in code.

And one that goes further. Any character the lexer has no case for sends
it to `skipLine()`: it abandons the **rest of the line**. `'`, `%`, `@`,
`+` and `[` all land there. `LabelIndex` now does the same, so
`    ' j loop` holds no reference — which is what the assembler sees.

`contextAt()` deliberately stops short of that. It also drives
auto-pairs, and making a stray `'` end the line would stop a bracket
pairing after one. The divergence is recorded in `known_issues` rather
than left implicit.

## Suggestions

A port of VS Code's suggest widget, in the editor's own key handling. There
is still no `QAction` and no `QShortcut`: the window owns seven key
sequences and `EditorShortcutSet.NothingNewBecameAnApplicationShortcut`
counts them.

The list is an own widget (`CompletionPopup`), a child of the viewport,
**not** `QCompleter`'s popup. That popup is a top-level `QListView`: it
cannot be driven in `atlas_test`, it sits outside the application
stylesheet so it has no theme, it takes keys through an event filter on the
editor, and it offers no way to draw matched characters, a badge or an
elided detail.

### When it opens

| | | Test |
|---|---|---|
| typing a word character, prefix ≥ 1 | opens, filtered | `CompletionTrigger.TypingOpensIt` |
| **any** navigation key | **never** — and the source is not even queried | `CompletionTrigger.NavigationNeverOpensIt` |
| typing mid-word | filters by the text **before** the caret | `CompletionTrigger.TypingInTheMiddleFiltersByTheTextBeforeTheCaret` |
| inside a `#` comment or a `"string"` | never | `CompletionTrigger.CommentsAndStringsNeverOpenIt` |
| `Ctrl+Space` | opens anywhere, empty prefix allowed | `CompletionTrigger.CtrlSpaceOpensWithAnEmptyPrefix` |

`NavigationNeverOpensIt` is the whole table — Up, Down, Left, Right, Home,
End, PageUp, PageDown and the four Ctrl variants — plus `setTextCursor`,
`setPlainText`, Backspace, Delete, undo and a line command. It asserts the
injected source was **not queried**, because "the popup is not visible"
would also hold if the editor queried and found nothing, which is a
different and slower bug.

### Keys while it is open

| Key | | Test |
|---|---|---|
| `Up` / `Down` | move, **wrapping** at the ends | `CompletionKeys.UpDownWrap` |
| `PageUp` / `PageDown` | by a page | same |
| `Enter`, `Tab` | accept, insert mode | `CompletionKeys.EnterAndTabAccept` |
| `Shift+Enter`, `Shift+Tab` | accept, replacing the tail | `CompletionKeys.ShiftEnterReplacesTheTail` |
| one `Ctrl+Z` after accepting | puts the typed prefix back | `CompletionKeys.AcceptIsOneUndoStepAndRestoresThePrefix` |
| `Esc` | closes the list **only** — an open find bar stays open | `CompletionKeys.EscClosesWithoutMovingTheCaretOrClosingTheFindBar` |
| a non-word character | closes **without accepting** | `CompletionKeys.NonWordCharactersCloseWithoutAccepting` |
| `Backspace` to the word start | closes | `CompletionKeys.BackspaceToTheWordStartCloses` |
| `Left`/`Right` out of the word | closes | `CompletionKeys.LeavingTheWordCloses` |
| a click on a row / elsewhere | accepts / closes | `CompletionGeometry.AClickAcceptsAndAClickElsewhereCloses` |
| opening Find or Go to line | closes | `CompletionKeys.OpeningFindClosesIt` |
| undo, redo | closes | `CompletionKeys.UndoClosesIt` |
| focus loss | closes | `CompletionKeys.FocusLossCloses` |
| the caret line scrolling away | closes | `CompletionGeometry.ScrollingTheCaretOutOfViewCloses` |
| no items left | closes | `CompletionKeys.NoMatchesCloseIt` |

Everything that dismisses the list calls `Editor::closeCompletion()` and
nothing else, so a new overlay closes it by adding one call there.

### The buffer's own labels

The list offers the labels defined in the open document alongside the
static mnemonics, directives and registers. Which lines define a label is
decided by **one** function, `LabelIndex::definitionsOnLine()`, called by
both the completion scanner and the index; the editor carries no second
copy of the rule.

That changed the completion scanner's alphabet. It used to accept the
editor's completion word, which includes `.` and `$` because RISC-V has
`fadd.s`. The assembler's rule for a *label* is narrower: `[A-Za-z0-9_]`
only, with `.` explicitly rejected and `$` never in the scan at all. So a
line reading `has.dot:` used to be offered as a completion and is not any
more — the assembler would not accept it as a label either.

`LabelScannerConsistency.TheCompletionScannerAgreesWithTheIndex` asserts
the two agree. It reads the editor's **installed completion source** for
its Label-kind items, not a second call into the index: the first version
of that test compared two functions that both lived inside the index, so a
drift in the editor's own scanner would have passed it.

### Matching

`CompletionScorer.*` and `CompletionWord.*` — thirteen table cases. The
first typed character must start the label or a segment after `.`, `_` or
`$`; the rest must appear in order. Ranked by exact-case prefix,
case-insensitive prefix, segment start, consecutive runs, shorter label,
then alphabetical.

### Look

Framed list under the caret line, left edge at the word start, flipping
above when there is no room, clamped inside the viewport, at most 12 rows
then a thin scrollbar. Each row is a one-letter kind badge, the label with
matched characters bold in the accent colour, and a right-aligned dim
detail. The detail is dropped first and the label elided second when the
pane is narrow. `CompletionGeometry.*` covers the geometry;
`CompletionContrast.EveryColourClearsFourAndAHalfOnEveryTheme` covers the
colours.

### Deliberately different from VS Code

- **No commit characters.** In VS Code a `(` or `.` can accept the
  selection. Assembly has no character that means "and take that one", so
  every non-word character closes the list and types itself.
- **No drop shadow and no animation.** Neither is in the theme's
  vocabulary, and both would need a new token.
- **No recently-used ordering.** Asked for explicitly: ranking is the
  scorer's, every time.
- **No details panel.** `Ctrl+Space` while open would toggle a
  documentation panel. There is no documentation to show —
  `instructions.json` is `{category: [bare strings]}`, 171 of them, with no
  format and no prose. See `known_issues` 37.
- **The detail column is usually empty**, for the same reason.
- **The dim colours are lifted.** VS Code's detail text fails AA; this
  one is walked towards the text colour until it clears 4.5:1.

---

## Label navigation (Stage B, first half)

`F12`, `Shift+F12`, `Alt+Left` and `Ctrl+click`. None of them is a
`QAction` or a `QShortcut`: they are read in `Editor::handleEditingKey()`
beside every other key here, so the window still owns exactly seven
shortcuts, all of them in `main_window.cpp`. All four work in a read-only
pane, because navigating changes nothing in the document.

### Where the code lives

| | |
|---|---|
| The index | `src/ui/editor_tab/label_index.h` / `.cpp` — pure functions over text. `findLabels()`, `nameAt()`, `definitionsOnLine()`, `isLabelChar()`. No widget, no cursor, no document |
| The overlays | `src/ui/editor_tab/label_overlays.h` / `.cpp` — `ReferencesBar`, and `RenameBar` plus `checkRename()`, which are **not yet wired** |
| The keys and the jump | `Editor::goToDefinitionAtCaret()`, `goBack()`, `showReferencesAtCaret()`, `updateLinkHighlight()` in `main_editor.cpp` |
| The cache | `Editor::labelIndex()` — rebuilt only when the document revision moves |

### The keys

| Key | Behaviour | Test |
|---|---|---|
| `F12` | Jumps to the definition of the label at the caret, pushing the back stack. On a duplicated name, the **first** definition. On an undefined name, a tooltip saying so and no jump — the same fact the Problems panel reports, so the two cannot disagree. Already sitting on the only definition does nothing | `LabelNavigation.*` |
| `Shift+F12` | Opens the references list at the top right of the viewport: the definition tagged `def`, then every reference, in document order. `Down` / `Up` move the selection and wrap; `Enter` jumps and pushes the back stack; `Esc` closes the list and nothing else. A name with no uses still lists its definition. Off a label, nothing opens | `LabelReferences.*` |
| `F2` | Renames the label at the caret everywhere it appears — see below | `LabelRename.*`, `RenameRules.*`, `RenameAssembler.*` |
| `Alt+Left` | Back, up to 32 positions. The stack holds `QTextCursor`s, not offsets, so an edit above a remembered position moves it with the text | `LabelNavigation.*` |
| `Ctrl+click` | The same jump as `F12`, at the mouse rather than the caret | `LabelLink.*` |
| `Ctrl`+hover | Underlines the label under the mouse and shows the pointing hand. Cleared by releasing `Ctrl`, by the mouse leaving the viewport, by the editor losing focus, and by the label under the mouse changing | `LabelLink.*` |

### What counts as a label

Taken from the assembler, read and never modified:

- A name is `[A-Za-z0-9_]+`. The lexer's identifier scan also accepts `.`,
  but a name containing one is explicitly **rejected** as a label, and `$`
  is not in the scan at all. This is narrower than the editor's completion
  word, which does take `.` and `$` because of `fadd.s`.
- A definition is a name immediately followed by `:`.
- A leading digit sends the token to `number()`, so `1:` is not a label.
  There are no numeric local labels, and no `.equ` or `.set`.
- An identifier in **operand position** — straight after the opcode or
  straight after a comma, on the same line — is a reference even when its
  text is a mnemonic. `j add` references a label called `add`.
- A name that lexes as a register can be *defined* but never *referenced*:
  the lexer resolves a register before it considers a label.

The index agrees with the assembler's own symbol table over the 44 corpus
files and the 8 label-heavy trap files: 0 disagreements, via the
out-of-tree `labeldiff` harness.

### The references list is built from the index, not from a text search

This is the whole difference between `Shift+F12` and `Ctrl+F`. In

```asm
loop:
    j loop
    .asciz "loop here"
    j loop        # loop
```

the list holds three rows — the definition and the two real references.
The mention inside the string and the one in the comment are not
references and are not listed. A negative control that rebuilt the rows
with `QString::indexOf` fails
`LabelReferences.ShiftF12OpensTheListFromTheIndex` and
`LabelReferences.CommentsAndStringsAreNotListed` by name.

The index reports a reference only for a name that is **defined**
somewhere, which is what keeps ordinary operands — a register, an
immediate, a bare mnemonic — out of it. The cost is that it cannot find a
*misspelled* reference; that is the assembler's job and the Problems panel
already reports it.

### One overlay at a time, with one exception

Opening the references list closes the suggestion list and the go-to-line
bar, which take the same keys. It does **not** close the find bar: `Esc`
has to be able to close the list alone and leave a search running, which
is only meaningful if the search survived the opening. The two own the
same corner, so the list is placed directly below the find bar when one is
open — `LabelReferences.ItOpensClearOfAnOpenFindBar` asserts they do not
overlap. Opening Find or go-to-line afterwards closes the list.

**File > Open** closes it, from `clearBackStack()`, beside the
breakpoints. The rows hold offsets into the document being closed, and a
row picked after the swap would jump into whatever text now sits there.

### Renaming a label (F2)

The sites come from the index, so a rename of `loop` never touches
`loop2` or `loop_end`, and a mention inside a comment or a string is not a
site. The edits are applied **last to first** inside one
`beginEditBlock`/`endEditBlock`: every offset came from a single scan, so
rewriting a site moves everything after it, and going backwards means no
site is used after it has moved. One `Ctrl+Z` puts the whole rename back;
`Ctrl+Y` redoes it, and the block is what makes that true: without it the
same three replacements push three undo commands and need three presses,
measured both on a bare `QTextDocument` and through the editor.
(`known_issues` 45 withdraws an earlier claim to the contrary.)

Renaming to the **same** name closes the overlay, changes nothing, and
leaves no undo entry: a `Ctrl+Z` that appears to do nothing is worse than
no rename at all.

#### When it is refused, and what it says

A refused name keeps the overlay open and shows the reason under the
field. The rules are the assembler's, read and never modified.

| Refused | Reason shown | Why |
|---|---|---|
| an empty name | *the new name is empty* | |
| `has.dot`, `has space`, `has-dash`, `has$dollar` | *'x' cannot be in a label name* | a label name is `[A-Za-z0-9_]+`; `.` is explicitly rejected and `$` is not in the scan |
| `1start` | *a label cannot start with a digit* | the lexer sends a leading digit to `number()`, so the name could never be read back as a label |
| `x1`, `ra`, `sp`, `t0`, `fp`, … | *'x1' is a register name* | a register-named label can be **defined** but never **referenced** — the lexer resolves a register first — so the rename would silently break every use |
| a name already defined | *'main' is already defined on line 1* | a duplicate label is an assembler error, not a warning |
| a read-only pane | *this pane is read-only* | the overlay opens, says so, and disables the field |

The read-only case is the one place these keys differ from `F12` and
`Shift+F12`, which simply work in a read-only pane. Renaming is an edit, so
it cannot; and a key that silently does nothing reads as a broken key, so
it refuses out loud.

#### Every form a label can be referenced in

Enumerated by reading `src/assembler` and then **probing** each candidate
through the real lexer and parser (`atlas-verify/harness/formprobe`, 37
forms). The lexer only produces a `LABEL_REF` when the previous token on
the same line is a `COMMA` or an `OPCODE` (`lexer.cpp`, `identifier()`),
which is exactly the index's operand-position rule — so everything the
assembler accepts, the index already counts.

| Form | Example | Assembler | Index counts it |
|---|---|---|---|
| unconditional jump | `j target` | accepts | yes |
| jump and link | `jal ra, target` | accepts | yes |
| branch, two registers | `beq x1, x2, target` (`bne`, `blt`, `bge`, `bltu`, `bgeu`) | accepts | yes |
| branch, zero compare | `beqz x1, target` (`bnez`, `blez`, `bgez`, `bltz`, `bgtz`) | accepts | yes |
| load address, data label | `la x1, target` where `target` is in `.data` | accepts | yes |
| load word, data label | `lw x1, target` where `target` is in `.data` | accepts | yes |
| label on an instruction line | `target: nop` | accepts | yes (definition) |
| two labels on one line | `a: b:` | accepts | yes (two definitions) |
| `#` comment mentioning it | `j target  # target` | accepts | **no — correct** |
| `;` comment mentioning it | `j target  ; target` | accepts | **no — correct, since `2d25482`** |
| string mentioning it | `.string "target"` | accepts | **no — correct** |

**Not supported by this assembler**, so there is nothing for the index to
find. Each was probed and rejected, with the parser's own message:

| Form | Why it is rejected |
|---|---|
| `jal target` (one operand) | *Expected: jal \<gp-reg\>, \<imm\> or jal \<gp-reg\>, \<text-label\>* |
| `call target`, `tail target` | *Expected: call \<text label\>* — the pseudo-instruction is not implemented |
| `jalr x1, target` | *Expected: jalr \<gp-reg\>, \<gp-imm\>(\<gp-reg\>)* |
| `la x1, target` on a **text** label | *Invalid label reference* — `la` wants a data label |
| `li x1, target` | *Expected: li \<reg\>, \<imm\>* |
| `sw x1, target, x2` | *Expected: sw \<gp-reg\>, \<gp-imm\>(\<gp-reg\>)* |
| `%hi(target)` / `%lo(target)` | no `%` in `Lexer::getNextToken()`'s dispatch at all |
| `target+4` | no `+` either; the line is skipped and the instruction fails to parse |
| `.word target`, `.dword`, `.halfword`, `.byte` | *Invalid directive* — the data directives take numbers, not labels |
| `.globl` / `.global` | *Invalid token: Expected .data, .text, or \<opcode\> or \<label\>* — not a directive this assembler knows |
| `.type`, `.size`, `.equ` | the same; none is implemented |

So the index misses **none** of the supported forms. It did **over**-count
one: `;` also starts a comment (`current_char == '#' || current_char ==
';'`), which the index did not know, so a mention after a `;` was read as
code — both as a reference and, for `; ghost:`, as a definition. Fixed in
`2d25482`, with four table tests and a control.

#### Checked against the assembler, not only against the editor

`RenameAssembler.TheAssemblerReadsBackEveryRename` runs the real lexer and
parser over the result of ten renames — the eight label-heavy shapes, plus
two labels on one line (`a: b:`) and a label followed by an instruction
(`c: addi x1, x0, 1`). For each it requires that the new name sits on the
line the old one did, that every other symbol is untouched, and that no new
diagnostic appears.

Its control, `RenamingOnlyTheDefinitionBreaksTheFile`, is what makes that
meaningful: it caught that the first version of the check was vacuous. The
parser **records** "Invalid label reference: Label reference not found"
through `getErrors()` rather than throwing it, and the check was looking
only at the thrown exception, so renaming just the definition looked clean.

`RenameRealFiles.EveryLabelInEveryShippedFileSurvivesARename` goes wider:
it renames **every label of every shipped assembly file** — `examples/`
recursively, plus the eight trap files in `test/data/labelcorpus` — one
at a time, each starting from the original text. 52 files, 14 of which
define labels, 35 renames, 0 failures. Its control renames only the
definition: of the 11 real files with references to leave dangling, the
assembler complains about 11.

### Colours and geometry

The list derives its five colours from tokens `ThemeManager` already
exposes — no new token, the same derivation the suggestion list uses.
Across the four real themes the text clears 9.63:1 on the list ground and
5.33:1 on the selected band; the dim colour used for the line numbers and
the `def` tag clears 4.86:1 on the list ground. Dim is never painted on
the selected band — it measures 2.69–3.46 there — so the selected row
draws its number and tag in the full text colour instead.

At a large font the header elides rather than clips, and the `def` tag has
width reserved for it so it is not drawn over the row text. Both were real
defects, found by reading the screenshots rather than by a test.

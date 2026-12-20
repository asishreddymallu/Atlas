#pragma once
#include "ui/common/syntax_highlighter.h"
#include "ui/common/atlas_editor.h"
#include "ui/editor_tab/editor_commands.h"
#include "ui/editor_tab/completion_model.h"
#include "ui/editor_tab/label_index.h"
#include "ui/editor_tab/find_engine.h"
#include <QColor>
#include <QTimer>
#include <QEvent>
#include <QPlainTextEdit>
#include <QTextCursor>
#include <QVariantMap>
#include <map>

namespace Atlas
{
class CompletionPopup;
class FindBar;
class ReferencesBar;
class RenameBar;
class GotoLineBar;

class Editor : public AtlasEditor
{
    friend class BreakPointGutterColumn;
public:
    Editor(QWidget *parent = nullptr);
    void setErrorMessage(int line, const QString &message);
    void resetErrors();
    void setLinesToHighlight(const std::vector<std::pair<int,std::string>> &linesToHighlight);
    /// The lines setLinesToHighlight() last set, with their labels.
    const std::vector<std::pair<int, std::string>> &linesToHighlight() const
    {
        return m_LinesToHighlight;
    }

    // these fuctions are for the line number
    // and breakpoint area
    // int breakpointAreaWidth() const;
    // void breakpointAreaPaintEvent(QPaintEvent *event);
    // void breakpointAreaMousePressEvent(QMouseEvent *event);

    /**
     * @brief The breakpoints, as 1-based source lines.
     *
     * Unchanged in type and meaning: this is what MainWindow hands to
     * ProcessorManager at Run and Debug Run, and what the Expanded pane is
     * given to display. What changed is that the numbers now follow their
     * text through an edit instead of staying put while the text moves.
     */
    std::vector<uint64_t> getBreakpoints() const;
    void setBreakpoints(const std::vector<uint64_t> &breakpoints);
    void setBreakpointInteractionEnabled(bool enabled);

    /// The gutter's three operations. They go through here rather than at
    /// the vector directly, so the anchors that do the following stay in
    /// step and the invariants are enforced in one place.
    /**
     * @brief The find overlay, created the first time it is opened.
     *
     * Exposed so tests and the out-of-tree harness can drive it without
     * sending a key event for every assertion. Null until Ctrl+F or Ctrl+H
     * has been pressed once.
     */
    FindBar     *findBar() const;
    GotoLineBar *gotoLineBar() const;
    /// Opens the go-to-line overlay, closing the find bar if it is open.
    void openGotoLine();
    void closeGotoLine();
    /// Open, with the replace row shown or not. Safe to call when open.
    void openFind(bool withReplace);
    void closeFind();
    /// Matches of the current pattern, for the tests and the status line.
    const FindEngine::FindResult &findResult() const;
    /// Index into findResult().matches, or -1 when nothing is current.
    int currentMatchIndex() const;

    /**
     * @brief Where the suggestion list gets its items.
     *
     * Injected so a test can hand in a fixed list AND count how often it was
     * asked. The counter is what proves a caret move does not query at all -
     * "the popup is not visible" would also hold if it queried and found
     * nothing, which is a different, slower bug.
     *
     * The default source calls LanguageService::completions(). That class is
     * not modified by this work.
     */
    void setCompletionSource(Completion::Source source);
    /// What the installed source would offer for `prefix`. Read-only, for
    /// tests that need to see the label cache without driving the popup.
    QList<Completion::Item> completionItemsForTest(const QString &prefix) const;
    CompletionPopup *completionPopup() const { return m_completionPopup; }
    bool isCompletionVisible() const;
    /// Opens it at the caret whatever the prefix is - what Ctrl+Space does.
    void openCompletionExplicitly();
    /**
     * @brief Everything that closes the suggestion list.
     *
     * One place, so a new overlay closes it by adding one line here rather
     * than by remembering to call hide() from its own code.
     */
    void closeCompletion();

    /**
     * @brief The document's labels, cached against its revision.
     *
     * Rebuilt only when the revision moves, so repeated queries on an
     * unchanged document cost a hash lookup. Invalidated by the revision
     * number, never by a timer - a timer would let a jump be computed from
     * a document that has already changed under it.
     *
     * Unlike the completion label cache this is NOT on a per-keystroke
     * path: it is asked only by F12, Shift+F12, F2 and the Ctrl-hover,
     * which is why keying on the revision alone is the right trade here.
     */
    const LabelIndex::Index &labelIndex() const;

    /**
     * @brief The Shift+F12 references list.
     *
     * Created with the editor rather than on first use, so a test and the
     * harness can ask whether it is up without having opened it once - the
     * find bar's null-until-opened shape costs a null check at every call
     * site and has already caused one crash in the harness.
     */
    ReferencesBar *referencesBar() const { return m_references; }
    /// Shift+F12. Returns true when the list opened.
    bool showReferencesAtCaret();
    void closeReferences();

    /**
     * @brief The F2 rename overlay. Created with the editor, like the
     * references list, so a test can ask whether it is up without having
     * opened it once.
     */
    RenameBar *renameBar() const { return m_rename; }
    /// F2. Returns true when the overlay opened.
    bool openRenameAtCaret();
    void closeRename();
    /// Applies what the overlay holds. Returns true when the document
    /// changed; a refused or no-op name returns false.
    bool applyRename();

    /// F12 / Ctrl+click. Returns true when it jumped.
    bool goToDefinitionAtCaret();
    /// Alt+Left. Returns true when it moved.
    bool goBack();
    /// Where an overlay must start so an open find bar is not covered.
    int overlayTopOffset() const;
    /// One line's text, trimmed, for a references row.
    QString lineTextFor(int line) const;
    /// How many positions the back stack holds, for the tests.
    int  backStackDepth() const { return int(m_backStack.size()); }
    /// Cleared on File > Open, like the breakpoints.
    void clearBackStack();

    /**
     * @brief The Ctrl-hover link: underline the label under the mouse.
     *
     * Four things must clear it, and a stuck pointing hand is the classic
     * bug here, so each has its own test and its own negative control:
     * releasing Ctrl, the mouse leaving the viewport, the editor losing
     * focus, and the label under the mouse changing.
     */
    void clearLinkHighlight();
    /// The label currently underlined, for the tests. Empty when none.
    QString linkedName() const { return m_linkName; }

    bool hasBreakpointAtLine(int line) const;
    void toggleBreakpointAtLine(int line);
    void clearBreakpoints();
    void clearHighlights();


protected:
    // void mouseMoveEvent(QMouseEvent* event) override;
    bool event(QEvent *event) override;
    void paintEvent(QPaintEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    /// Keeps the find overlay in the top-right of the viewport.
    void resizeEvent(QResizeEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void keyReleaseEvent(QKeyEvent *event) override;
    void leaveEvent(QEvent *event) override;
    /// K7: focus loss closes the suggestion list.
    void focusOutEvent(QFocusEvent *event) override;
    /// The Input and Expanded panes zoom; see AtlasEditor::zoomEnabled().
    bool zoomEnabled() const override { return true; }

private slots:
    void insertCompletion(const QString &completion);

private:
    // int leftViewMargin() const override;

    /**
     * @brief The VS Code-style editing keys, handled here and nowhere else.
     *
     * Returns true when the key was one of them and has been dealt with.
     *
     * Deliberately NOT QActions or QShortcuts. The window owns exactly seven
     * key sequences and a test asserts that; a QShortcut would be invisible
     * to that test while still being able to swallow a key, and a QAction
     * would make it eight. Handling the keys in the widget keeps the
     * application-level set exactly where it was and keeps the keys confined
     * to the editor that has focus.
     *
     * No ShortcutOverride handling is needed with it: none of the seven
     * window shortcuts - F5, F6, F9, F10, Ctrl+O, Ctrl+S, Ctrl+Shift+M -
     * collides with any key below, so none of them is swallowed on the way.
     */
    bool handleEditingKey(QKeyEvent *event);

    /**
     * @brief The suggestion list's own keys, ahead of every editing key.
     *
     * Returns true when the popup consumed the event. Only reached while it
     * is visible, so none of these keys is taken from the editor otherwise.
     */
    bool handleCompletionKey(QKeyEvent *event);
    /// Re-filters after the document or the caret moved. Never opens.
    void refreshCompletion();
    /// Opens or re-filters because a word character was typed.
    void triggerCompletionFromTyping();
    void placeCompletionPopup();
    /// Replaces [word start, caret) - or [word start, word end) in replace
    /// mode - with `label`, as one undo step.
    void acceptCompletion(const QString &label, bool replaceTail);
    /// The word the caret is in, in document offsets.
    Completion::WordRange caretWord() const;

    /**
     * @brief Applies one command result as a SINGLE undo step.
     *
     * Wrapped in beginEditBlock/endEditBlock, and it replaces only the range
     * the command named, so one Ctrl+Z puts the document back exactly and a
     * command near the end of a long file does not rewrite the whole thing.
     */
    void applyEdit(const EditorCommands::Edit &edit);

    /// Puts whole-line text on the clipboard, tagged so paste knows.
    void putLineOnClipboard(const QString &lineText);

    /**
     * @brief How a breakpoint follows its line.
     *
     * Each breakpoint carries a QTextCursor SELECTING its whole line and the
     * newline after it. Qt maintains the selection through every ordinary
     * edit, so the line number is read back from the anchor, and the
     * selection going empty is the signal that the line itself was deleted -
     * which a bare cursor cannot tell from a line that merely moved.
     *
     * The editor's own line commands are the exception: they apply as one
     * insertText over a range, inside which anchors collapse, so applyEdit()
     * remaps through the command's LineMap instead and re-anchors after.
     *
     * A line that does not exist (possible only through setBreakpoints or a
     * document swap) gets a null anchor and keeps its number.
     */
    /// Re-runs the search and repaints the highlights. `toOrigin` selects
    /// the first match at or after where the caret was when the bar opened,
    /// which is what incremental typing wants; otherwise the current match
    /// is kept where it still exists.
    void runFind(bool toOrigin);
    /**
     * @brief Re-searches, synchronously, if the document moved underneath.
     *
     * The highlights are recomputed on a 150 ms debounce, which is right
     * for repainting but wrong for acting: an edit followed immediately by
     * Replace All, Replace or Next would otherwise use offsets from before
     * the edit and change the wrong characters. Each of those three calls
     * this first. The debounce is untouched - this is a separate, immediate
     * path for the three commands that must not be late.
     */
    void refreshFindIfStale();
    /// Selects match `index` and scrolls to it. -1 clears the selection.
    void goToMatch(int index);
    void stepMatch(bool forward);
    /// Rebuilds the find highlight list and hands it to the one composed
    /// extra-selections function.
    void updateFindHighlights();
    void repositionFindBar();
    /**
     * @brief The two match colours, derived from existing theme colours.
     *
     * No new theme token. The current match is filled with the theme's
     * `info` colour and its text is set to the editor BACKGROUND - info was
     * chosen to sit at 4.5:1 or better against the background, so inverting
     * it gives that same ratio by construction. Every other match gets a
     * weak wash of the same colour over the editor background, so ordinary
     * foreground text stays as readable on it as it is on the page.
     */
    void refreshFindColors();
    /**
     * @brief Highlights the bracket beside the caret and its partner.
     *
     * Runs on every cursor move. It is given the caret's BLOCK, not the
     * document: bracketAt() never looks past the end of the line, so the
     * answer is identical and a cursor move no longer copies the whole
     * document. EditorBrackets.ABlockRelativeCallAgreesWithAWholeDocumentOne
     * asserts the two agree over a table of lines.
     *
     * Measured on an 877,000 character document, with the autocompleter
     * taken out so this path is what is being timed: 1804 us per caret
     * move before, 53 us after. The earlier claim that it "costs one
     * character comparison" was about the comparison itself and ignored
     * building the string it compared in - which was the whole cost.
     *
     * An unmatched bracket is shown on its own in the editor's error
     * colour, the same one the diagnostics use; no new theme token.
     */
    void updateBracketHighlight();
    void replaceCurrentMatch();
    void replaceEveryMatch();
    void repositionOverlays();

    QTextCursor anchorForLine(int line) const;
    void        reanchorBreakpoints();
    void        refreshBreakpointsFromAnchors();
    /// Sorts, removes duplicates, and drops anything outside the document.
    void        normaliseBreakpoints();

    CompletionPopup    *m_completionPopup {nullptr};
    Completion::Source  m_completionSource;
    QList<Completion::Item> m_completionItems;
    /// The document offset the current word starts at, fixed while the popup
    /// is open so the caret leaving the word can be detected.
    int                 m_completionWordStart {-1};
    /// True while acceptCompletion() is editing, so the document change it
    /// makes does not re-trigger the popup it is closing.
    bool                m_completionApplying {false};
    /**
     * @brief The buffer's own labels, cached against the document revision.
     *
     * The old code handed the WHOLE document to LanguageService::completions()
     * on every key, which is where the 2.3-3.3 ms per keystroke went.
     *
     * Keying the cache on QTextDocument::revision() alone does not help:
     * every keystroke bumps the revision, so the scan ran per key anyway -
     * measured at 18 ms on the 877,000 character document, worse than what
     * it replaced. What actually makes it cheap is WHEN it is invalidated.
     *
     * A label can only appear or disappear through a line that contains a
     * ':', or through lines being added or removed. So the cache is marked
     * dirty only when the edited block holds a ':' - before or after the
     * edit - or when the block count changed. Typing ordinary code never
     * touches it. Invalidated by document changes, never by a timer.
     */
    mutable QStringList m_labelCache;
    mutable bool        m_labelsDirty {true};
    QStringList         documentLabels() const;

    /// Pushes where the caret is now, for Alt+Left. Held as a QTextCursor
    /// so an edit above it carries it along with the text.
    void pushBackPosition();
    /// Moves the caret to `offset` and reveals it, centring when it was off
    /// screen. Does not touch the back stack.
    void revealOffset(int offset);

    /// Underlines the label at `position` if Ctrl is down and it is one.
    void updateLinkHighlight(const QPoint &position, Qt::KeyboardModifiers mods);

    QString                   m_linkName;
    int                       m_linkOffset {-1};
    mutable LabelIndex::Index m_labelIndex;
    mutable int               m_labelIndexRevision {-1};
    /// At most 32, oldest dropped first.
    QList<QTextCursor>        m_backStack;
    static constexpr int      maxBackStack = 32;

    std::map<int, QString> m_errorMessages;
    SyntaxHighlighter *m_syntaxHighlighter;
    std::vector<std::pair<int, std::string>> m_LinesToHighlight;
    std::vector<uint64_t> m_breakPoints; // to pass to the vm
    // One per entry of m_breakPoints, in the same order. Null for a line the
    // document does not have.
    QList<QTextCursor> m_breakpointAnchors;
    // Lines can only be created or destroyed when this changes, which is how
    // an anchor whose selection went empty is told apart from a line whose
    // text merely got deleted.
    int  m_lastBlockCount {1};
    // Set while applyEdit() is making its own change, because that one is
    // remapped through the command's LineMap rather than read from anchors.
    bool m_remappingBreakpoints {false};

    FindBar               *m_findBar      {nullptr};
    FindEngine::FindResult m_findResult;
    int                    m_currentMatch {-1};
    /// Where the caret was when the bar was opened. Incremental typing
    /// searches from here, so the selection does not crawl forward as the
    /// pattern grows.
    int                    m_findOrigin   {0};
    /// Set on every document change while the bar is open; cleared by a
    /// re-search. See refreshFindIfStale().
    bool                   m_findDirty    {false};
    /// Coalesces re-searching while the document or the pattern changes.
    QTimer                *m_findDebounce {nullptr};
    QColor                 m_findMatchColor;
    QColor                 m_findCurrentColor;
    QColor                 m_findCurrentTextColor;
    GotoLineBar           *m_gotoBar {nullptr};
    ReferencesBar         *m_references {nullptr};
    RenameBar             *m_rename     {nullptr};
    /// The name the overlay was opened on.
    QString                m_renameFrom;
    // QSet<int> m_breakPointsSet; // for quick lookup
    // int m_gutterWidth = 30;
    bool m_isTextEditor; // to differentiate between text editor and disassembly viewer
    bool m_breakpointInteractionEnabled = true;
};
} // namespace Atlas

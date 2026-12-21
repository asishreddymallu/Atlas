#pragma once
#include "processor/processor_manager.h"
#include "ui/common/atlas_tab.h"
#include "ui/problems_panel/problems_dock.h"
#include "ui/register_table/register_container.h"
#include "ui/ribbon/ribbon_bar.h"
#include "ui/theme/theme_manager.h"
#include "utils/to_index.h"
#include <QAction>
#include <QDockWidget>
#include <QMainWindow>
#include <QStackedWidget>
#include <QThread>
#include <QWidget>

class QLabel;
class QSpinBox;

namespace Atlas
{
class OutputDock;
class TimingGridPanel;
class TimingOverlay;
QT_BEGIN_NAMESPACE
namespace Ui
{
class MainWindow;
}
QT_END_NAMESPACE

class MainWindow : public QMainWindow
{
    Q_OBJECT

public:
    //not using enum class here because we want to use the enum values as array indices
    // and if we using enum class we will have to static cast them to size_t/int every time
    enum TabIndex
    {
        EditorTabIndex = 0,
        MemoryTabIndex,
        ProcessorTabIndex,
        CacheTabIndex,
        CompilerTabIndex,
        ProfilerTabIndex,
        TabCount
    };

    MainWindow(QWidget *parent = nullptr);
    void setUpUI();
    ~MainWindow();

    /// The single writer for the visible tab. Moves the ribbon strip, the
    /// ribbon page and the content stack together, so a programmatic switch
    /// cannot leave the strip pointing at a tab that is not on screen.
    /// Out-of-range indices are ignored.
    void setCurrentTab(TabIndex index);

    /// File > Export trace...: writes the current trace (WP-02) as JSON.
    bool exportTrace(const QString &path);

    /// The visible tab. The content stack holds this; nothing caches it.
    TabIndex currentTab() const;

private:
    enum class ExecutionState
    {
        Running,
        Stopped,
        Paused
    };

    void setUpStatusBar();
    /// Writes the loaded processor into the status bar. Reads the type
    /// back from the manager rather than trusting a requested one:
    /// changeProcessor declines if the worker will not stop
    /// (processor_manager.cpp:62-66), and then nothing changed.
    void updateProcessorStatusLabel();
    /// Creates the execution QActions - Processor, Run, Debug Run, Pause,
    /// Step, Undo, Redo - and the execution-speed spin box, with their
    /// shortcuts, tooltips, icons and connections. They are displayed by the
    /// ribbon's persistent Run group; this creates no widget of its own.
    /// Was setUpToolBar() until the main toolbar was retired.
    void setUpExecutionActions();
    void setUpRibbon();
    void setUpPersistentGroups();
    void setUpEditorPage();
    void setUpMemoryPage();
    void setUpProcessorPage();
    void setUpCachePage();
    void setUpCompilerPage();
    void setUpMenubar();
    void setUpProblemsDock();
    void setUpTabs();
    void toggleTheme(const QString &themeId);
    bool tryParseAndLoadProgram();
    void run(bool startPaused = false);
    void processorChangeDialog();
    /// Runs the reordering safety gate on the editor's program for the
    /// selected processor, and shows the suggestion or why there is none.
    void showReorderSuggestion();
    Ui::MainWindow *ui;

    // held so Save can be disabled while the editor is read-only (i.e. while a
    // program is running); a disabled QAction also swallows its shortcut
    QAction           *m_saveAction        {nullptr};
    QAction           *m_openAction        {nullptr};
    // the Problems dock's own toggleViewAction, held so the ribbon can
    // show the same action the View menu does
    QAction           *m_problemsToggleAction {nullptr};
    // The ribbon's View group. These forward to EditorTab's existing slots
    // and mirror its in-tab buttons; the buttons stay the state.
    QAction           *m_editorViewAction   {nullptr};
    QAction           *m_expandedViewAction {nullptr};
    // Settings > Processor > Wires Stay Active, held so the Processor page
    // can show the menu's own action rather than a second checkbox for the
    // same setting. Created where it always was, in setUpMenubar().
    QAction           *m_wiresStayActiveAction {nullptr};
    // File > Suggest reordering, also on the Editor page's Schedule group.
    QAction           *m_suggestReorderAction {nullptr};
    // For the cache lab record: the opened file's name, and the source the
    // last successful load assembled.
    QString            m_programName {QStringLiteral("untitled.s")};
    std::string        m_loadedSource;
    // The execution controls. They used to be locals in setUpToolBar(), and
    // runFinishedSlot() recovered them by walking findChildren<QToolBar*>()[0]
    // and comparing action->text() - text those same handlers rewrite at
    // runtime (Run<->Stop, Pause<->Resume). That was only safe while exactly
    // one toolbar existed and no action was shown twice; the ribbon made both
    // assumptions false, and there is no toolbar at all any more.
    QAction           *m_processorAction   {nullptr};
    QAction           *m_runAction         {nullptr};
    QAction           *m_pauseAction       {nullptr};
    QAction           *m_debugAction       {nullptr};
    QAction           *m_stepAction        {nullptr};
    QAction           *m_undoAction        {nullptr};
    QAction           *m_redoAction        {nullptr};
    QSpinBox          *m_stepDelaySpin     {nullptr};
    // The permanent status-bar widget naming the loaded processor.
    // Before this there was nothing anywhere in the chrome that said
    // which of the five models was running; the window title is fixed
    // and reopening the chooser was the only way to find out.
    QLabel            *m_processorStatusLabel {nullptr};
    // The run state beside it (objectName runStatusLabel).
    QLabel            *m_runStatusLabel {nullptr};
    // Set when the user pressed Stop, so runFinishedSlot can tell a
    // stopped run from one that ended.
    bool               m_userStopped {false};
    // The run status a pause replaced ("Paused at ebreak (line N)", or a
    // breakpoint's whose instruction may be flushed, known_issues 168);
    // Resume or Step puts it back. Empty when no pause replaced it.
    QString            m_runStatusBeforePause;
    void restoreRunStatusAfterPause();
    // The Output panel, and a manual Step held until a read's input is
    // entered there.
    OutputDock        *m_outputDock {nullptr};
    TimingOverlay     *m_timingOverlay {nullptr};
    TimingGridPanel   *m_timingPanel {nullptr};
    QAction           *m_timingToggleAction {nullptr};
    bool               m_stepAwaitingInput {false};
    bool               m_outputDockSized {false};
    void showOutputDock();
    void setRunStatus(const QString &text);
    ProblemsDock      *m_problemsDock     {nullptr};
    RibbonBar         *m_ribbon            {nullptr};
    QStackedWidget    *m_stackedTabs       {nullptr};
    RegisterContainer *m_registerContainer {nullptr};
    ProcessorManager  *m_processorManager  {nullptr};
    QThread           *m_processorThread   {nullptr};
    ExecutionState     m_executionState    {ExecutionState::Stopped};

    std::array<AtlasTab*, toIndex(TabIndex::TabCount)> m_tabs;
public slots:
    void processorChanged(const ProcessorType &vmType); // this will catch the signal from processor dialog
    void runFinishedSlot();
    void themeChangedSlot(const QString &themeId);
    // void runErrorSlot();
signals:
    void processorChangedSignal();
    void runProcessorSignal();
    void debugRunProcessorSignal();
};
} // namespace Atlas

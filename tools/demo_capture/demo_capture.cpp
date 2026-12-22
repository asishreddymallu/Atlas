/**
 * @file demo_capture.cpp
 * @brief Captures the README's demo: frames of the window stepping a
 *        load-use hazard on the five-stage pipeline.
 *
 * Built only with -DATLAS_DEMO_CAPTURE=ON; scripts/make_demo_gif.sh builds
 * it, runs it on the offscreen platform and turns the frames into a GIF.
 *
 *   atlas_demo_capture <program.s> <output dir>
 *
 * It writes frame_NNN.png and frames.txt, an ffmpeg concat list that holds
 * each frame for its own duration. The window is driven through its own
 * actions, as a user would: the program goes in the editor, Debug Run
 * assembles and loads it, and each Step is one clock cycle.
 */
#include "processor/processor_types.h"
#include "ui/editor_tab/editor_tab.h"
#include "ui/editor_tab/main_editor.h"
#include "ui/main_window/main_window.h"
#include "ui/timing_grid/timing_grid.h"
#include "ui/theme/app_style.h"

#include <QAction>
#include <QApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QPlainTextEdit>
#include <QStyleFactory>
#include <QTextStream>

#include <cstdio>
#include <functional>

namespace
{
constexpr int    kWidth         = 1280;
constexpr int    kHeight        = 900;
constexpr int    kMaxCycles     = 40;
constexpr double kEditorSeconds = 2.5;
constexpr double kCycleSeconds  = 1.0;
constexpr double kLastSeconds   = 3.0;
constexpr double kStallSeconds  = 4.0; ///< the first stall, with its explanation

void settle(int ms)
{
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < ms)
        QApplication::processEvents(QEventLoop::AllEvents, 10);
}

bool waitUntil(const std::function<bool()> &condition, int timeoutMs = 5000)
{
    QElapsedTimer timer;
    timer.start();
    while (!condition())
    {
        if (timer.elapsed() > timeoutMs)
            return false;
        QApplication::processEvents(QEventLoop::AllEvents, 10);
    }
    return true;
}

QAction *actionNamed(Atlas::MainWindow &window, const QString &text)
{
    for (QAction *action : window.findChildren<QAction *>())
        if (action->text() == text)
            return action;
    return nullptr;
}

class FrameWriter
{
  public:
    explicit FrameWriter(const QDir &dir) : m_dir(dir), m_list(dir.filePath("frames.txt"))
    {
        m_ok = m_list.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text);
    }

    bool ok() const { return m_ok; }

    bool write(QWidget &window, double seconds)
    {
        const QString name = QStringLiteral("frame_%1.png").arg(m_count++, 3, 10, QLatin1Char('0'));
        if (!window.grab().save(m_dir.filePath(name)))
        {
            std::fprintf(stderr, "cannot write %s\n", qPrintable(m_dir.filePath(name)));
            return false;
        }
        QTextStream out(&m_list);
        out << "file '" << name << "'\nduration " << seconds << "\n";
        m_last = name;
        return true;
    }

    /// ffmpeg's concat demuxer ignores the last entry's duration unless the
    /// file is listed once more.
    void finish()
    {
        QTextStream out(&m_list);
        out << "file '" << m_last << "'\n";
        m_list.close();
    }

  private:
    QDir    m_dir;
    QFile   m_list;
    QString m_last;
    int     m_count{0};
    bool    m_ok{false};
};

/// Selects the first cell of the current cycle the hazard unit stalled, so
/// the panel explains it. False if this cycle has none.
bool selectStall(Atlas::MainWindow &window)
{
    auto *view = window.findChild<Atlas::TimingGridView *>();
    if (!view)
        return false;
    const Atlas::TimingGridData &grid   = view->grid();
    const int                    column = grid.columns() - 1;
    for (int row = 0; column >= 0 && row < grid.rows.size(); ++row)
    {
        if (grid.cell(row, column).kind == Atlas::TimingCell::Stalled)
        {
            view->select(row, column);
            return true;
        }
    }
    return false;
}

Atlas::Editor *inputPane(Atlas::MainWindow &window)
{
    auto *tab = window.findChild<Atlas::EditorTab *>();
    if (!tab)
        return nullptr;
    for (QPlainTextEdit *pane : tab->findChildren<QPlainTextEdit *>())
        if (!pane->isReadOnly())
            return static_cast<Atlas::Editor *>(pane);
    return nullptr;
}
} // namespace

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    if (argc != 3)
    {
        std::fprintf(stderr, "usage: atlas_demo_capture <program.s> <output dir>\n");
        return 2;
    }
    QFile source(QString::fromLocal8Bit(argv[1]));
    if (!source.open(QIODevice::ReadOnly | QIODevice::Text))
    {
        std::fprintf(stderr, "cannot read %s\n", argv[1]);
        return 1;
    }
    const QString program = QString::fromUtf8(source.readAll());
    QDir out(QString::fromLocal8Bit(argv[2]));
    if (!out.mkpath(QStringLiteral(".")))
    {
        std::fprintf(stderr, "cannot create %s\n", argv[2]);
        return 1;
    }
    FrameWriter frames(out);
    if (!frames.ok())
    {
        std::fprintf(stderr, "cannot write %s/frames.txt\n", argv[2]);
        return 1;
    }

    app.setStyle(new Atlas::AppStyle(QStyleFactory::create("Fusion")));
    Atlas::MainWindow window;
    window.resize(kWidth, kHeight);
    window.show();
    settle(200);

    QAction       *debugRun = actionNamed(window, QStringLiteral("Debug Run"));
    QAction       *step     = actionNamed(window, QStringLiteral("Step"));
    QAction       *timing   = actionNamed(window, QStringLiteral("Pipeline timing"));
    Atlas::Editor *editor   = inputPane(window);
    if (!debugRun || !step || !timing || !editor)
    {
        std::fprintf(stderr, "the window has no Debug Run, Step, Pipeline timing or editor\n");
        return 1;
    }

    window.processorChanged(Atlas::ProcessorType::RV5Stage_H_F);
    editor->setPlainText(program);
    settle(300);
    if (!frames.write(window, kEditorSeconds))
        return 1;

    window.setCurrentTab(Atlas::MainWindow::ProcessorTabIndex);
    timing->setChecked(true);
    debugRun->trigger();
    if (!waitUntil([&] { return step->isEnabled(); }))
    {
        std::fprintf(stderr, "Debug Run never offered Step\n");
        return 1;
    }
    settle(300);
    if (!frames.write(window, kCycleSeconds))
        return 1;

    bool explained = false;
    for (int cycle = 0; cycle < kMaxCycles && step->isEnabled(); ++cycle)
    {
        step->trigger();
        settle(250);
        double seconds = step->isEnabled() ? kCycleSeconds : kLastSeconds;
        if (!explained && selectStall(window))
        {
            explained = true;
            seconds   = kStallSeconds;
            settle(150);
        }
        if (!frames.write(window, seconds))
            return 1;
    }
    if (!explained)
        std::fprintf(stderr, "note: no cycle stalled\n");
    frames.finish();
    return 0;
}

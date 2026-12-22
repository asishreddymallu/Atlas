/**
 * @file cli_smoke_test.cpp
 * @brief atlas-cli runs (known issues 87 and 86): the built executable,
 *        started as a user would start it, with no display.
 *
 * 87: the CLI made a QCoreApplication, and every processor builds a
 * QGraphicsScene, so it crashed before reading a command. 86: a pipelined
 * Run stopped on the breakpoint LoadProgram plants past the last
 * instruction, so a batch run on a five-stage processor never ended.
 * The cycle counts are the ones docs/scheduler.md and the scheduler tests
 * pin for this program (11 on rv5-h-f, 14 on rv5-h-nf).
 */
#include <gtest/gtest.h>

#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QTemporaryDir>

namespace
{
struct CliResult
{
    int     exitCode{-1};
    bool    finished{false};
    QString out;
};

/// Runs atlas-cli in a fresh directory (its vm_state/ goes there), with no
/// display and no QT_QPA_PLATFORM, so the CLI must choose offscreen itself.
CliResult runCli(const QStringList &args, const QByteArray &stdinText = {})
{
    QTemporaryDir dir;
    QProcess      p;
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.remove(QStringLiteral("QT_QPA_PLATFORM"));
    env.remove(QStringLiteral("DISPLAY"));
    env.remove(QStringLiteral("WAYLAND_DISPLAY"));
    p.setProcessEnvironment(env);
    p.setWorkingDirectory(dir.path());
    p.setProcessChannelMode(QProcess::MergedChannels);
    p.start(QStringLiteral(ATLAS_CLI_PATH), args);
    CliResult r;
    if (!p.waitForStarted(10000))
        return r;
    if (!stdinText.isEmpty())
        p.write(stdinText);
    p.closeWriteChannel();
    r.finished = p.waitForFinished(30000);
    if (!r.finished)
        p.kill();
    r.exitCode = p.exitStatus() == QProcess::NormalExit ? p.exitCode() : -1;
    r.out      = QString::fromLocal8Bit(p.readAll());
    return r;
}

QString example()
{
    return QFileInfo(QStringLiteral("../examples/scheduler/load_use_original.s")).absoluteFilePath();
}

int cycles(const QString &out)
{
    const auto m = QRegularExpression(QStringLiteral("Cycles\\s+->\\s+(\\d+)")).match(out);
    return m.hasMatch() ? m.captured(1).toInt() : -1;
}
} // namespace

TEST(CliSmoke, ABatchRunOnRv5HfFinishesIn11Cycles)
{
    const CliResult r = runCli({example(), QStringLiteral("--vm"), QStringLiteral("rv5-h-f")});
    ASSERT_TRUE(r.finished) << r.out.toStdString();
    EXPECT_EQ(r.exitCode, 0) << r.out.toStdString();
    EXPECT_TRUE(r.out.contains(QStringLiteral("Run completed."))) << r.out.toStdString();
    EXPECT_EQ(cycles(r.out), 11) << r.out.toStdString();
}

TEST(CliSmoke, ABatchRunOnRv5HnfFinishesIn14Cycles)
{
    const CliResult r = runCli({example(), QStringLiteral("--vm"), QStringLiteral("rv5-h-nf")});
    ASSERT_TRUE(r.finished) << r.out.toStdString();
    EXPECT_EQ(r.exitCode, 0) << r.out.toStdString();
    EXPECT_EQ(cycles(r.out), 14) << r.out.toStdString();
}

TEST(CliSmoke, EveryProcessorCompletesABatchRun)
{
    for (const char *vm : {"rvss", "rv5-nh-nf", "rv5-h-nf", "rv5-nh-f", "rv5-h-f"})
    {
        const CliResult r = runCli({example(), QStringLiteral("--vm"), QString::fromLatin1(vm)});
        ASSERT_TRUE(r.finished) << vm << "\n" << r.out.toStdString();
        EXPECT_EQ(r.exitCode, 0) << vm << "\n" << r.out.toStdString();
        EXPECT_TRUE(r.out.contains(QStringLiteral("Run completed."))) << vm;
        EXPECT_GT(cycles(r.out), 0) << vm;
    }
}

TEST(CliSmoke, TheReplLoadsAndRunsOnAPipeline)
{
    const QByteArray script = "load " + example().toLocal8Bit() + " --vm rv5-h-f\nrun\ninfo\nexit\n";
    const CliResult  r      = runCli({}, script);
    ASSERT_TRUE(r.finished) << r.out.toStdString();
    EXPECT_EQ(r.exitCode, 0) << r.out.toStdString();
    EXPECT_TRUE(QRegularExpression(QStringLiteral("Cycles:\\s+11\\b")).match(r.out).hasMatch())
        << r.out.toStdString();
}

// Phase 1b: an ebreak pauses a run like a breakpoint. Batch mode has no
// prompt to come back to, so it says so and goes on.
namespace
{
QString ebreakProgram(const QTemporaryDir &dir)
{
    const QString path = dir.filePath(QStringLiteral("ebreak.s"));
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly))
        return {};
    file.write("addi x5, x0, 7\n" // line 1
               "ebreak\n"         // line 2, PC 0x4
               "addi x6, x0, 9\n");
    return path;
}
const QString kEbreakLine = QStringLiteral("ebreak at line 2 (PC=0x4), continuing");
} // namespace

TEST(CliSmoke, ABatchRunGoesOnPastAnEbreakAndSaysSo)
{
    QTemporaryDir dir;
    const QString path = ebreakProgram(dir);
    ASSERT_FALSE(path.isEmpty());
    for (const char *vm : {"rvss", "rv5-nh-nf", "rv5-h-nf", "rv5-nh-f", "rv5-h-f"})
    {
        const CliResult r = runCli({path, QStringLiteral("--vm"), QString::fromLatin1(vm)});
        ASSERT_TRUE(r.finished) << vm << ": the run hung on the ebreak\n" << r.out.toStdString();
        EXPECT_EQ(r.exitCode, 0) << vm << "\n" << r.out.toStdString();
        EXPECT_EQ(r.out.count(kEbreakLine), 1) << vm << "\n" << r.out.toStdString();
        EXPECT_TRUE(r.out.contains(QStringLiteral("Run completed."))) << vm;
    }
}

// The REPL (known_issues 167): a pause ends `run` with a message and gives
// the prompt back; the next `run` goes on from there. Before, a breakpoint
// left `run` waiting for a resume nothing could send.
namespace
{
QString threeAddis(const QTemporaryDir &dir)
{
    const QString path = dir.filePath(QStringLiteral("three.s"));
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly))
        return {};
    file.write("addi x5, x0, 7\n"  // line 1
               "addi x6, x0, 8\n"  // line 2, PC 0x4
               "addi x7, x0, 9\n"); // line 3
    return path;
}

QStringList retiredCounts(const QString &out)
{
    QStringList counts;
    auto it = QRegularExpression(QStringLiteral("Instructions retired:\\s+(\\d+)")).globalMatch(out);
    while (it.hasNext())
        counts << it.next().captured(1);
    return counts;
}

/// The pause message, then a prompt: `run` returned.
bool promptFollows(const QString &out, const QString &message)
{
    const qsizetype at = out.indexOf(message);
    return at >= 0 && out.indexOf(QStringLiteral("atlas> "), at) > at;
}
} // namespace

TEST(CliSmoke, TheReplPausesOnAnEbreakAndRunGoesOn)
{
    QTemporaryDir dir;
    const QString path = ebreakProgram(dir);
    ASSERT_FALSE(path.isEmpty());
    const QString paused = QStringLiteral("Paused at ebreak (line 2)");
    for (const char *vm : {"rvss", "rv5-nh-nf", "rv5-h-nf", "rv5-nh-f", "rv5-h-f"})
    {
        const QByteArray script = "load " + path.toLocal8Bit() + " --vm " + vm +
                                  "\nrun\ninfo\nrun\ninfo\nexit\n";
        const CliResult r = runCli({}, script);
        ASSERT_TRUE(r.finished) << vm << ": the REPL hung\n" << r.out.toStdString();
        EXPECT_EQ(r.exitCode, 0) << vm << "\n" << r.out.toStdString();
        EXPECT_EQ(r.out.count(paused), 1) << vm << "\n" << r.out.toStdString();
        EXPECT_TRUE(promptFollows(r.out, paused)) << vm << "\n" << r.out.toStdString();
        EXPECT_FALSE(r.out.contains(kEbreakLine)) << vm << ": the REPL went on past it";
        // Paused after the ebreak retired; the second run finishes the program.
        EXPECT_EQ(retiredCounts(r.out), (QStringList{"2", "3"})) << vm << "\n"
                                                                 << r.out.toStdString();
    }
}

TEST(CliSmoke, TheReplPausesOnABreakpointAndRunGoesOn)
{
    QTemporaryDir dir;
    const QString path = threeAddis(dir);
    ASSERT_FALSE(path.isEmpty());
    const QString paused = QStringLiteral("Paused at breakpoint (line 2)");
    for (const char *vm : {"rvss", "rv5-nh-nf", "rv5-h-nf", "rv5-nh-f", "rv5-h-f"})
    {
        const QByteArray script = "load " + path.toLocal8Bit() + " --vm " + vm +
                                  "\nadd_breakpoint 2\nrun\ninfo\nrun\ninfo\nexit\n";
        const CliResult r = runCli({}, script);
        ASSERT_TRUE(r.finished) << vm << ": the REPL hung on the breakpoint\n"
                                << r.out.toStdString();
        EXPECT_EQ(r.exitCode, 0) << vm << "\n" << r.out.toStdString();
        EXPECT_EQ(r.out.count(paused), 1) << vm << "\n" << r.out.toStdString();
        EXPECT_TRUE(promptFollows(r.out, paused)) << vm << "\n" << r.out.toStdString();
        // Where the pause leaves the count depends on the model (a pipeline
        // pauses at fetch); the second run finishes the program on all.
        const QStringList counts = retiredCounts(r.out);
        ASSERT_EQ(counts.size(), 2) << vm << "\n" << r.out.toStdString();
        EXPECT_LT(counts[0].toInt(), 3) << vm;
        EXPECT_EQ(counts[1], QStringLiteral("3")) << vm << "\n" << r.out.toStdString();
    }
}

// known_issues 168: behind a jump, a pipeline pauses on a fetch the jump
// flushes, and says so; rvss never reaches the line.
TEST(CliSmoke, TheReplSaysABreakpointBehindAJumpMayBeFlushed)
{
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("jump.s"));
    {
        QFile file(path);
        ASSERT_TRUE(file.open(QIODevice::WriteOnly));
        file.write("jal x0, over\n"     // line 1
                   "addi x5, x0, 7\n"   // line 2: never runs
                   "over:\n"            // line 3
                   "addi x6, x0, 8\n"); // line 4
    }
    const QString risky =
        QStringLiteral("Paused at line 2 (fetched; may be flushed by the jump); 'run' goes on");
    for (const char *vm : {"rvss", "rv5-nh-nf", "rv5-h-nf", "rv5-nh-f", "rv5-h-f"})
    {
        const bool       pipeline = QByteArray(vm) != "rvss";
        const QByteArray script   = "load " + path.toLocal8Bit() + " --vm " + vm +
                                  "\nadd_breakpoint 2\nrun\n" + (pipeline ? "run\n" : "") +
                                  "info\nexit\n";
        const CliResult r = runCli({}, script);
        ASSERT_TRUE(r.finished) << vm << "\n" << r.out.toStdString();
        EXPECT_EQ(r.exitCode, 0) << vm << "\n" << r.out.toStdString();
        EXPECT_EQ(r.out.count(risky), pipeline ? 1 : 0) << vm << "\n" << r.out.toStdString();
        EXPECT_FALSE(r.out.contains(QStringLiteral("Paused at breakpoint")))
            << vm << "\n" << r.out.toStdString();
        // The jump and line 4 retired; line 2 never did.
        EXPECT_EQ(retiredCounts(r.out), QStringList{QStringLiteral("2")})
            << vm << "\n" << r.out.toStdString();
    }
}

// known_issues 168: the jump's target runs, so every model pauses there
// once, as at any breakpoint, and no pause says it may be flushed.
TEST(CliSmoke, TheReplPausesOnceAtAJumpTarget)
{
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("jump.s"));
    {
        QFile file(path);
        ASSERT_TRUE(file.open(QIODevice::WriteOnly));
        file.write("jal x0, over\n"     // line 1
                   "addi x5, x0, 7\n"   // line 2: never runs
                   "over:\n"            // line 3
                   "addi x6, x0, 8\n"); // line 4
    }
    const QString plain = QStringLiteral("Paused at breakpoint (line 4); 'run' goes on");
    for (const char *vm : {"rvss", "rv5-nh-nf", "rv5-h-nf", "rv5-nh-f", "rv5-h-f"})
    {
        const QByteArray script = "load " + path.toLocal8Bit() + " --vm " + vm +
                                  "\nadd_breakpoint 4\nrun\nrun\ninfo\nexit\n";
        const CliResult r = runCli({}, script);
        ASSERT_TRUE(r.finished) << vm << "\n" << r.out.toStdString();
        EXPECT_EQ(r.exitCode, 0) << vm << "\n" << r.out.toStdString();
        EXPECT_EQ(r.out.count(plain), 1) << vm << "\n" << r.out.toStdString();
        EXPECT_FALSE(r.out.contains(QStringLiteral("may be flushed")))
            << vm << "\n" << r.out.toStdString();
        EXPECT_EQ(retiredCounts(r.out), QStringList{QStringLiteral("2")})
            << vm << "\n" << r.out.toStdString();
    }
}

/**
 * @file gui_run_smoke_test.cpp
 * @brief Drive the real window's Run, Debug Run, Step, Undo, Redo, Stop and
 *        processor switch on the programs E1-E4 made runnable, on all five
 *        models.
 *
 * The Run abort (a CSR instruction indexing the profiler's type table out
 * of bounds) was in code that only the window reaches:
 * `MainWindow::run` -> `tryParseAndLoadProgram` -> `ProcessorManager::
 * loadProgram` -> `Profiler::setLineNumberToInstructionTypeMapping`
 * (`main_window.cpp:933`, `:911`; `processor_manager.cpp:139`). The engine
 * tests that ran the same CSR programs called the processor directly and
 * never passed through the profiler. This test goes through the window:
 * it types into the editor and triggers the window's own actions, offscreen.
 *
 * Every expected register value is worked out by hand from the ISA, in the
 * comment beside it, not copied from a run.
 *
 * Models without hazard detection (nh_nf, nh_f) get four nops after every
 * instruction. That is enough for any producer to reach writeback before
 * its consumer decodes, so the expected values are the same on all five.
 * nh_nf still cannot run li/la of a large value: it is one source line
 * that expands to a dependent chain the source cannot pad (known_issues
 * 77). Those two programs are checked only for finishing on nh_nf.
 *
 * The ecall read has no input path in the window. Nothing in src/ui calls
 * ProcessorManager::pushInput (known_issues 140), so the read waits until
 * Stop. That case checks the wait and the stop, not the read.
 */
#include "common/globals.h"
#include "processor/circuit_stage.h"
#include "processor/processor_types.h"
#include "ui/editor_tab/main_editor.h"
#include "ui/editor_tab/editor_tab.h"
#include "ui/main_window/main_window.h"
#include "ui/processor_tab/circuit_scene.h"
#include "ui/register_table/register_model.h"

#include <gtest/gtest.h>

#include <QAbstractItemModel>
#include <QAction>
#include <QApplication>
#include <QElapsedTimer>
#include <QFile>
#include <QGraphicsView>
#include <QLabel>
#include <QKeyEvent>
#include <QLineEdit>
#include <QMessageBox>
#include <QTimer>
#include <QPlainTextEdit>
#include <QSpinBox>
#include <QTemporaryDir>
#include <QTextBlock>
#include <QTextCursor>

#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <sstream>
#include <string>
#include <vector>

using namespace Atlas;

namespace
{
bool waitUntil(const std::function<bool()> &done, int ms = 15000)
{
    QElapsedTimer clock;
    clock.start();
    while (!done())
    {
        if (clock.elapsed() > ms)
            return false;
        QApplication::processEvents(QEventLoop::AllEvents, 10);
    }
    return true;
}

void spin(int ms)
{
    QElapsedTimer clock;
    clock.start();
    while (clock.elapsed() < ms)
        QApplication::processEvents(QEventLoop::AllEvents, 10);
}

bool hasHazardDetection(ProcessorType t)
{
    return t == ProcessorType::RVSS || t == ProcessorType::RV5Stage_H_NF ||
           t == ProcessorType::RV5Stage_H_F;
}

std::string modelName(ProcessorType t)
{
    switch (t)
    {
    case ProcessorType::RVSS: return "rvss";
    case ProcessorType::RV5Stage_NH_NF: return "nh_nf";
    case ProcessorType::RV5Stage_H_NF: return "h_nf";
    case ProcessorType::RV5Stage_NH_F: return "nh_f";
    case ProcessorType::RV5Stage_H_F: return "h_f";
    default: return "other";
    }
}

/// Four nops after every instruction line (not after labels, directives,
/// data or blank lines) on a model without hazard detection.
std::string padFor(ProcessorType t, const std::string &source)
{
    if (hasHazardDetection(t))
        return source;
    std::istringstream in(source);
    std::string        out, line;
    bool               inText = false;
    while (std::getline(in, line))
    {
        out += line + "\n";
        const auto first = line.find_first_not_of(" \t");
        if (first == std::string::npos)
            continue;
        const std::string body = line.substr(first);
        if (body.rfind(".text", 0) == 0)
            inText = true;
        else if (body.rfind(".data", 0) == 0)
            inText = false;
        if (!inText || body[0] == '.' || body[0] == '#' || body.back() == ':')
            continue;
        out += "    nop\n    nop\n    nop\n    nop\n";
    }
    return out;
}

struct Program
{
    const char *name;
    const char *source;
    /// GPR index -> expected 64-bit value.
    std::map<int, uint64_t> expected;
    /// False: nh_nf is only required to finish (a li/la chain).
    bool valuesOnNhNf = true;
};

// x-register numbers by ABI name, for the expectations.
constexpr int t1 = 6, a0 = 10, a1 = 11, a2 = 12, a3 = 13, a4 = 14, a7 = 17;

const std::vector<Program> &programs()
{
    static const std::vector<Program> p = {
        {"CrashProgram",
         // The program from the user's backtrace, line for line.
         ".text\n"
         "    li t0, 1\n"
         "    fcvt.s.w f1, t0\n"   // 1.0
         "    fcvt.s.w f2, x0\n"   // +0.0
         "    fdiv.s f3, f1, f2\n" // 1/+0 = +inf, raises DZ only
         "    fmv.x.w a0, f3\n"    // +inf single = 0x7F800000, sign bit 0
         "    csrrs a1, fflags, x0\n" // DZ is fflags bit 3 = 0x08
         "    fclass.s a3, f3\n"   // +inf is class bit 7 = 0x80
         "    csrwi frm, 1\n"
         "    csrr a2, frm\n",     // 1 (RTZ)
         // fflags accrue: the fmv.x.w between the fdiv and the read raises
         // nothing and clears nothing, so a1 is still DZ.
         {{a0, 0x7F800000u}, {a1, 0x08}, {a2, 1}, {a3, 0x80}}},
        {"DivByZeroRaisesDz",
         ".text\n"
         "    li t0, 1\n"
         "    fcvt.s.w f1, t0\n"   // 1.0
         "    fcvt.s.w f2, x0\n"   // +0.0
         "    fdiv.s f3, f1, f2\n" // 1/+0: DZ, fflags bit 3
         "    csrrs a1, fflags, x0\n", // 0x08
         {{a1, 0x08}}},
        {"EcallPrintThenExit",
         ".text\n"
         "    li a0, 42\n"
         "    li a7, 1\n"
         "    ecall\n"           // print_int 42
         "    li a0, 7\n"
         "    li a7, 10\n"
         "    ecall\n"           // exit: nothing after it runs
         "    li t1, 5\n",       // so t1 stays 0
         {{a0, 7}, {a7, 10}, {t1, 0}}},
        {"CsrForms",
         ".text\n"
         "    li t0, 2\n"
         "    csrrw t2, frm, t0\n"   // t2 = old frm 0; frm = 2
         "    csrr t3, frm\n"        // 2
         "    csrwi fflags, 5\n"     // fflags = 0b00101
         "    csrrs t4, fflags, x0\n"// 5
         "    csrw fflags, x0\n"
         "    csrr t5, fflags\n"     // 0
         "    csrrwi t6, frm, 0\n",  // t6 = 2; frm = 0
         {{7, 0}, {28, 2}, {29, 5}, {30, 0}, {31, 2}}},
        {"FclassAndNegativeDivByZero",
         ".text\n"
         "    fcvt.s.w f1, x0\n"     // +0.0
         "    fsgnjn.s f2, f1, f1\n" // -0.0
         "    fclass.s a0, f1\n"     // +0 is bit 4 = 0x10
         "    fclass.s a1, f2\n"     // -0 is bit 3 = 0x08
         "    li t0, -1\n"
         "    fcvt.s.w f3, t0\n"     // -1.0
         "    fdiv.s f4, f3, f1\n"   // -1/+0 = -inf
         "    fclass.s a2, f4\n"     // -inf is bit 0 = 0x01
         "    fmv.x.w a3, f4\n",     // 0xFF800000 sign-extended from bit 31
         {{a0, 0x10}, {a1, 0x08}, {a2, 0x01}, {a3, 0xFFFFFFFFFF800000ull}}},
        {"WordForms",
         ".text\n"
         "    li t0, 1\n"
         "    slli t0, t0, 31\n"     // 0x0000000080000000
         "    addw a0, t0, x0\n"     // low word 0x80000000 sign-extended
         "    addiw a1, t0, -1\n"    // 0x80000000 - 1 = 0x7FFFFFFF, bit 31 clear
         "    li t1, 1\n"
         "    li t2, 31\n"
         "    sllw a2, t1, t2\n"     // 1 << 31 = 0x80000000, sign-extended
         "    sraiw a3, a0, 4\n"     // 0x80000000 >>a 4 = 0xF8000000, sign-extended
         "    subw a4, x0, t1\n",    // -1
         {{a0, 0xFFFFFFFF80000000ull},
          {a1, 0x7FFFFFFFull},
          {a2, 0xFFFFFFFF80000000ull},
          {a3, 0xFFFFFFFFF8000000ull},
          {a4, 0xFFFFFFFFFFFFFFFFull}}},
        {"CallAndRet",
         ".text\n"
         "    call F\n"
         "    li a1, 2\n"            // runs after the return
         "    j END\n"
         "F:\n"
         "    li a0, 1\n"
         "    ret\n"
         "END:\n"
         "    addi a2, x0, 3\n",
         {{a0, 1}, {a1, 2}, {a2, 3}}},
        {"LiLargestPositiveWord",
         ".text\n"
         "    li a0, 0x7FFFFFFF\n",  // exactly 2^31 - 1 (known_issues 110)
         {{a0, 0x7FFFFFFFull}},
         false},
        {"LaOfADataLabel",
         ".data\n"
         "V: .word 0x1234\n"
         ".text\n"
         "    la t0, V\n"
         "    lw a0, 0(t0)\n",      // the word stored at V
         {{a0, 0x1234}},
         false},
    };
    return p;
}

const std::vector<ProcessorType> &allTypes()
{
    static const std::vector<ProcessorType> t = {
        ProcessorType::RVSS, ProcessorType::RV5Stage_NH_NF, ProcessorType::RV5Stage_H_NF,
        ProcessorType::RV5Stage_NH_F, ProcessorType::RV5Stage_H_F};
    return t;
}

/// A modal box (the window's QMessageBox::critical on an assemble error,
/// say) runs its own event loop and would hang an offscreen test. This
/// closes any modal it sees, every 50 ms, and keeps its text for the test
/// to fail on.
struct ModalCatcher
{
    QTimer      timer;
    QStringList seen;
    ModalCatcher()
    {
        QObject::connect(&timer, &QTimer::timeout, [this] {
            if (QWidget *modal = QApplication::activeModalWidget())
            {
                if (auto *box = qobject_cast<QMessageBox *>(modal))
                    seen << box->text();
                else
                    seen << modal->windowTitle();
                modal->close();
            }
        });
        timer.start(50);
    }
};

struct Window
{
    ModalCatcher  modals;
    MainWindow    window;
    Editor       *editor{nullptr};
    QAction      *run{nullptr};
    QAction      *debug{nullptr};
    QAction      *step{nullptr};
    QAction      *undo{nullptr};
    QAction      *redo{nullptr};
    QAction      *pause{nullptr}; // its text is "Pause" or "Resume"
    RegisterModel *registers{nullptr};

    Window()
    {
        window.resize(1200, 800);
        window.show();
        QApplication::processEvents();
        auto *tab = window.findChild<EditorTab *>();
        for (QPlainTextEdit *pane : tab->findChildren<QPlainTextEdit *>())
            if (!pane->isReadOnly())
                editor = static_cast<Editor *>(pane);
        for (QAction *a : window.findChildren<QAction *>(Qt::FindDirectChildrenOnly))
        {
            if (a->text() == "Run") run = a;
            if (a->text() == "Debug Run") debug = a;
            if (a->text() == "Step") step = a;
            if (a->text() == "Undo") undo = a;
            if (a->text() == "Redo") redo = a;
            if (a->text() == "Pause") pause = a;
        }
        registers = window.findChild<RegisterModel *>();
        // The step delay defaults to 1000 ms per cycle.
        for (QSpinBox *spinBox : window.findChildren<QSpinBox *>())
            if (spinBox->suffix() == " ms")
                spinBox->setValue(1);
    }

    bool ready() const { return editor && run && debug && step && undo && redo && registers; }

    void use(ProcessorType t)
    {
        window.processorChanged(t);
        QApplication::processEvents();
    }

    /// Run to the end. Finished = the window re-enabled Debug Run
    /// (runFinishedSlot, main_window.cpp:999).
    bool runToEnd(const std::string &source)
    {
        editor->setPlainText(QString::fromStdString(source));
        QApplication::processEvents();
        run->trigger();
        return waitUntil([this] { return debug->isEnabled() && run->text() == "Run"; });
    }

    bool stop()
    {
        if (run->text() != "Stop")
            return false;
        run->trigger();
        return waitUntil([this] { return debug->isEnabled(); });
    }

    uint64_t gpr(int index) const
    {
        const QString text =
            registers->data(registers->index(index, 2), Qt::DisplayRole).toString();
        bool ok = false;
        const uint64_t value = text.mid(2).toULongLong(&ok, 16); // "0x..." by default
        return ok ? value : 0xDEADBEEFDEADBEEFull;
    }

    std::vector<uint64_t> allGprs() const
    {
        std::vector<uint64_t> v;
        for (int i = 0; i < 32; ++i)
            v.push_back(gpr(i));
        return v;
    }
};

ProcessorType typeNamed(const std::string &name)
{
    for (ProcessorType t : allTypes())
        if (modelName(t) == name)
            return t;
    return ProcessorType::RVSS;
}

/// The model names, so that ctest's test names read "/h_f" rather than
/// "/4-byte object <04-00 00-00>".
std::vector<std::string> allModelNames()
{
    std::vector<std::string> names;
    for (ProcessorType t : allTypes())
        names.push_back(modelName(t));
    return names;
}

std::string paramName(const ::testing::TestParamInfo<std::string> &info)
{
    return info.param;
}
} // namespace

class GuiRunSmoke : public ::testing::TestWithParam<std::string>
{
};

TEST_P(GuiRunSmoke, EveryProgramRunsToTheEndWithTheRightRegisters)
{
    const ProcessorType type = typeNamed(GetParam());
    Window w;
    ASSERT_TRUE(w.ready());
    w.use(type);

    for (const Program &program : programs())
    {
        SCOPED_TRACE(std::string(program.name) + " on " + modelName(type));
        ASSERT_TRUE(w.runToEnd(padFor(type, program.source))) << "did not finish";
        if (type == ProcessorType::RV5Stage_NH_NF && !program.valuesOnNhNf)
            continue;
        for (const auto &[reg, value] : program.expected)
            EXPECT_EQ(w.gpr(reg), value) << "x" << reg;
    }
    EXPECT_TRUE(w.modals.seen.isEmpty()) << w.modals.seen.join(" | ").toStdString();
}

TEST_P(GuiRunSmoke, StepUndoRedoStopAndSwitch)
{
    const ProcessorType type = typeNamed(GetParam());
    Window w;
    ASSERT_TRUE(w.ready());
    w.use(type);

    // Debug Run the crash program: assemble, load (the profiler mapping
    // that aborted), paused.
    w.editor->setPlainText(QString::fromStdString(padFor(type, programs()[0].source)));
    QApplication::processEvents();
    w.debug->trigger();
    ASSERT_TRUE(waitUntil([&] { return w.step->isEnabled(); }));

    // Three steps: well short of the end on every model (the program is
    // nine instructions), so the step after them is an ordinary one.
    for (int i = 0; i < 3; ++i)
    {
        w.step->trigger();
        QApplication::processEvents();
    }
    spin(50);
    const auto before = w.allGprs();
    w.step->trigger();
    spin(50);
    w.undo->trigger();
    spin(50);
    EXPECT_EQ(w.allGprs(), before) << "Undo did not return the registers to before the step";
    w.redo->trigger();
    spin(50);
    ASSERT_TRUE(w.stop());

    // Switch to every other model and run the crash program to the end.
    for (ProcessorType next : allTypes())
    {
        if (next == type)
            continue;
        SCOPED_TRACE("switched to " + modelName(next));
        w.use(next);
        ASSERT_TRUE(w.runToEnd(padFor(next, programs()[0].source)));
        EXPECT_EQ(w.gpr(a0), 0x7F800000u);
        EXPECT_EQ(w.gpr(a1), 0x08u);
        EXPECT_EQ(w.gpr(a2), 1u);
        EXPECT_EQ(w.gpr(a3), 0x80u);
    }
    EXPECT_TRUE(w.modals.seen.isEmpty()) << w.modals.seen.join(" | ").toStdString();
}

TEST_P(GuiRunSmoke, AnEcallReadWaitsAndStopEndsIt)
{
    const ProcessorType type = typeNamed(GetParam());
    Window w;
    ASSERT_TRUE(w.ready());
    w.use(type);

    w.editor->setPlainText(QString::fromStdString(padFor(type, ".data\n"
                                                               "inbuf: .dword 0\n"
                                                               ".text\n"
                                                               "    li a0, 0\n"
                                                               "    la a1, inbuf\n"
                                                               "    li a2, 4\n"
                                                               "    li a7, 63\n"
                                                               "    ecall\n")));
    QApplication::processEvents();
    w.run->trigger();
    spin(500);
    // No input can be given from the window (known_issues 140), so it waits.
    EXPECT_EQ(w.run->text(), "Stop") << "the read did not wait for input";
    EXPECT_TRUE(w.stop()) << "Stop did not end a run waiting in an ecall read";
    EXPECT_TRUE(w.modals.seen.isEmpty()) << w.modals.seen.join(" | ").toStdString();
}

// ---------------------------------------------------------------------------
// U6 Part B: the end of a program keeps its state (known_issues 142; 67
// extended). Debug Run and Step to the end, then Undo/Redo, Step, Run again;
// Stop in the middle; an ecall exit. Same program on all five models,
// padded; register values by hand:
//   t0 = 5, t1 = t0 + 2 = 7, t2 = t0 + t1 = 12.
namespace
{
const char *kEndProgram = ".text\n"
                          "    addi t0, x0, 5\n"
                          "    nop\n    nop\n    nop\n    nop\n"
                          "    addi t1, t0, 2\n"
                          "    nop\n    nop\n    nop\n    nop\n"
                          "    add t2, t0, t1\n";
// a0 = 3, a7 = 10 (exit); t3 = 9 after the exit must never run.
const char *kExitProgram = ".text\n"
                           "    addi a0, x0, 3\n"
                           "    nop\n    nop\n    nop\n    nop\n"
                           "    addi a7, x0, 10\n"
                           "    nop\n    nop\n    nop\n    nop\n"
                           "    ecall\n"
                           "    addi t3, x0, 9\n";
constexpr int t0r = 5, t1r = 6, t2r = 7, t3r = 28;

QLabel *runStatus(MainWindow &window) { return window.findChild<QLabel *>("runStatusLabel"); }

/// Debug Run, then Step until the window goes idle. Returns the registers
/// before the step that ended it.
std::vector<uint64_t> debugStepToTheEnd(Window &w, const char *source)
{
    w.editor->setPlainText(QString::fromUtf8(source));
    QApplication::processEvents();
    w.debug->trigger();
    EXPECT_TRUE(waitUntil([&] { return w.step->isEnabled(); }));
    std::vector<uint64_t> beforeLast = w.allGprs(), previous = w.allGprs();
    for (int i = 0; i < 300 && w.run->text() == "Stop"; ++i)
    {
        beforeLast = previous;
        w.step->trigger();
        spin(15);
        previous = w.allGprs();
    }
    waitUntil([&] { return w.debug->isEnabled() && w.run->text() == "Run"; });
    return beforeLast;
}
} // namespace

TEST_P(GuiRunSmoke, SteppedToTheEndTheWindowKeepsTheFinalState)
{
    Window w;
    ASSERT_TRUE(w.ready());
    w.use(typeNamed(GetParam()));

    const auto beforeLast = debugStepToTheEnd(w, kEndProgram);
    ASSERT_EQ(w.run->text(), "Run") << "the stepped program never ended";
    EXPECT_EQ(w.gpr(t0r), 5u);
    EXPECT_EQ(w.gpr(t1r), 7u);
    EXPECT_EQ(w.gpr(t2r), 12u) << "the final state was wiped on the step that produced it";
    QLabel *status = runStatus(w.window);
    ASSERT_NE(status, nullptr) << "no status label named runStatusLabel";
    EXPECT_EQ(status->text(), "Program finished");
    EXPECT_FALSE(w.step->isEnabled()) << "Step is still offered after the end";

    const auto atEnd = w.allGprs();
    ASSERT_TRUE(w.undo->isEnabled());
    w.undo->trigger();
    spin(50);
    EXPECT_EQ(w.allGprs(), beforeLast) << "Undo after the end";
    w.redo->trigger();
    spin(50);
    EXPECT_EQ(w.allGprs(), atEnd) << "Redo after the Undo";

    // Run again from the end: a fresh run, the same result.
    w.run->trigger();
    ASSERT_TRUE(waitUntil([&] { return w.debug->isEnabled() && w.run->text() == "Run"; }));
    EXPECT_EQ(w.gpr(t2r), 12u);
    EXPECT_EQ(status->text(), "Program finished");
    EXPECT_TRUE(w.modals.seen.isEmpty()) << w.modals.seen.join(" | ").toStdString();
}

// Phase 1b: a Run pauses after an ebreak retires. The status bar says so in
// words no one takes for an editor breakpoint, and the ebreak's line is
// marked as the cause, though the PC has moved past it.
// t0 = 5 before the ebreak; t1 = 7 after it, only once resumed.
namespace
{
const char *kEbreakProgram = ".text\n"
                             "    addi t0, x0, 5\n" // line 2
                             "    ebreak\n"         // line 3
                             "    addi t1, x0, 7\n"; // line 4
}

TEST_P(GuiRunSmoke, ARunPausesOnAnEbreakAndNamesItsLine)
{
    Window w;
    ASSERT_TRUE(w.ready());
    ASSERT_NE(w.pause, nullptr) << "no Pause action";
    w.use(typeNamed(GetParam()));
    w.editor->setPlainText(QString::fromUtf8(kEbreakProgram));
    QApplication::processEvents();
    w.run->trigger();
    ASSERT_TRUE(waitUntil([&] { return w.pause->text() == "Resume"; }))
        << "the run never paused on the ebreak";
    spin(50);

    QLabel *status = runStatus(w.window);
    ASSERT_NE(status, nullptr);
    EXPECT_EQ(status->text(), "Paused at ebreak (line 3)");
    std::string highlights;
    bool marked = false;
    for (const auto &[line, label] : w.editor->linesToHighlight())
    {
        highlights += std::to_string(line) + ":" + label + " ";
        marked = marked || (line == 3 && label == "ebreak");
    }
    EXPECT_TRUE(marked) << "the ebreak's line is not marked; highlights: " << highlights;
    EXPECT_EQ(w.gpr(t0r), 5u);
    EXPECT_EQ(w.gpr(t1r), 0u) << "an instruction after the ebreak ran before the pause";

    w.pause->trigger(); // Resume
    EXPECT_NE(status->text(), "Paused at ebreak (line 3)") << "Resume left the ebreak status";
    ASSERT_TRUE(waitUntil([&] { return w.debug->isEnabled() && w.run->text() == "Run"; }));
    EXPECT_EQ(w.gpr(t1r), 7u);
    EXPECT_EQ(status->text(), "Program finished");
    EXPECT_TRUE(w.modals.seen.isEmpty()) << w.modals.seen.join(" | ").toStdString();
}

// The pause status says where the run stopped. Undo moves the processor
// away from there, as Step does, so it puts back the status the run had.
TEST_P(GuiRunSmoke, UndoAfterAnEbreakPausePutsTheRunStatusBack)
{
    Window w;
    ASSERT_TRUE(w.ready());
    ASSERT_NE(w.pause, nullptr) << "no Pause action";
    w.use(typeNamed(GetParam()));
    w.editor->setPlainText(QString::fromUtf8(kEbreakProgram));
    QApplication::processEvents();
    QLabel *status = runStatus(w.window);
    ASSERT_NE(status, nullptr);
    w.run->trigger();
    ASSERT_TRUE(waitUntil([&] { return w.pause->text() == "Resume"; }))
        << "the run never paused on the ebreak";
    spin(50);
    ASSERT_EQ(status->text().toStdString(), "Paused at ebreak (line 3)");

    ASSERT_TRUE(w.undo->isEnabled());
    w.undo->trigger();
    spin(50);
    EXPECT_EQ(status->text().toStdString(), "Running") << "Undo left the pause status";
    w.redo->trigger();
    spin(50);
    EXPECT_EQ(status->text().toStdString(), "Running") << "after Redo";

    w.pause->trigger(); // Resume
    ASSERT_TRUE(waitUntil([&] { return w.debug->isEnabled() && w.run->text() == "Run"; }));
    EXPECT_EQ(w.gpr(t1r), 7u);
    EXPECT_EQ(status->text().toStdString(), "Program finished");
    EXPECT_TRUE(w.modals.seen.isEmpty()) << w.modals.seen.join(" | ").toStdString();
}

// known_issues 168: on a pipeline, a breakpoint behind a taken branch pauses
// when its instruction is fetched, though the branch then flushes it; rvss
// never reaches it. The status says the instruction may be flushed.
namespace
{
const char *kBranchOverProgram = ".text\n"
                                 "    beq x0, x0, over\n" // line 2
                                 "    addi t0, x0, 5\n"   // line 3: never runs
                                 "over:\n"
                                 "    addi t2, x0, 7\n"; // line 5
}

TEST_P(GuiRunSmoke, ABreakpointBehindATakenBranchSaysItMayBeFlushed)
{
    const QString risky = QStringLiteral("Paused at line 3 (fetched; may be flushed by the branch)");
    Window w;
    ASSERT_TRUE(w.ready());
    ASSERT_NE(w.pause, nullptr) << "no Pause action";
    w.use(typeNamed(GetParam()));
    w.editor->setPlainText(QString::fromUtf8(kBranchOverProgram));
    w.editor->setBreakpoints({3});
    QApplication::processEvents();
    QLabel *status = runStatus(w.window);
    ASSERT_NE(status, nullptr);
    w.run->trigger();
    if (typeNamed(GetParam()) != ProcessorType::RVSS)
    {
        ASSERT_TRUE(waitUntil([&] { return w.pause->text() == "Resume"; }))
            << "the run never paused on line 3";
        spin(50);
        EXPECT_EQ(status->text(), risky);
        w.pause->trigger(); // Resume
        EXPECT_NE(status->text(), risky) << "Resume left the pause status";
    }
    ASSERT_TRUE(waitUntil([&] { return w.debug->isEnabled() && w.run->text() == "Run"; }));
    EXPECT_EQ(status->text(), "Program finished");
    EXPECT_EQ(w.gpr(t0r), 0u) << "line 3 ran";
    EXPECT_EQ(w.gpr(t2r), 7u);
    EXPECT_TRUE(w.modals.seen.isEmpty()) << w.modals.seen.join(" | ").toStdString();
}

// known_issues 170: the window assembles the expanded text, so the VM's
// breakpoint lines are expanded lines. A breakpoint after a custom
// pseudo-instruction that expands to two lines paused one instruction
// early, on the pseudo-instruction's second line.
namespace
{
const char *kTwoLinePseudo =
    R"json({ "two": { "args": ["r1", "r2"], "expansion": ["addi r1, x0, 1", "addi r2, x0, 2"] } })json";
const char *kAfterAPseudoProgram = ".text\n"
                                   "    two t0, t3\n"     // line 2: expanded lines 2 and 3
                                   "    addi t1, x0, 5\n" // line 3: expanded line 4
                                   "    addi t2, x0, 6\n"; // line 4: expanded line 5

/// Points the expander at a file of the test's own while in scope, as
/// pseudo_inst_test.cpp does.
struct CustomPseudoFile
{
    QTemporaryDir         dir;
    std::filesystem::path saved = globals::custom_pseudo_instructions_file_path;
    explicit CustomPseudoFile(const QByteArray &json)
    {
        globals::custom_pseudo_instructions_file_path =
            std::filesystem::path(dir.path().toStdString()) / "custom_pseudo_instructions.json";
        QFile file(dir.filePath(QStringLiteral("custom_pseudo_instructions.json")));
        written = dir.isValid() && file.open(QIODevice::WriteOnly) && file.write(json) == json.size();
    }
    ~CustomPseudoFile() { globals::custom_pseudo_instructions_file_path = saved; }
    bool written{false};
};
} // namespace

TEST_P(GuiRunSmoke, ABreakpointAfterAMultiLinePseudoInstructionPausesOnItsOwnLine)
{
    const CustomPseudoFile pseudo(kTwoLinePseudo);
    ASSERT_TRUE(pseudo.written);
    const bool rvss = typeNamed(GetParam()) == ProcessorType::RVSS;
    Window w;
    ASSERT_TRUE(w.ready());
    ASSERT_NE(w.pause, nullptr) << "no Pause action";
    // Editor has no Q_OBJECT; the Window helper casts its pane the same way.
    auto *expanded =
        static_cast<Editor *>(w.window.findChild<QPlainTextEdit *>("expandedTextEdit"));
    ASSERT_NE(expanded, nullptr);
    w.use(typeNamed(GetParam()));
    w.editor->setPlainText(QString::fromUtf8(kAfterAPseudoProgram));
    w.editor->setBreakpoints({3});
    QApplication::processEvents();
    w.run->trigger();
    ASSERT_TRUE(waitUntil([&] { return w.pause->text() == "Resume"; }))
        << "the run never paused on line 3";
    spin(50);

    // The instruction the run stopped before - next to execute on rvss,
    // next to fetch on a pipeline - as the Expanded pane marks it.
    const std::string next  = rvss ? "." : "IF";
    int               pause = 0;
    for (const auto &[line, label] : expanded->linesToHighlight())
        if (label == next)
            pause = line;
    EXPECT_EQ(pause, 4) << "paused before expanded line " << pause
                        << ", not before line 3's instruction";
    if (rvss)
    {
        EXPECT_EQ(w.gpr(t3r), 2u) << "the pseudo-instruction's second line had not run";
        EXPECT_EQ(w.gpr(t1r), 0u) << "line 3 ran before its pause";
    }

    w.pause->trigger(); // Resume
    ASSERT_TRUE(waitUntil([&] { return w.debug->isEnabled() && w.run->text() == "Run"; }));
    EXPECT_EQ(w.gpr(t0r), 1u);
    EXPECT_EQ(w.gpr(t3r), 2u);
    EXPECT_EQ(w.gpr(t1r), 5u);
    EXPECT_EQ(w.gpr(t2r), 6u);
    EXPECT_TRUE(w.modals.seen.isEmpty()) << w.modals.seen.join(" | ").toStdString();
}

// known_issues 171: the window assembles the expanded text, so the lines the
// VM reports - a pause, each stage's line, a run error - are expanded lines.
// The Input pane, the status bar and the editor cursor's stage selection must
// use the lines the user wrote; only the Expanded pane keeps expanded lines.
namespace
{
/// The line `label` marks in `pane`, or 0.
int markedLine(const Editor *pane, const std::string &label)
{
    int found = 0;
    for (const auto &[line, mark] : pane->linesToHighlight())
        if (mark == label)
            found = line;
    return found;
}

const char *kEbreakAfterAPseudoProgram = ".text\n"
                                         "    two t0, t3\n"     // line 2: expanded lines 2 and 3
                                         "    ebreak\n"         // line 3: expanded line 4
                                         "    addi t1, x0, 5\n"; // line 4: expanded line 5
} // namespace

TEST_P(GuiRunSmoke, APauseAfterAMultiLinePseudoInstructionMarksTheLineYouWrote)
{
    const CustomPseudoFile pseudo(kTwoLinePseudo);
    ASSERT_TRUE(pseudo.written);
    const bool rvss = typeNamed(GetParam()) == ProcessorType::RVSS;
    Window w;
    ASSERT_TRUE(w.ready());
    ASSERT_NE(w.pause, nullptr) << "no Pause action";
    auto *expanded =
        static_cast<Editor *>(w.window.findChild<QPlainTextEdit *>("expandedTextEdit"));
    ASSERT_NE(expanded, nullptr);
    w.use(typeNamed(GetParam()));
    w.editor->setPlainText(QString::fromUtf8(kAfterAPseudoProgram));
    w.editor->setBreakpoints({3});
    QApplication::processEvents();
    w.run->trigger();
    ASSERT_TRUE(waitUntil([&] { return w.pause->text() == "Resume"; }))
        << "the run never paused on line 3";
    spin(50);

    const std::string next = rvss ? "." : "IF";
    EXPECT_EQ(markedLine(w.editor, next), 3) << "the Input pane marks an expanded line";
    EXPECT_EQ(markedLine(expanded, next), 4) << "the Expanded pane keeps expanded lines";

    w.pause->trigger(); // Resume
    ASSERT_TRUE(waitUntil([&] { return w.debug->isEnabled() && w.run->text() == "Run"; }));
    EXPECT_TRUE(w.modals.seen.isEmpty()) << w.modals.seen.join(" | ").toStdString();
}

TEST_P(GuiRunSmoke, AnEbreakAfterAMultiLinePseudoInstructionNamesTheLineYouWrote)
{
    const CustomPseudoFile pseudo(kTwoLinePseudo);
    ASSERT_TRUE(pseudo.written);
    Window w;
    ASSERT_TRUE(w.ready());
    ASSERT_NE(w.pause, nullptr) << "no Pause action";
    w.use(typeNamed(GetParam()));
    w.editor->setPlainText(QString::fromUtf8(kEbreakAfterAPseudoProgram));
    QApplication::processEvents();
    w.run->trigger();
    ASSERT_TRUE(waitUntil([&] { return w.pause->text() == "Resume"; }))
        << "the run never paused on the ebreak";
    spin(50);

    QLabel *status = runStatus(w.window);
    ASSERT_NE(status, nullptr);
    EXPECT_EQ(status->text().toStdString(), "Paused at ebreak (line 3)");
    EXPECT_EQ(markedLine(w.editor, "ebreak"), 3);

    w.pause->trigger(); // Resume
    ASSERT_TRUE(waitUntil([&] { return w.debug->isEnabled() && w.run->text() == "Run"; }));
    EXPECT_EQ(w.gpr(t1r), 5u);
    EXPECT_TRUE(w.modals.seen.isEmpty()) << w.modals.seen.join(" | ").toStdString();
}

TEST_P(GuiRunSmoke, TheCursorOnALineAfterAMultiLinePseudoInstructionSelectsItsStage)
{
    if (typeNamed(GetParam()) == ProcessorType::RVSS)
        GTEST_SKIP() << "the single-cycle processor has no stages to select";
    const CustomPseudoFile pseudo(kTwoLinePseudo);
    ASSERT_TRUE(pseudo.written);
    Window w;
    ASSERT_TRUE(w.ready());
    ASSERT_NE(w.pause, nullptr) << "no Pause action";
    w.use(typeNamed(GetParam()));
    w.editor->setPlainText(QString::fromUtf8(kAfterAPseudoProgram));
    w.editor->setBreakpoints({3});
    QApplication::processEvents();
    w.run->trigger();
    ASSERT_TRUE(waitUntil([&] { return w.pause->text() == "Resume"; }))
        << "the run never paused on line 3";
    spin(50);

    // Paused with line 3's instruction in IF and the pseudo-instruction's
    // second line (expanded line 3) in ID.
    CircuitScene *scene = nullptr;
    for (QGraphicsView *view : w.window.findChildren<QGraphicsView *>())
        if (auto *candidate = dynamic_cast<CircuitScene *>(view->scene()))
            scene = candidate;
    ASSERT_NE(scene, nullptr) << "no circuit scene";
    QTextCursor cursor(w.editor->document()->findBlockByNumber(2)); // line 3
    w.editor->setTextCursor(cursor);
    QApplication::processEvents();
    EXPECT_EQ(int(scene->selectedStages()), int(stageBit(WireStage::IF)))
        << "line 3 selected the stage of expanded line 3";

    w.pause->trigger(); // Resume
    ASSERT_TRUE(waitUntil([&] { return w.debug->isEnabled() && w.run->text() == "Run"; }));
    EXPECT_TRUE(w.modals.seen.isEmpty()) << w.modals.seen.join(" | ").toStdString();
}

TEST_P(GuiRunSmoke, UndoIsNotOfferedWhileARunIsGoing)
{
    // After a finished program Undo and Redo are offered (142). Starting the
    // next Run must take them back: Undo on the UI thread under a running
    // worker is the collision known_issues 62 is about. Found by the
    // transcript gate in U6 (rows 04-run-again, 05-stopped, 06-after-stop).
    Window w;
    ASSERT_TRUE(w.ready());
    w.use(typeNamed(GetParam()));
    ASSERT_TRUE(w.runToEnd(kEndProgram));
    ASSERT_TRUE(w.undo->isEnabled()) << "a finished program should offer Undo";
    w.run->trigger(); // a fresh Run
    EXPECT_FALSE(w.undo->isEnabled()) << "Undo is offered while the Run is going";
    EXPECT_FALSE(w.redo->isEnabled()) << "Redo is offered while the Run is going";
    ASSERT_TRUE(waitUntil([&] { return w.debug->isEnabled() && w.run->text() == "Run"; }));
    EXPECT_TRUE(w.undo->isEnabled()) << "the finished Run should offer Undo again";
}

TEST_P(GuiRunSmoke, AStoppedRunIsNotAFinishedOne)
{
    Window w;
    ASSERT_TRUE(w.ready());
    w.use(typeNamed(GetParam()));
    w.editor->setPlainText(QString::fromUtf8(kEndProgram));
    QApplication::processEvents();
    w.debug->trigger();
    ASSERT_TRUE(waitUntil([&] { return w.step->isEnabled(); }));
    for (int i = 0; i < 3; ++i)
    {
        w.step->trigger();
        spin(15);
    }
    ASSERT_TRUE(w.stop()) << "Stop in the middle did not return the window to idle";
    QLabel *status = runStatus(w.window);
    ASSERT_NE(status, nullptr);
    EXPECT_EQ(status->text(), "Stopped");
}

TEST_P(GuiRunSmoke, ASteppedExitKeepsItsStateToo)
{
    Window w;
    ASSERT_TRUE(w.ready());
    w.use(typeNamed(GetParam()));
    debugStepToTheEnd(w, kExitProgram);
    ASSERT_EQ(w.run->text(), "Run");
    EXPECT_EQ(w.gpr(10), 3u);
    EXPECT_EQ(w.gpr(17), 10u);
    EXPECT_EQ(w.gpr(t3r), 0u) << "an instruction after the exit ran";
    QLabel *status = runStatus(w.window);
    ASSERT_NE(status, nullptr);
    EXPECT_EQ(status->text(), "Program finished");
}

// ---------------------------------------------------------------------------
// U6 Part C: the Output panel (known_issues 140). Found by object name:
// "programOutput" (read-only text), "programInput" (the line a read asks
// for). The programs are padded per model with padFor(); values by hand:
//   print_int 42, then print_string "hi" at 0x10000000 (the data section's
//   first byte, config.h:37): the panel reads exactly "42hi".
//   read fd 0 into 0x10000000, length 8, the user types "7": a0 = 1 (bytes
//   read), and the doubleword there is '7' = 0x37 followed by zeros.
namespace
{
const char *kPrintProgram = ".data\n"
                            "msg: .string \"hi\"\n"
                            ".text\n"
                            "    addi a0, x0, 42\n"
                            "    addi a7, x0, 1\n"
                            "    ecall\n"
                            "    lui a0, 0x10000\n"
                            "    addi a7, x0, 4\n"
                            "    ecall\n";
const char *kReadProgram = ".data\n"
                           "buf: .dword 0\n"
                           ".text\n"
                           "    lui a1, 0x10000\n"
                           "    addi a0, x0, 0\n"
                           "    addi a2, x0, 8\n"
                           "    addi a7, x0, 63\n"
                           "    ecall\n"
                           "    ld t0, 0(a1)\n";

QPlainTextEdit *outputText(MainWindow &w) { return w.findChild<QPlainTextEdit *>("programOutput"); }
QLineEdit      *inputLine(MainWindow &w) { return w.findChild<QLineEdit *>("programInput"); }

bool inputOffered(MainWindow &w)
{
    QLineEdit *line = inputLine(w);
    return line && line->isEnabled();
}

void typeAndEnter(QLineEdit *line, const QString &text)
{
    line->setText(text);
    // Return as a key event, the way a user presses it (no QtTest link).
    QKeyEvent press(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
    QApplication::sendEvent(line, &press);
    QKeyEvent release(QEvent::KeyRelease, Qt::Key_Return, Qt::NoModifier);
    QApplication::sendEvent(line, &release);
    QApplication::processEvents();
}
} // namespace

TEST_P(GuiRunSmoke, PrintsShowInTheOutputPanel)
{
    Window w;
    ASSERT_TRUE(w.ready());
    const ProcessorType type = typeNamed(GetParam());
    w.use(type);
    ASSERT_TRUE(w.runToEnd(padFor(type, kPrintProgram)));
    QPlainTextEdit *out = outputText(w.window);
    ASSERT_NE(out, nullptr) << "no Output panel (programOutput)";
    waitUntil([&] { return out->toPlainText() == "42hi"; }, 2000);
    EXPECT_EQ(out->toPlainText().toStdString(), "42hi");
    EXPECT_TRUE(out->isReadOnly());

    // A second Run clears the panel first: still exactly one "42hi".
    ASSERT_TRUE(w.runToEnd(padFor(type, kPrintProgram)));
    waitUntil([&] { return out->toPlainText() == "42hi"; }, 2000);
    EXPECT_EQ(out->toPlainText().toStdString(), "42hi") << "the panel was not cleared on re-Run";
}

TEST_P(GuiRunSmoke, ARunReadTakesTheLineTypedIntoThePanel)
{
    Window w;
    ASSERT_TRUE(w.ready());
    const ProcessorType type = typeNamed(GetParam());
    w.use(type);
    w.editor->setPlainText(QString::fromStdString(padFor(type, kReadProgram)));
    QApplication::processEvents();
    w.run->trigger();
    ASSERT_TRUE(waitUntil([&] { return inputOffered(w.window); }, 5000))
        << "the panel never offered an input line";
    typeAndEnter(inputLine(w.window), "7");
    ASSERT_TRUE(waitUntil([&] { return w.debug->isEnabled() && w.run->text() == "Run"; }));
    EXPECT_EQ(w.gpr(10), 1u) << "a0 is the number of bytes read";
    EXPECT_EQ(w.gpr(5), 0x37u) << "t0 is the doubleword the read wrote";
    EXPECT_FALSE(inputOffered(w.window)) << "the input line stayed open after the read";
}

TEST_P(GuiRunSmoke, StopWhileARunWaitsForInputReturnsToIdle)
{
    Window w;
    ASSERT_TRUE(w.ready());
    const ProcessorType type = typeNamed(GetParam());
    w.use(type);
    w.editor->setPlainText(QString::fromStdString(padFor(type, kReadProgram)));
    QApplication::processEvents();
    w.run->trigger();
    ASSERT_TRUE(waitUntil([&] { return inputOffered(w.window); }, 5000));
    EXPECT_TRUE(w.stop());
    EXPECT_FALSE(inputOffered(w.window)) << "the input line stayed open after Stop";
}

TEST_P(GuiRunSmoke, SteppingOntoAReadAsksForInputInsteadOfFreezing)
{
    Window w;
    ASSERT_TRUE(w.ready());
    const ProcessorType type = typeNamed(GetParam());
    w.use(type);
    w.editor->setPlainText(QString::fromStdString(padFor(type, kReadProgram)));
    QApplication::processEvents();
    w.debug->trigger();
    ASSERT_TRUE(waitUntil([&] { return w.step->isEnabled(); }));
    // Before the fix this loop never comes back: the step that serves the
    // read blocks the UI thread waiting for input nobody can type.
    for (int i = 0; i < 200 && !inputOffered(w.window) && w.run->text() == "Stop"; ++i)
    {
        w.step->trigger();
        spin(10);
    }
    ASSERT_TRUE(inputOffered(w.window)) << "stepping onto the read did not ask for input";
    typeAndEnter(inputLine(w.window), "7");
    for (int i = 0; i < 200 && w.run->text() == "Stop"; ++i)
    {
        w.step->trigger();
        spin(10);
    }
    waitUntil([&] { return w.debug->isEnabled() && w.run->text() == "Run"; });
    EXPECT_EQ(w.gpr(10), 1u);
    EXPECT_EQ(w.gpr(5), 0x37u);
}

INSTANTIATE_TEST_SUITE_P(AllModels, GuiRunSmoke, ::testing::ValuesIn(allModelNames()), paramName);

// A Step that would serve a read with no input waits for the line, and runs
// when it is entered. Like any other step, it puts back the status the run
// had before the pause. Only rvss gets here straight from a pause: after an
// ebreak a pipeline refetches the ecall, and the plain steps that bring it to
// writeback put the status back first.
TEST(GuiRunStatus, AStepHeldForInputPutsTheRunStatusBack)
{
    const char *program = ".data\n"
                          "buf: .dword 0\n"
                          ".text\n"
                          "    lui a1, 0x10000\n"
                          "    addi a0, x0, 0\n"
                          "    addi a2, x0, 8\n"
                          "    addi a7, x0, 63\n"
                          "    ebreak\n" // line 8
                          "    ecall\n"
                          "    ld t0, 0(a1)\n";
    Window w;
    ASSERT_TRUE(w.ready());
    ASSERT_NE(w.pause, nullptr) << "no Pause action";
    w.use(ProcessorType::RVSS);
    w.editor->setPlainText(QString::fromUtf8(program));
    QApplication::processEvents();
    QLabel *status = runStatus(w.window);
    ASSERT_NE(status, nullptr);
    w.run->trigger();
    ASSERT_TRUE(waitUntil([&] { return w.pause->text() == "Resume"; }))
        << "the run never paused on the ebreak";
    spin(50);
    ASSERT_EQ(status->text().toStdString(), "Paused at ebreak (line 8)");

    w.step->trigger(); // the read: it asks for the line instead
    ASSERT_TRUE(waitUntil([&] { return inputOffered(w.window); }))
        << "the step onto the read did not ask for input";
    EXPECT_EQ(status->text().toStdString(), "Paused at ebreak (line 8)") << "nothing has run yet";
    typeAndEnter(inputLine(w.window), "7");
    spin(50);
    EXPECT_EQ(w.gpr(10), 1u) << "the held step did not serve the read";
    EXPECT_EQ(status->text().toStdString(), "Running") << "the held step left the pause status";

    w.pause->trigger(); // Resume
    ASSERT_TRUE(waitUntil([&] { return w.debug->isEnabled() && w.run->text() == "Run"; }));
    EXPECT_EQ(w.gpr(5), 0x37u);
    EXPECT_EQ(status->text().toStdString(), "Program finished");
}

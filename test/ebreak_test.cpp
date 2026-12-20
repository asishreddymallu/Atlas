// ebreak (known_issues 120, and the Phase 1b pause).
//
// It assembled to 0x00001073 (funct3 001), which every model executed as
// csrrw x0, 0x000, x0. The spec word is 0x00100073: SYSTEM, funct3 0, imm 1.
// With the right word it shares funct3 0 with ecall, so the models must tell
// them apart by imm: ebreak is never served as a syscall.
//
// Since Phase 1b an ebreak pauses a Run like a breakpoint, after it retires:
// the instructions before it are done, the ones after it are not, and the PC
// is past it. The pipelines serve it at writeback and flush and refetch like
// ecall. A DebugRun() stops after it with VM_BREAKPOINT_HIT. The latest
// step's ebreak is EbreakRetiredPc(), which the window marks and names.

#include <gtest/gtest.h>

#include <QObject>

#include <atomic>
#include <chrono>
#include <future>
#include <memory>
#include <optional>
#include <sstream>
#include <string>
#include <thread>
#include <type_traits>
#include <vector>

#include "assembler/assembler.h"
#include "common/instructions.h"
#include "processor/execution_trace.h"
#include "processor/processor_base.h"
#include "processor/rv5s/rv5s_processor_h_f.h"
#include "processor/rv5s/rv5s_processor_h_nf.h"
#include "processor/rv5s/rv5s_processor_nh_f.h"
#include "processor/rv5s/rv5s_processor_nh_nf.h"
#include "processor/rvss/rvss_processor.h"
#include "utils/utils.h"

namespace
{

Atlas::AssembledProgram assembleSource(const std::string &source)
{
    std::istringstream stream(source);
    return Atlas::assemble(stream);
}

template <typename VmType>
std::unique_ptr<VmType> runSource(const std::string &source)
{
    Atlas::setupVmStateDirectory();
    auto vm = std::make_unique<VmType>();
    vm->LoadProgram(assembleSource(source));
    vm->DebugRun();
    return vm;
}

/// Loaded and ready for Run(): no breakpoints, no step delay.
template <typename VmType>
std::unique_ptr<VmType> load(const std::string &source)
{
    Atlas::setupVmStateDirectory();
    auto vm = std::make_unique<VmType>();
    vm->LoadProgram(assembleSource(source));
    vm->SetBreakpoints({}); // LoadProgram plants one at the end (known_issues 86)
    vm->step_delay_ = 0;
    return vm;
}

/// DebugRun() until the program ends: it stops after every ebreak now.
template <typename VmType>
std::unique_ptr<VmType> debugRunToTheEnd(const std::string &source)
{
    auto vm = load<VmType>(source);
    testing::internal::CaptureStdout();
    for (int i = 0; i < 20 && !vm->ProgramEnded(); ++i)
        vm->DebugRun();
    testing::internal::GetCapturedStdout();
    return vm;
}

/// Steps one cycle at a time to the end; the ebreak PC after each step.
std::vector<std::optional<uint64_t>> stepToTheEnd(Atlas::ProcessorBase &vm)
{
    std::vector<std::optional<uint64_t>> seen;
    testing::internal::CaptureStdout();
    for (int i = 0; i < 200; ++i)
    {
        const bool more = vm.StepAndNotify();
        seen.push_back(vm.EbreakRetiredPc());
        if (!more)
            break;
    }
    testing::internal::GetCapturedStdout();
    return seen;
}

/// Counts the pauses; `onPause` runs on the run thread, inside the emit.
struct PauseCounter
{
    std::atomic<int> count{0};
    template <typename Fn>
    PauseCounter(Atlas::ProcessorBase &vm, Fn onPause)
    {
        QObject::connect(&vm, &Atlas::ProcessorBase::processorPausedAtBreakpointSignal, &vm,
                         [this, onPause]()
                         {
                             ++count;
                             onPause();
                         },
                         Qt::DirectConnection);
    }
};

/// Run() on its own thread, as the window's worker runs it.
struct RunThread
{
    std::promise<void> done;
    std::future<void>  finished = done.get_future();
    std::thread        worker;
    explicit RunThread(Atlas::ProcessorBase &vm)
        : worker([this, &vm]()
                 {
                     vm.Run();
                     done.set_value();
                 })
    {
    }
    bool finishesWithin(std::chrono::milliseconds ms)
    {
        return finished.wait_for(ms) == std::future_status::ready;
    }
    ~RunThread()
    {
        if (worker.joinable())
            worker.join();
    }
};

using namespace std::chrono_literals;

// The ebreak is at PC 8. Nothing reads a register another instruction
// writes, so no model needs padding. a7 = 10 is the exit syscall: served as
// an ecall, the ebreak would end the program there.
const char *kPauseProgram = "li a7, 10\n"        // pc 0
                            "addi x5, x0, 7\n"   // pc 4
                            "ebreak\n"           // pc 8
                            "addi x6, x0, 9\n"   // pc 12
                            "addi x7, x0, 11\n"; // pc 16
constexpr uint64_t kEbreakPc = 8;

} // namespace

TEST(Ebreak, AssemblesToTheSpecWord)
{
    const Atlas::AssembledProgram program = assembleSource("ebreak\n");
    ASSERT_EQ(program.text_buffer.size(), 1u);
    EXPECT_EQ(program.text_buffer[0], 0x00100073u);
}

TEST(Ebreak, EcallIsUnchanged)
{
    const Atlas::AssembledProgram program = assembleSource("ecall\n");
    ASSERT_EQ(program.text_buffer.size(), 1u);
    EXPECT_EQ(program.text_buffer[0], 0x00000073u);
}

TEST(Ebreak, AssembledWordDisassemblesAsEbreak)
{
    const Atlas::AssembledProgram program = assembleSource("ebreak\n");
    ASSERT_EQ(program.text_buffer.size(), 1u);
    EXPECT_EQ(Atlas::instruction_set::disassemble(program.text_buffer[0]), "ebreak");
}

template <typename VmType>
class EbreakRuns : public ::testing::Test
{
};

using AllModels = ::testing::Types<Atlas::RVSSProcessor, Atlas::RV5StageProcessorHF,
                                   Atlas::RV5StageProcessorHNF, Atlas::RV5StageProcessorNHF,
                                   Atlas::RV5StageProcessorNHNF>;
TYPED_TEST_SUITE(EbreakRuns, AllModels);

// A Run pauses once, after the ebreak retires: the instructions before it
// are done, the ones after it are not, and the run waits there until it is
// resumed. Then it finishes the program.
TYPED_TEST(EbreakRuns, ARunPausesOnceAfterTheEbreakRetires)
{
    auto vm = load<TypeParam>(kPauseProgram);
    std::promise<void> pausedPromise;
    std::future<void>  paused = pausedPromise.get_future();
    PauseCounter       pauses(*vm, [&]() { pausedPromise.set_value(); });

    testing::internal::CaptureStdout();
    bool didPause = false, waited = false;
    uint64_t x5 = 0, x6 = 0, x7 = 0;
    std::optional<uint64_t> ebreakPc;
    std::string status;
    {
        RunThread run(*vm);
        didPause = paused.wait_for(5s) == std::future_status::ready;
        if (didPause)
        {
            // Parked in the pause: nothing changes under these reads.
            waited = !run.finishesWithin(200ms);
            x5 = vm->registers_.ReadGpr(5);
            x6 = vm->registers_.ReadGpr(6);
            x7 = vm->registers_.ReadGpr(7);
            ebreakPc = vm->EbreakRetiredPc();
            status = vm->output_status_;
        }
        vm->RequestResume();
        ASSERT_TRUE(run.finishesWithin(5s)) << "the run did not finish after Resume";
    }
    testing::internal::GetCapturedStdout();

    ASSERT_TRUE(didPause) << "the run never paused on the ebreak";
    EXPECT_TRUE(waited) << "the run went on without waiting for Resume";
    EXPECT_EQ(x5, 7u) << "the instruction before the ebreak was not done";
    EXPECT_EQ(x6, 0u) << "an instruction after the ebreak ran before the pause";
    EXPECT_EQ(x7, 0u);
    EXPECT_EQ(ebreakPc, std::optional<uint64_t>(kEbreakPc));
    EXPECT_EQ(status, "VM_BREAKPOINT_HIT");

    EXPECT_EQ(pauses.count, 1);
    EXPECT_EQ(vm->registers_.ReadGpr(6), 9u);
    EXPECT_EQ(vm->registers_.ReadGpr(7), 11u);
    EXPECT_EQ(vm->instructions_retired_, 5u);
    EXPECT_FALSE(vm->exit_cycle_.has_value()) << "the ebreak was served as an ecall";
    EXPECT_FALSE(vm->EbreakRetiredPc().has_value()) << "the next step did not clear it";
}

// rvss pauses with the PC on the instruction after the ebreak.
TYPED_TEST(EbreakRuns, TheSingleCyclePausesWithThePcPastTheEbreak)
{
    if constexpr (!std::is_same_v<TypeParam, Atlas::RVSSProcessor>)
    {
        GTEST_SKIP() << "a pipeline's PC is the fetch PC";
    }
    else
    {
        auto vm = load<TypeParam>(kPauseProgram);
        uint64_t pcAtPause = 0;
        PauseCounter pauses(*vm,
                            [&]()
                            {
                                pcAtPause = vm->program_counter_;
                                vm->RequestResume();
                            });
        testing::internal::CaptureStdout();
        {
            RunThread run(*vm);
            ASSERT_TRUE(run.finishesWithin(5s));
        }
        testing::internal::GetCapturedStdout();
        EXPECT_EQ(pauses.count, 1);
        EXPECT_EQ(pcAtPause, kEbreakPc + 4);
    }
}

// The headless DebugRun() stops after the ebreak, as rvss's stops at a
// breakpoint, and a second one finishes the program.
TYPED_TEST(EbreakRuns, DebugRunStopsAfterTheEbreakAndASecondOneFinishes)
{
    auto vm = load<TypeParam>(kPauseProgram);
    testing::internal::CaptureStdout();
    vm->DebugRun();
    const uint64_t x5 = vm->registers_.ReadGpr(5), x6 = vm->registers_.ReadGpr(6);
    const std::string status = vm->output_status_;
    const std::optional<uint64_t> ebreakPc = vm->EbreakRetiredPc();
    vm->DebugRun();
    testing::internal::GetCapturedStdout();

    EXPECT_EQ(x5, 7u);
    EXPECT_EQ(x6, 0u) << "DebugRun did not stop after the ebreak";
    EXPECT_EQ(status, "VM_BREAKPOINT_HIT");
    EXPECT_EQ(ebreakPc, std::optional<uint64_t>(kEbreakPc));
    EXPECT_EQ(vm->registers_.ReadGpr(6), 9u);
    EXPECT_EQ(vm->registers_.ReadGpr(7), 11u);
    EXPECT_EQ(vm->instructions_retired_, 5u);
    EXPECT_FALSE(vm->exit_cycle_.has_value());
}

// Stepping is not a run: nothing pauses, but the step that retires the
// ebreak says so, and the next one forgets it.
TYPED_TEST(EbreakRuns, SteppingMarksTheEbreakForOneStepAndDoesNotPause)
{
    auto vm = load<TypeParam>(kPauseProgram);
    PauseCounter pauses(*vm, []() {});
    const auto seen = stepToTheEnd(*vm);

    size_t marked = 0, at = 0;
    for (size_t i = 0; i < seen.size(); ++i)
    {
        if (seen[i])
        {
            ++marked;
            at = i;
            EXPECT_EQ(*seen[i], kEbreakPc);
        }
    }
    EXPECT_EQ(marked, 1u) << "exactly one step retires the ebreak";
    EXPECT_LT(at + 1, seen.size()) << "no step came after the ebreak's";
    EXPECT_EQ(pauses.count, 0) << "a manual step paused";
    EXPECT_EQ(vm->registers_.ReadGpr(6), 9u);
    EXPECT_EQ(vm->registers_.ReadGpr(7), 11u);
    EXPECT_EQ(vm->instructions_retired_, 5u);
}

// Undo back over the ebreak forgets it; stepping forward again retires it
// again and ends on the same machine as an uninterrupted run.
TYPED_TEST(EbreakRuns, UndoAcrossTheEbreakMatchesAnUninterruptedRun)
{
    auto straight = load<TypeParam>(kPauseProgram);
    const auto straightSeen = stepToTheEnd(*straight);
    size_t ebreakStep = 0;
    while (ebreakStep < straightSeen.size() && !straightSeen[ebreakStep])
        ++ebreakStep;
    ASSERT_LT(ebreakStep, straightSeen.size()) << "the ebreak never retired";

    auto vm = load<TypeParam>(kPauseProgram);
    Atlas::ProcessorBase *p = vm.get(); // StepAndNotify is public on the base
    testing::internal::CaptureStdout();
    for (size_t i = 0; i <= ebreakStep + 1; ++i)
        p->StepAndNotify();
    p->Undo();
    p->Undo();
    const std::optional<uint64_t> afterUndo = vm->EbreakRetiredPc();
    const uint64_t x5AfterUndo = vm->registers_.ReadGpr(5);
    testing::internal::GetCapturedStdout();
    const auto seen = stepToTheEnd(*vm);

    EXPECT_FALSE(afterUndo.has_value()) << "Undo kept the ebreak mark";
    EXPECT_EQ(x5AfterUndo, 7u);
    ASSERT_FALSE(seen.empty());
    EXPECT_EQ(seen.front(), std::optional<uint64_t>(kEbreakPc))
        << "re-executing the ebreak did not mark it again";
    for (int r = 0; r < 32; ++r)
        EXPECT_EQ(vm->registers_.ReadGpr(r), straight->registers_.ReadGpr(r)) << "x" << r;
    EXPECT_EQ(vm->cycle_s_, straight->cycle_s_);
    EXPECT_EQ(vm->instructions_retired_, straight->instructions_retired_);
}

// An ebreak that is the program's last instruction has nothing to pause
// before: the run ends as it would without it.
TYPED_TEST(EbreakRuns, AnEbreakAsTheLastInstructionEndsTheRunWithoutAPause)
{
    auto vm = load<TypeParam>("addi x5, x0, 7\n"
                              "ebreak\n");
    PauseCounter pauses(*vm, [&]() { vm->RequestResume(); });
    testing::internal::CaptureStdout();
    {
        RunThread run(*vm);
        ASSERT_TRUE(run.finishesWithin(5s));
    }
    testing::internal::GetCapturedStdout();
    EXPECT_EQ(pauses.count, 0);
    EXPECT_EQ(vm->registers_.ReadGpr(5), 7u);
    EXPECT_TRUE(vm->ProgramEnded());
    EXPECT_EQ(vm->instructions_retired_, 2u);
}

/// Runs to the end with the breakpoints at these source lines, resuming at
/// every pause; for each pause, whether it was the ebreak's.
template <typename VmType>
std::vector<bool> pausesWithBreakpoints(const std::vector<uint64_t> &lines)
{
    auto vm = load<VmType>(kPauseProgram);
    vm->SetBreakpoints(lines);
    std::vector<bool> wasEbreak;
    PauseCounter pauses(*vm,
                        [&]()
                        {
                            wasEbreak.push_back(vm->EbreakRetiredPc().has_value());
                            vm->RequestResume();
                        });
    testing::internal::CaptureStdout();
    bool finished = false;
    {
        RunThread run(*vm);
        finished = run.finishesWithin(5s);
    }
    testing::internal::GetCapturedStdout();
    EXPECT_TRUE(finished);
    EXPECT_EQ(vm->registers_.ReadGpr(7), 11u);
    return wasEbreak;
}

// A breakpoint where the ebreak left the run (the next instruction) does not
// pause again there. On a pipeline a breakpoint pauses when its instruction
// is FETCHED, so it has already paused once before the ebreak retired, on
// the fetch the ebreak's flush then discards - as after an ecall or a CSR
// instruction (known_issues, Phase 1b notes).
TYPED_TEST(EbreakRuns, ABreakpointWhereTheEbreakLeftTheRunDoesNotPauseAgain)
{
    const std::vector<bool> got = pausesWithBreakpoints<TypeParam>({4}); // line 4, PC 12
    if constexpr (std::is_same_v<TypeParam, Atlas::RVSSProcessor>)
        EXPECT_EQ(got, (std::vector<bool>{true}));
    else
        EXPECT_EQ(got, (std::vector<bool>{false, true}));
}

// A breakpoint further on still pauses on its own, after the ebreak's pause
// (and, on a pipeline, also on its discarded first fetch, as above).
TYPED_TEST(EbreakRuns, ABreakpointElsewhereStillPausesToo)
{
    const std::vector<bool> got = pausesWithBreakpoints<TypeParam>({5}); // line 5, PC 16
    if constexpr (std::is_same_v<TypeParam, Atlas::RVSSProcessor>)
        EXPECT_EQ(got, (std::vector<bool>{true, false}));
    else
        EXPECT_EQ(got, (std::vector<bool>{false, true, false}));
}

// The pipelines serve the ebreak at writeback and flush like ecall: it
// costs what a CSR instruction costs (D7), and the trace names it.
TYPED_TEST(EbreakRuns, EbreakCostsWhatACsrInstructionCosts)
{
    const std::string around = "addi x5, x0, 1\n"
                               "@\n"
                               "addi x6, x0, 2\n"
                               "addi x7, x0, 3\n";
    std::string withEbreak = around, withCsr = around;
    withEbreak.replace(withEbreak.find('@'), 1, "ebreak");
    withCsr.replace(withCsr.find('@'), 1, "csrrs x0, fflags, x0");
    auto a = debugRunToTheEnd<TypeParam>(withEbreak);
    auto b = debugRunToTheEnd<TypeParam>(withCsr);
    EXPECT_EQ(a->cycle_s_, b->cycle_s_);
    EXPECT_EQ(a->instructions_retired_, 4u);
    EXPECT_EQ(a->registers_.ReadGpr(7), 3u);
}

TYPED_TEST(EbreakRuns, EbreakIsTracedAsAnEbreakRedirect)
{
    if constexpr (std::is_same_v<TypeParam, Atlas::RVSSProcessor>)
    {
        GTEST_SKIP() << "rvss has no pipeline to redirect";
    }
    else
    {
        auto vm = debugRunToTheEnd<TypeParam>("addi x5, x0, 1\n"
                                              "ebreak\n"
                                              "addi x6, x0, 2\n");
        int ebreakRedirects = 0;
        for (const auto &record : vm->Trace().all())
            if (record.redirect.kind == Atlas::RedirectKind::Ebreak)
                ++ebreakRedirects;
        EXPECT_EQ(ebreakRedirects, 1);
        EXPECT_STREQ(Atlas::redirectKindName(Atlas::RedirectKind::Ebreak), "ebreak");
    }
}

// ecall with the same registers still exits: the imm test must not catch it.
TYPED_TEST(EbreakRuns, EcallWithTheSameRegistersStillExits)
{
    auto vm = runSource<TypeParam>("li a7, 10\n"
                                   "li a0, 3\n"
                                   "ecall\n"
                                   "addi x5, x0, 7\n");
    EXPECT_EQ(vm->registers_.ReadGpr(5), 0u);
    EXPECT_TRUE(vm->exit_cycle_.has_value());
}

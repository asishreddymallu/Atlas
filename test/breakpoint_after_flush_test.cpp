/**
 * @file breakpoint_after_flush_test.cpp
 * @brief A breakpoint behind an instruction that flushes the pipeline pauses
 *        once, as on rvss (known_issues 165); a breakpoint fetched on the
 *        path a branch or jump leaves says it may be flushed, and one on its
 *        target does not (known_issues 168).
 *
 * The pipelines test a breakpoint when its instruction is about to be
 * fetched. An ecall, an ebreak, a CSR instruction and fence.i flush every
 * younger instruction when they retire and refetch from their pc + 4, so an
 * instruction fetched behind one is fetched twice, and the run paused on
 * both fetches. It now waits for the refetch.
 *
 * Behind a branch or jump, a pipeline fetches the next lines before it knows
 * where the run goes. It pauses on such a fetch and says the line may be
 * flushed; rvss never reaches the line. A branch or jump target runs, so it
 * is never said to be flushed. A step that takes a branch or jump fetches
 * nothing at the PC, so the run does not test a breakpoint there: a target
 * pauses at its own fetch, and a line skipped before it is fetched never
 * pauses.
 *
 * What a branch or jump flushes can be fetched again: when it is also the
 * target, as for a branch that skips one line or a jump to the next line.
 * Such a target pauses on its first fetch only. A taken branch to the very
 * next line still pauses on both (known_issues 168).
 */
#include "run_pause_support.h"

#include <gtest/gtest.h>

#include <ostream>
#include <string>
#include <type_traits>
#include <vector>

namespace Atlas
{
// Found by argument-dependent lookup: failures name the risk.
static void PrintTo(ProcessorBase::FetchRisk risk, std::ostream *os)
{
    switch (risk)
    {
    case ProcessorBase::FetchRisk::None: *os << "None"; break;
    case ProcessorBase::FetchRisk::Branch: *os << "Branch"; break;
    case ProcessorBase::FetchRisk::Jump: *os << "Jump"; break;
    }
}
} // namespace Atlas

using namespace Atlas;
using namespace Atlas::test_support::run_pause;
using namespace std::chrono_literals;

namespace
{
/// a7 = 1 and a0 = 5 make an ecall print 5 and go on. Nothing after the
/// flushing instruction reads a register another instruction writes, so no
/// model needs padding there.
std::string programWith(const std::string &flusher)
{
    return "addi a7, x0, 1\n"  // line 1
           "addi a0, x0, 5\n"  // line 2
           "addi x0, x0, 0\n"  // line 3
           "addi x0, x0, 0\n"  // line 4
           "addi x0, x0, 0\n"  // line 5
           + flusher + "\n" +  // line 6
           "addi x5, x0, 7\n"  // line 7
           "addi x6, x0, 9\n"  // line 8
           "addi x7, x0, 11\n"; // line 9
}

struct Pause
{
    bool                     ebreak{false};
    uint64_t                 x5{0};
    uint64_t                 retired{0};
    ProcessorBase::FetchRisk risk{ProcessorBase::FetchRisk::None};
};

/// Runs `source` to the end with breakpoints on `lines`, resuming at every
/// pause, and records each pause.
template <typename VmType>
std::vector<Pause> pausesOf(const std::string &source, const std::vector<uint64_t> &lines,
                            uint64_t *x7 = nullptr)
{
    auto vm = load<VmType>(source);
    vm->SetBreakpoints(lines);
    std::vector<Pause> seen;
    PauseCounter pauses(*vm,
                        [&]()
                        {
                            seen.push_back({vm->EbreakRetiredPc().has_value(), vm->registers_.ReadGpr(5),
                                            vm->instructions_retired_, vm->NextFetchRisk()});
                            vm->RequestResume();
                        });
    testing::internal::CaptureStdout();
    bool finished = false;
    {
        RunThread run(*vm);
        finished = run.finishesWithin(5s);
    }
    testing::internal::GetCapturedStdout();
    EXPECT_TRUE(finished) << "the run did not finish";
    EXPECT_EQ(vm->registers_.ReadGpr(6), 9u);
    if (x7)
        *x7 = vm->registers_.ReadGpr(7);
    return seen;
}

/// One pause, on the breakpoint at `line`, after the flushing instruction
/// on line 6 retired: lines 1 to 6 are done, so not on a fetch its flush
/// discards.
template <typename VmType>
void expectOneBreakpointPause(const std::string &flusher, uint64_t line)
{
    const std::vector<Pause> seen = pausesOf<VmType>(programWith(flusher), {line});
    ASSERT_EQ(seen.size(), 1u) << flusher << ": the breakpoint on line " << line << " paused "
                               << seen.size() << " times";
    EXPECT_FALSE(seen[0].ebreak);
    EXPECT_GE(seen[0].retired, 6u) << flusher << ": paused before it retired";
    if (line == 7)
    {
        EXPECT_EQ(seen[0].x5, 0u) << "line 7 ran before its pause";
    }
    EXPECT_EQ(seen[0].risk, ProcessorBase::FetchRisk::None);
}
} // namespace

template <typename VmType>
class BreakpointAfterFlush : public ::testing::Test
{
};
TYPED_TEST_SUITE(BreakpointAfterFlush, AllModels);

TYPED_TEST(BreakpointAfterFlush, AfterAnEcallItPausesOnce)
{
    expectOneBreakpointPause<TypeParam>("ecall", 7);
}

TYPED_TEST(BreakpointAfterFlush, AfterACsrInstructionItPausesOnce)
{
    expectOneBreakpointPause<TypeParam>("csrrs x28, fcsr, x0", 7);
}

TYPED_TEST(BreakpointAfterFlush, AfterFenceIItPausesOnce)
{
    expectOneBreakpointPause<TypeParam>("fence.i", 7);
}

// Two after the flushing instruction: also fetched and discarded on a
// pipeline.
TYPED_TEST(BreakpointAfterFlush, TwoAfterAnEcallItPausesOnce)
{
    expectOneBreakpointPause<TypeParam>("ecall", 8);
}

// The ebreak's own pause leaves the run at line 7, so a breakpoint there
// does not pause again: one pause, the ebreak's, on every model.
TYPED_TEST(BreakpointAfterFlush, AfterAnEbreakOnlyTheEbreakPauses)
{
    const std::vector<Pause> seen = pausesOf<TypeParam>(programWith("ebreak"), {7});
    ASSERT_EQ(seen.size(), 1u);
    EXPECT_TRUE(seen[0].ebreak);
    EXPECT_EQ(seen[0].x5, 0u);
}

// known_issues 168: the instruction after a taken branch or a jump is
// fetched and flushed, never executed. rvss never reaches it; a pipeline
// pauses on that fetch, and says why it may not stick.
namespace
{
/// `transfer` on line 1 skips lines 2 and 3, which never run, to line 5.
std::string wrongPathSource(const std::string &transfer)
{
    return transfer + "\n" +   // line 1
           "addi x5, x0, 7\n"  // line 2: never runs
           "addi x6, x0, 1\n"  // line 3: never runs
           "T:\n"              // line 4
           "addi x7, x0, 11\n" // line 5
           "addi x6, x0, 9\n"; // line 6
}

template <typename VmType>
void expectWrongPathPause(const std::string &transfer, ProcessorBase::FetchRisk risk,
                          uint64_t line = 2)
{
    uint64_t x7 = 0;
    const std::vector<Pause> seen = pausesOf<VmType>(wrongPathSource(transfer), {line}, &x7);
    EXPECT_EQ(x7, 11u);
    if constexpr (std::is_same_v<VmType, RVSSProcessor>)
    {
        EXPECT_TRUE(seen.empty());
    }
    else
    {
        ASSERT_EQ(seen.size(), 1u);
        EXPECT_EQ(seen[0].risk, risk);
        EXPECT_EQ(seen[0].x5, 0u);
    }
}

/// A line the run skips before any model fetches it: no pause anywhere.
template <typename VmType>
void expectNoPause(const std::string &source, uint64_t line)
{
    uint64_t x7 = 0;
    const std::vector<Pause> seen = pausesOf<VmType>(source, {line}, &x7);
    EXPECT_EQ(x7, 11u);
    EXPECT_TRUE(seen.empty()) << "line " << line << " paused " << seen.size() << " times";
}

/// The breakpoint on `line`, which writes x5 = 7, is on a branch or jump
/// target, so it runs: one pause on every model, before it runs, and not
/// said to be flushed. The skipped lines write x7 and never run.
template <typename VmType>
void expectOneTargetPause(const std::string &source, uint64_t line)
{
    uint64_t x7 = 0;
    const std::vector<Pause> seen = pausesOf<VmType>(source, {line}, &x7);
    EXPECT_EQ(x7, 0u) << "a skipped line ran";
    ASSERT_EQ(seen.size(), 1u) << "the breakpoint on line " << line << " paused " << seen.size()
                               << " times";
    EXPECT_FALSE(seen[0].ebreak);
    EXPECT_EQ(seen[0].x5, 0u) << "line " << line << " ran before its pause";
    EXPECT_EQ(seen[0].risk, ProcessorBase::FetchRisk::None);
}
} // namespace

TYPED_TEST(BreakpointAfterFlush, BehindATakenBranchAPipelineSaysItMayBeFlushed)
{
    expectWrongPathPause<TypeParam>("beq x0, x0, T", ProcessorBase::FetchRisk::Branch);
}

// Two behind: fetched while the branch is in EX, before it is resolved. The
// target lies past the line, so the line is on the path the branch leaves.
TYPED_TEST(BreakpointAfterFlush, TwoBehindATakenBranchAPipelineSaysItMayBeFlushed)
{
    expectWrongPathPause<TypeParam>("beq x0, x0, T", ProcessorBase::FetchRisk::Branch, 3);
}

TYPED_TEST(BreakpointAfterFlush, BehindAJumpAPipelineSaysItMayBeFlushed)
{
    expectWrongPathPause<TypeParam>("jal x0, T", ProcessorBase::FetchRisk::Jump);
}

// The jump redirects as it leaves EX, in the step that would fetch the line
// two behind it: nothing fetches that line, so nothing pauses on it.
TYPED_TEST(BreakpointAfterFlush, TwoBehindAJumpNoModelPauses)
{
    expectNoPause<TypeParam>(wrongPathSource("jal x0, T"), 3);
}

// The same three behind a taken branch, which redirects as it leaves MEM.
TYPED_TEST(BreakpointAfterFlush, ThreeBehindATakenBranchNoModelPauses)
{
    expectNoPause<TypeParam>("beq x0, x0, T\n"   // line 1
                             "addi x5, x0, 7\n"  // line 2: never runs
                             "addi x5, x0, 8\n"  // line 3: never runs
                             "addi x5, x0, 9\n"  // line 4: never runs
                             "T:\n"              // line 5
                             "addi x7, x0, 11\n" // line 6
                             "addi x6, x0, 9\n", // line 7
                             4);
}

// known_issues 168: a branch or jump target runs, so it is never said to
// be flushed.
TYPED_TEST(BreakpointAfterFlush, AJumpTargetPausesOnceAndIsNotSaidToBeFlushed)
{
    expectOneTargetPause<TypeParam>("jal x0, T\n"       // line 1
                                    "addi x7, x0, 1\n"  // line 2: skipped
                                    "T:\n"              // line 3
                                    "addi x5, x0, 7\n"  // line 4
                                    "addi x6, x0, 9\n", // line 5
                                    4);
}

TYPED_TEST(BreakpointAfterFlush, ATakenBranchTargetPausesOnceAndIsNotSaidToBeFlushed)
{
    expectOneTargetPause<TypeParam>("beq x0, x0, T\n"   // line 1
                                    "addi x7, x0, 1\n"  // line 2: skipped
                                    "addi x7, x0, 2\n"  // line 3: skipped
                                    "T:\n"              // line 4
                                    "addi x5, x0, 7\n"  // line 5
                                    "addi x6, x0, 9\n", // line 6
                                    5);
}

// known_issues 168, corrected: a target can be fetched twice. A branch that
// skips one line is still in EX when its target is first fetched, as the
// line after the skipped one; taken, it flushes that fetch, and the target
// is fetched again. Every pipeline paused on both fetches (47e08ae). Now
// the run tests no breakpoint before the step that takes the branch, so
// nothing re-arms the breakpoint between its pause and the refetch, which
// does not pause.
TYPED_TEST(BreakpointAfterFlush, AFetchedTargetOneLinePastATakenBranchPausesOnce)
{
    expectOneTargetPause<TypeParam>("beq x0, x0, T\n"   // line 1
                                    "addi x7, x0, 1\n"  // line 2: skipped
                                    "T:\n"              // line 3
                                    "addi x5, x0, 7\n"  // line 4
                                    "addi x6, x0, 9\n", // line 5
                                    4);
}

// The line after that target was the PC before the step that takes the
// branch, which fetches nothing, and paused there and again at its fetch.
TYPED_TEST(BreakpointAfterFlush, TheLineAfterThatTargetPausesOnce)
{
    expectOneTargetPause<TypeParam>("beq x0, x0, T\n"   // line 1
                                    "addi x7, x0, 1\n"  // line 2: skipped
                                    "T:\n"              // line 3
                                    "addi x0, x0, 0\n"  // line 4
                                    "addi x5, x0, 7\n"  // line 5
                                    "addi x6, x0, 9\n", // line 6
                                    5);
}

// A jump to the next line: that line is fetched behind the jump, flushed
// and fetched again, as above.
TYPED_TEST(BreakpointAfterFlush, AJumpToTheNextLinePausesOnce)
{
    expectOneTargetPause<TypeParam>("jal x0, N\n"       // line 1
                                    "N:\n"              // line 2
                                    "addi x5, x0, 7\n"  // line 3
                                    "addi x6, x0, 9\n", // line 4
                                    3);
}

// Still open (168): a branch to the very next line is in ID when that line
// is first fetched. The run then moves past the line, an ordinary step that
// re-arms the breakpoint, before the branch is resolved and the line is
// fetched again: a pipeline pauses on both fetches. Neither pause says "may
// be flushed", as the line runs. Pinned, so a fix shows here.
TYPED_TEST(BreakpointAfterFlush, ABranchToTheNextLinePausesTwiceOnAPipeline)
{
    const std::vector<Pause> seen = pausesOf<TypeParam>("beq x0, x0, N\n"   // line 1
                                                        "N:\n"              // line 2
                                                        "addi x5, x0, 7\n"  // line 3
                                                        "addi x6, x0, 9\n", // line 4
                                                        {3});
    constexpr bool rvss = std::is_same_v<TypeParam, RVSSProcessor>;
    ASSERT_EQ(seen.size(), rvss ? 1u : 2u);
    for (const Pause &pause : seen)
    {
        EXPECT_EQ(pause.x5, 0u) << "line 3 ran before a pause";
        EXPECT_EQ(pause.risk, ProcessorBase::FetchRisk::None);
    }
}

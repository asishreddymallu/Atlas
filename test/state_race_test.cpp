/**
 * @file state_race_test.cpp
 * @brief The UI thread and the run thread on the same processor
 *        (known_issues 63).
 *
 * The window reads registers, memory, caches and counters on the UI thread
 * while the worker steps the processor, and sets breakpoints that the run
 * loop reads. These tests do the same, through the same code the window
 * uses (the table models and ProcessorManager's getters), for a fixed time
 * on a program that never ends.
 *
 * In an ordinary build a race rarely shows; the stress tests are evidence
 * under the race detector: configure a tree with -DATLAS_TSAN=ON
 * -DENABLE_TESTS=ON and run -R StateRace there (docs/TESTING.md). Before
 * the fix it reported the reads; after it, none.
 *
 * StepIsRefusedDuringARun is deterministic in any build: the worker is
 * parked in its step delay, so a step() that is not refused shows as one
 * extra cycle.
 */
#include "processor/processor_manager.h"
#include "processor/processor_types.h"
#include "ui/cache_tab/cache_model.h"
#include "ui/memory_tab/memory_model.h"
#include "ui/register_table/register_model.h"
#include "utils/utils.h"
#include "assembler/assembler.h"

#include <gtest/gtest.h>

#include <QObject>

#include <atomic>
#include <chrono>
#include <functional>
#include <future>
#include <sstream>
#include <string>
#include <thread>

using namespace Atlas;
using namespace std::chrono_literals;

namespace
{
// Never ends on any model: j is a jump, so even nh-nf, which has no
// hazard unit, keeps looping. Line 1 is the first instruction.
const char *kForever = "li t2, 0x10000000\n" // line 1
                       "loop:\n"
                       "addi t0, t0, 1\n"
                       "sd t0, 0(t2)\n"
                       "j loop\n";

AssembledProgram assembleSource(const std::string &source)
{
    std::istringstream stream(source);
    return assemble(stream);
}

struct Loaded
{
    explicit Loaded(ProcessorType type) : manager(nullptr, type)
    {
        setupVmStateDirectory();
        manager.loadProgram(assembleSource(kForever));
        manager.setBreakpoints({}); // LoadProgram plants one at the end (86)
        manager.setStepDelay(0);
    }
    ProcessorManager manager;
};

/// manager.run() on its own thread, as the window's worker runs it.
struct RunThread
{
    std::promise<void> done;
    std::future<void>  finished = done.get_future();
    std::thread        worker;
    ProcessorManager  &manager;
    explicit RunThread(ProcessorManager &m)
        : worker([this, &m]()
                 {
                     m.run();
                     done.set_value();
                 }),
          manager(m)
    {
    }
    ~RunThread()
    {
        // The program never ends: a failed ASSERT must not leave it running.
        if (finished.wait_for(0s) != std::future_status::ready)
            (void)manager.stop();
        if (worker.joinable())
            worker.join();
    }
};

bool waitFor(const std::function<bool()> &condition, std::chrono::milliseconds limit = 5s)
{
    const auto deadline = std::chrono::steady_clock::now() + limit;
    while (!condition())
    {
        if (std::chrono::steady_clock::now() > deadline)
            return false;
        std::this_thread::sleep_for(1ms);
    }
    return true;
}

// Named by string, so the test names say the model (ctest shows the value).
class StateRace : public ::testing::TestWithParam<std::string>
{
  protected:
    static ProcessorType type(const std::string &name)
    {
        if (name == "nh_nf")
            return ProcessorType::RV5Stage_NH_NF;
        if (name == "h_nf")
            return ProcessorType::RV5Stage_H_NF;
        if (name == "nh_f")
            return ProcessorType::RV5Stage_NH_F;
        if (name == "h_f")
            return ProcessorType::RV5Stage_H_F;
        return ProcessorType::RVSS;
    }
    ProcessorType model() const { return type(GetParam()); }
};
} // namespace

INSTANTIATE_TEST_SUITE_P(AllModels, StateRace,
                         ::testing::Values("rvss", "nh_nf", "h_nf", "nh_f", "h_f"),
                         [](const ::testing::TestParamInfo<std::string> &info) { return info.param; });

// What the window does on every repaint while a program runs: the register
// table, the memory table, a cache table and the counters, plus setting the
// breakpoints the run loop reads.
TEST_P(StateRace, UiReadsDuringARun)
{
    Loaded loaded(model());
    ProcessorManager &manager = loaded.manager;
    RegisterModel registers(nullptr, manager.getRegisterFile());
    MemoryModel   memory(nullptr, manager.getMemoryController());
    CacheModel    cache(nullptr, manager.getMemoryController()->getL1Cache());

    testing::internal::CaptureStdout();
    size_t reads = 0;
    {
        RunThread run(manager);
        ASSERT_TRUE(waitFor([&] { return manager.getCycles() > 10; }))
            << "the run did not start";
        const auto until = std::chrono::steady_clock::now() + 300ms;
        while (std::chrono::steady_clock::now() < until)
        {
            for (int row = 0; row < registers.rowCount(); ++row)
                (void)registers.data(registers.index(row, 2), Qt::DisplayRole);
            for (int row = 0; row < 4; ++row)
                for (int column = 0; column < memory.columnCount(); ++column)
                    (void)memory.data(memory.index(row, column), Qt::DisplayRole);
            for (int row = 0; row < 4; ++row)
                (void)cache.data(cache.index(row, 2), Qt::DisplayRole);
            (void)manager.metrics();
            (void)manager.getProgramCounter();
            manager.setBreakpoints({});
            ++reads;
        }
        ASSERT_TRUE(manager.stop()) << "the run did not stop";
    }
    testing::internal::GetCapturedStdout();
    EXPECT_GT(reads, 0u);
}

// The window disables Step during a run; ProcessorManager refuses it too.
// The worker steps once and then sits in a 100 s step delay, so if step()
// ran it would show as a second cycle.
TEST_P(StateRace, StepIsRefusedDuringARun)
{
    Loaded loaded(model());
    ProcessorManager &manager = loaded.manager;
    manager.setStepDelay(100000);

    testing::internal::CaptureStdout();
    unsigned before = 0, after = 0;
    {
        RunThread run(manager);
        ASSERT_TRUE(waitFor([&] { return manager.getCycles() >= 1; }))
            << "the run did not start";
        std::this_thread::sleep_for(50ms); // into the delay wait
        before = manager.getCycles();
        manager.step();
        after = manager.getCycles();
        ASSERT_TRUE(manager.stop()) << "the run did not stop";
    }
    testing::internal::GetCapturedStdout();
    EXPECT_EQ(before, 1u);
    EXPECT_EQ(after, before) << "step() ran a cycle on the UI thread under a running worker";
}

// Paused - on a breakpoint here - the run is the debugger's, and step() is
// what moves it on.
TEST_P(StateRace, StepIsAllowedWhileTheRunIsPaused)
{
    Loaded loaded(model());
    ProcessorManager &manager = loaded.manager;
    manager.setBreakpoints({1}); // before the first instruction
    std::atomic<int> pauses{0};
    QObject::connect(&manager, &ProcessorManager::processorPausedAtBreakpointSignal, &manager,
                     [&pauses]() { ++pauses; }, Qt::DirectConnection);

    testing::internal::CaptureStdout();
    unsigned atPause = 99, afterStep = 0;
    {
        RunThread run(manager);
        ASSERT_TRUE(waitFor([&] { return pauses.load() == 1; })) << "the run never paused";
        atPause = manager.getCycles();
        // The pause is announced just before the worker parks; give it the
        // moment it needs, then one step.
        ASSERT_TRUE(waitFor(
            [&]
            {
                manager.step();
                return manager.getCycles() > atPause;
            }))
            << "step() was refused while the run was paused";
        afterStep = manager.getCycles();
        ASSERT_TRUE(manager.stop()) << "the run did not stop";
    }
    testing::internal::GetCapturedStdout();
    EXPECT_EQ(atPause, 0u);
    EXPECT_EQ(afterStep, 1u);
}

// A run asked to pause is on its way to park: a Debug Run starts so, and the
// window enables Step as it asks. A step() in that moment used to be refused
// and lost (TimingGridGui.UndoRemovesTheLastColumn, intermittently). Here a
// direct slot on the pause signal holds the worker there for 200 ms, so the
// moment is certain; the step must wait for the park and then run.
TEST_P(StateRace, AStepAsTheRunPausesWaitsForThePark)
{
    Loaded loaded(model());
    ProcessorManager &manager = loaded.manager;
    manager.setBreakpoints({1}); // before the first instruction
    std::atomic<bool> pausing{false};
    QObject::connect(&manager, &ProcessorManager::processorPausedAtBreakpointSignal, &manager,
                     [&pausing]()
                     {
                         pausing = true;
                         std::this_thread::sleep_for(200ms); // asked to pause, not parked
                     },
                     Qt::DirectConnection);

    testing::internal::CaptureStdout();
    bool     stepped = false;
    unsigned after   = 0;
    {
        RunThread run(manager);
        if (waitFor([&] { return pausing.load(); }))
        {
            stepped = manager.step();
            after   = manager.getCycles();
        }
        (void)manager.stop();
    }
    testing::internal::GetCapturedStdout();
    EXPECT_TRUE(pausing.load()) << "the run never paused";
    EXPECT_TRUE(stepped) << "step() was refused while the run was on its way to its pause";
    EXPECT_EQ(after, 1u);
}

// D10: the worker never holds the state guard while it emits. A direct
// slot runs on the worker inside the emit, so it sees the guard exactly as
// the emitter held it; one that found it held could not take it, and a
// slot that did would abort (StateLock refuses a second take). The program
// reads a line, prints, stops at a breakpoint and at an ebreak, and exits,
// so every signal a run can send is sent at least once.
TEST_P(StateRace, TheWorkerHoldsNoGuardWhenItEmits)
{
    const char *program = "li a7, 63\n"         // 1: read(0, buffer, 4)
                          "li a0, 0\n"          // 2
                          "li a1, 0x10000000\n" // 3
                          "li a2, 4\n"          // 4
                          "ecall\n"             // 5
                          "li a7, 1\n"          // 6: print 7, with a breakpoint
                          "li a0, 7\n"          // 7
                          "ecall\n"             // 8
                          "ebreak\n"            // 9
                          "li a7, 10\n"         // 10: exit
                          "ecall\n";            // 11
    setupVmStateDirectory();
    ProcessorManager manager(nullptr, model());
    manager.loadProgram(assembleSource(program));
    manager.setBreakpoints({6});
    manager.setStepDelay(0);
    StateLock *guard = manager.getRegisterFile()->stateLock();
    ASSERT_NE(guard, nullptr);

    std::atomic<int>  heldAtEmit{0}, clocked{0}, changed{0}, pauses{0}, outputs{0}, inputs{0};
    auto check = [&](std::atomic<int> &count)
    {
        return [&]()
        {
            if (guard->heldByThisThread())
                ++heldAtEmit;
            ++count;
        };
    };
    QObject::connect(&manager, &ProcessorManager::processorClockedSignal, &manager,
                     check(clocked), Qt::DirectConnection);
    QObject::connect(&manager, &ProcessorManager::processorStateChangedSignal, &manager,
                     check(changed), Qt::DirectConnection);
    QObject::connect(&manager, &ProcessorManager::programOutputSignal, &manager,
                     check(outputs), Qt::DirectConnection);
    QObject::connect(&manager, &ProcessorManager::inputRequestedSignal, &manager,
                     check(inputs), Qt::DirectConnection);
    // A paused run is resumed from the slot itself, before the worker parks.
    QObject::connect(&manager, &ProcessorManager::processorPausedAtBreakpointSignal, &manager,
                     [&]()
                     {
                         if (guard->heldByThisThread())
                             ++heldAtEmit;
                         ++pauses;
                         manager.resume();
                     },
                     Qt::DirectConnection);

    // No stdout capture here: an ASSERT inside it would hide its own message.
    {
        RunThread run(manager);
        // The read waits under the input mutex, so the input comes from here.
        ASSERT_TRUE(waitFor([&] { return inputs.load() == 1; })) << "the read never asked";
        manager.pushInput("abc");
        ASSERT_EQ(run.finished.wait_for(5s), std::future_status::ready) << "the run did not end";
    }
    EXPECT_EQ(heldAtEmit.load(), 0) << "a signal was emitted with the state guard held";
    EXPECT_GT(clocked.load(), 0);
    EXPECT_GE(pauses.load(), 2) << "the breakpoint and the ebreak";
    EXPECT_GE(outputs.load(), 1);
}

// The guard is not recursive: a second take on one thread is a bug (a slot
// that runs inside an emit made under it), and it aborts with a message
// rather than deadlocking.
TEST(StateLockDeathTest, TakingItTwiceOnOneThreadAborts)
{
    GTEST_FLAG_SET(death_test_style, "threadsafe");
    StateLock lock;
    EXPECT_DEATH(
        {
            StateGuard first(&lock);
            StateGuard second(&lock);
        },
        "taken twice");
}

// Another thread waits; the one holding it can see that it does.
TEST(StateLock, OnlyTheHoldingThreadHoldsIt)
{
    StateLock lock;
    EXPECT_FALSE(lock.heldByThisThread());
    {
        StateGuard guard(&lock);
        EXPECT_TRUE(lock.heldByThisThread());
        bool heldThere = true;
        std::thread([&] { heldThere = lock.heldByThisThread(); }).join();
        EXPECT_FALSE(heldThere);
    }
    EXPECT_FALSE(lock.heldByThisThread());
    StateGuard none(nullptr); // no lock: nothing to take
}

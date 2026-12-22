/**
 * @file run_pause_support.h
 * @brief Runs a program with Run() on a thread of its own, as the window's
 *        worker does, and counts its pauses (breakpoints and ebreaks).
 *        Shared by ebreak_test.cpp and breakpoint_after_flush_test.cpp.
 */
#ifndef ATLAS_TEST_RUN_PAUSE_SUPPORT_H
#define ATLAS_TEST_RUN_PAUSE_SUPPORT_H

#include "assembler/assembler.h"
#include "processor/processor_base.h"
#include "processor/rv5s/rv5s_processor_h_f.h"
#include "processor/rv5s/rv5s_processor_h_nf.h"
#include "processor/rv5s/rv5s_processor_nh_f.h"
#include "processor/rv5s/rv5s_processor_nh_nf.h"
#include "processor/rvss/rvss_processor.h"
#include "utils/utils.h"

#include <QObject>

#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <future>
#include <memory>
#include <sstream>
#include <string>
#include <thread>

namespace Atlas::test_support::run_pause
{
inline AssembledProgram assembleSource(const std::string &source)
{
    std::istringstream stream(source);
    return assemble(stream);
}

/// Loaded and ready for Run(): no breakpoints, no step delay.
template <typename VmType>
std::unique_ptr<VmType> load(const std::string &source)
{
    setupVmStateDirectory();
    auto vm = std::make_unique<VmType>();
    vm->LoadProgram(assembleSource(source));
    vm->SetBreakpoints({}); // LoadProgram plants one at the end (known_issues 86)
    vm->step_delay_ = 0;
    return vm;
}

/// Counts the pauses; `onPause` runs on the run thread, inside the emit.
struct PauseCounter
{
    std::atomic<int> count{0};
    template <typename Fn>
    PauseCounter(ProcessorBase &vm, Fn onPause)
    {
        QObject::connect(&vm, &ProcessorBase::processorPausedAtBreakpointSignal, &vm,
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
    explicit RunThread(ProcessorBase &vm)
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

using AllModels = ::testing::Types<RVSSProcessor, RV5StageProcessorHF, RV5StageProcessorHNF,
                                   RV5StageProcessorNHF, RV5StageProcessorNHNF>;
} // namespace Atlas::test_support::run_pause

#endif // ATLAS_TEST_RUN_PAUSE_SUPPORT_H

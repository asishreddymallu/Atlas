/**
 * @file timing_grid_test_support.h
 * @brief Waits for the timing grid to catch up with the machine's trace.
 *        Shared by timing_grid_gui_test.cpp and timing_grid_whole_run_test.cpp.
 *
 * A Step, Undo, Redo, Stop or Run changes the trace at once, but the panel's
 * grid follows two event-loop turns later: processorStateChangedSignal
 * reaches TimingGridPanel::scheduleRefresh queued, and scheduleRefresh posts
 * refresh() so that a Run's many cycles cost one update. A fixed wait such as
 * spin(5) is a race on a busy machine, where one slow processEvents() pass
 * can use all of it with only the first turn done: CI on main saw the trace
 * at cycle 1 and the grid still empty.
 */
#ifndef ATLAS_TEST_TIMING_GRID_TEST_SUPPORT_H
#define ATLAS_TEST_TIMING_GRID_TEST_SUPPORT_H

#include "processor/execution_trace.h"
#include "processor/processor_manager.h"
#include "ui/timing_grid/timing_grid.h"

#include <QApplication>
#include <QElapsedTimer>

namespace Atlas::test_support::timing_grid
{
/// True once the panel's grid spans exactly the cycles the machine's trace
/// holds (0..0 for both when the trace is empty). A single-cycle processor
/// has no grid to draw: there refresh() hides the view and empties it.
inline bool gridMatchesTrace(const TimingGridPanel &panel)
{
    const TimingGridData &grid = panel.view()->grid();
    if (panel.manager()->traceMeta().singleCycle)
        return panel.view()->isHidden() && grid.columns() == 0;
    const ExecutionTrace &trace = panel.manager()->trace();
    return grid.firstCycle == trace.firstCycle() && grid.lastCycle == trace.lastCycle();
}

/// Runs the event loop until the grid has caught up with the trace, or
/// `timeoutMs` has passed (false).
inline bool waitForGrid(const TimingGridPanel &panel, int timeoutMs = 60000)
{
    QElapsedTimer clock;
    clock.start();
    while (!gridMatchesTrace(panel))
    {
        if (clock.elapsed() > timeoutMs)
            return false;
        QApplication::processEvents(QEventLoop::AllEvents, 10);
    }
    return true;
}
} // namespace Atlas::test_support::timing_grid

#endif // ATLAS_TEST_TIMING_GRID_TEST_SUPPORT_H

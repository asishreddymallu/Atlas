/**
 * @file vm_base.h
 * @brief File containing the base class for the virtual machine
 * @author Vishank Singh, https://VishankSingh
 */
#ifndef VM_BASE_H
#define VM_BASE_H

#include "alu.h"
#include "common/assembled_program.h"
#include "memory_controller.h"
#include "processor/circuit_stage.h"
#include "processor/execution_trace.h"
#include "processor/processor_state.h"
#include "processor/registers.h"
#include "processor/state_lock.h"
#include "ui/processor_tab/circuit_scene.h"
#include "processor/processor_constants.h"
#include "common/undo_buffer.h"
#include <QList>
#include <QMap>
#include <QString>
#include <QWidget>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <mutex>
#include <optional>
#include <deque>
#include <stack>
#include <string>
#include <vector>

namespace Atlas
{

enum SyscallCode
{
    SYSCALL_PRINT_INT    = 1,
    SYSCALL_PRINT_FLOAT  = 2,
    SYSCALL_PRINT_DOUBLE = 3,
    SYSCALL_PRINT_STRING = 4,
    SYSCALL_EXIT         = 10,
    SYSCALL_READ         = 63,
    SYSCALL_WRITE        = 64,
};

struct RegisterChange
{
    unsigned int reg_index;
    unsigned int reg_type; // 0 for GPR, 1 for CSR, 2 for FPR
    uint64_t old_value;
    uint64_t new_value;
};

struct MemoryChange
{
    uint64_t address;
    std::vector<uint8_t> old_bytes_vec;
    std::vector<uint8_t> new_bytes_vec;
};

struct StepDelta
{
    uint64_t old_pc{};
    uint64_t new_pc{};
    unsigned int old_cycle{};
    unsigned int new_cycle{};
    unsigned int old_instructions_retired{};
    unsigned int new_instructions_retired{};
    unsigned int old_stall_cycles{};
    unsigned int new_stall_cycles{};
    unsigned int old_branch_mispredictions{};
    unsigned int new_branch_mispredictions{};
    unsigned int old_total_stall_cycles{};
    unsigned int new_total_stall_cycles{};
    std::vector<RegisterChange> register_changes{};
    std::vector<MemoryChange> memory_changes{};
    /// The input line an ecall read took from the input queue in this step.
    /// Undo puts it back at the front, Redo takes it again (known_issues 112).
    std::optional<std::string> consumed_input{};
    /// What the step changed in the caches and main memory, layer by layer.
    /// Undo and Redo restore it exactly (known_issues 83); memory_changes
    /// above remain the architectural record (the fallback, and the
    /// scheduler's reorder gate).
    MemorySystemChange memory_system_change{};
    /// The trace record this step made (WP-02); Redo pushes it again.
    TraceCycle trace{};
};

/**
 * @brief Base class for the virtual machine.
 */
class ProcessorBase : public QObject
{
    Q_OBJECT
  public:
    ProcessorBase();
    ~ProcessorBase() = default;

    AssembledProgram program_;
    std::atomic<bool> stop_requested_ {false};
    std::atomic<bool> pause_requested_ {false};
    // one shot flag, when set the next ClearStop() leaves the processor paused (used by debug run)
    std::atomic<bool> start_paused_ {false};
    // The run loop is waiting in its pause (WaitWhilePaused).
    std::atomic<bool> worker_parked_ {false};
    // A pause ends the run instead (SetReturnOnPause).
    std::atomic<bool> return_on_pause_ {false};

    // std, not Qt: QWaitCondition lets go of its mutex inside Qt, which a
    // race-detector build cannot see (docs/TESTING.md, ATLAS_TSAN).
    std::mutex pause_mutex_;
    std::condition_variable pause_wait_condition_;
    // serializes cycles between the run thread and manual steps from the gui thread
    std::mutex step_mutex_;

    // ─────────────────── THREADING INVARIANT ───────────────────────────
    // The processor object lives on a worker QThread (main_window.cpp
    // moves ProcessorManager to it), but the UI thread calls into it
    // directly: reset(), stop(), undo(), redo(), setBreakpoints(). Before
    // known_issues 62 was fixed, Reset() cleared the caches and the
    // undo/redo stacks from the UI thread while the worker was inside
    // Run(); that is what corrupted the heap and tripped the cache
    // assertion.
    //
    // LOCK ORDER, and it is a one-way street:
    //
    //      run_state_mutex_   ->   step_mutex_      (never both held)
    //      run_state_mutex_   ->   pause_mutex_     (sequential, never nested)
    //      run_state_mutex_   ->   input_mutex_     (sequential, never nested)
    //
    //   * The UI thread takes run_state_mutex_ to publish the stop and to
    //     wait until the worker has left Run(), RELEASES it, and only
    //     then takes step_mutex_ to clear state. It never holds both.
    //   * StopAndReset takes run_state_mutex_, releases it, and only
    //     then takes pause_mutex_ and input_mutex_ in turn. No two of
    //     the four are ever held at the same time by anyone.
    //   * The worker takes step_mutex_ inside StepAndNotify(), and
    //     pause_mutex_ separately before and after each step. It NEVER
    //     holds step_mutex_ while acquiring pause_mutex_ or
    //     run_state_mutex_, so no cycle can form.
    //   * RequestStop() must NOT hold pause_mutex_ while resetting. It
    //     used to, which put the UI thread's pause_mutex_ -> (Reset)
    //     ordering up against the worker's, and was the lock-ordering
    //     hazard that made a naive fix deadlock.
    //
    // worker_in_run_ is true for exactly as long as a Run()/DebugRun()
    // loop is executing on the worker; RunScope maintains it.
    std::mutex run_state_mutex_;
    std::condition_variable run_idle_condition_;
    bool worker_in_run_{false};
    // The thread worker_in_run_ was set on, i.e. the thread currently
    // inside Run(). RequestStop() compares against it: a stop asked for
    // BY the run loop (rv5s ecall exit) cannot wait for that same loop
    // to finish, and must not Reset() under its own feet.
    Qt::HANDLE run_thread_{nullptr};
    // Bumped by StopAndReset under run_state_mutex_, in the SAME critical
    // section that publishes stop_requested_. A run carries the epoch it
    // was REQUESTED under; if a stop has happened since, the run refuses
    // to start. Checking the epoch, marking the worker busy AND clearing
    // the previous stop all happen in that one critical section
    // (BeginRun), so a stop either lands before the run is approved - and
    // cancels it - or after the clear, and survives. There is no third
    // outcome, which is what the old check-then-act ClearStop allowed:
    // measured at 47 hangs in 60 debug-run cycles with a 100 ms delay
    // injected into that window.
    quint64 stop_epoch_{0};
    // Non-zero for as long as a StopAndReset is between publishing the
    // stop and finishing its Reset(). BeginRun refuses while it is set,
    // whatever the epoch says.
    //
    // The epoch alone is not enough for a run REQUESTED on the worker
    // itself: ProcessorManager::runSlot() reads CurrentStopEpoch() at
    // dequeue time, so its epoch always matches and the run is always
    // approved - including one dequeued in the middle of a stop, which
    // then clears the stop and runs to completion while StopAndReset
    // waits. Measured at 126 timeouts in 500 debug-run cycles once the
    // re-assert loop that had been hiding it was removed.
    int stop_in_progress_{0};

    // Set by StopForProgramExit() when a manual step - not a Run() loop -
    // executed an exit. Written and read only by the thread stepping,
    // under step_mutex_ (StepAndNotify), so a plain bool.
    bool program_exited_{false};

    // The cycle count once the step that served an exit had completed, or
    // empty if no exit has been served since the last Reset. Kept as a
    // cycle rather than a flag so that Undo before the exit un-ends the
    // program and Redo past it re-ends it (ProgramEnded).
    std::optional<unsigned int> exit_cycle_;

    /// Past the last instruction, with nothing left in flight. rvss has
    /// nothing in flight; the pipelines override this with their drain.
    virtual bool RanOffTheEnd() const { return program_size_ > 0 && program_counter_ >= program_size_; }
    /// The next step serves an ecall: rvss executes the one at the PC; the
    /// pipelines override this with the one in MEM/WB.
    virtual bool NextStepServesEcall();

    bool StopWorker(int timeout_ms, bool reset);

    std::mutex input_mutex_;
    std::condition_variable input_cv_;
    // A deque, not a queue: Undo of a read puts the line it consumed back at
    // the front (known_issues 112).
    std::deque<std::string> input_queue_;

    // Under breakpoints_mutex_, with last_breakpoint_pc_: the UI sets them
    // during a run and the run loop reads them (known_issues 63). The loop
    // asks TakeBreakpointHit(), which holds the lock only for the lookup.
    mutable std::mutex breakpoints_mutex_;
    std::vector<uint64_t> breakpoints_;
    /// See EbreakRetiredPc(). UINT64_MAX: the latest step retired no ebreak.
    std::atomic<uint64_t> ebreak_retired_pc_{UINT64_MAX};
    std::optional<uint64_t> last_breakpoint_pc_{std::nullopt}; // Track last PC where we paused at breakpoint
    // This is to prevent multiple pause signals when we are paused at a breakpoint and the user
    // tries to resume but the PC hasn't moved yet

    uint32_t current_instruction_{};
    uint64_t program_counter_{};
    uint64_t last_executed_pc_{INVALID_PC}; 
    ProcessorState processor_state_{};

    unsigned int step_delay_{1000}; // well change it later to get it from config
    unsigned int cycle_s_{};
    unsigned int instructions_retired_{};
    double cpi_{};
    double ipc_{};
    unsigned int stall_cycles_{};
    unsigned int branch_mispredictions_{};
    /// Every cycle the hazard unit has held IF/ID and put a bubble in
    /// ID/EX, since the last Reset. stall_cycles_ above is the countdown of
    /// the stall in progress, not a total (known_issues 80). Only the
    /// variants with hazard detection (h_nf, h_f) ever stall.
    unsigned int total_stall_cycles_{};

    std::string output_status_;

    MemoryController memory_controller_;
    RegisterFile registers_;
    /// Held by the run thread while a step changes the state and by the UI
    /// while it reads it (state_lock.h, known_issues 63). The register file,
    /// the memory controller and its caches carry a pointer to it.
    StateLock state_lock_;
    StateLock *stateLock() { return &state_lock_; }

    /// The value a CSR instruction reads from `csr`. cycle (0xC00) and
    /// instret (0xC02) are live: the cycle count as the model has counted it
    /// so far, and `retired_before`, the instructions retired before the
    /// reading one (the Zicsr rule). Every other CSR comes from the register
    /// file (known_issues 117).
    uint64_t ReadCsrLive(size_t csr, uint64_t retired_before) const
    {
        if (csr == 0xC00)
            return cycle_s_;
        if (csr == 0xC02)
            return retired_before;
        return registers_.ReadCsr(csr);
    }

    alu::Alu alu_;

    QList<QString> active_wires_{};
    size_t always_active_wires_count_{};
    // the list of wire that will be active in this cycle of vm
    // well send this to the gui to highlight those wires

    /// Parallel to active_wires_: each entry's stage bitmask (stageBit),
    /// kNoStage for the backbone and for every RVSS wire. Kept the same
    /// length as active_wires_ by resetWiresToBackbone() and lightWire().
    QList<quint8> active_wire_stages_{};

    /// Truncates active_wires_ to the constructor's backbone and resets
    /// active_wire_stages_ to match, all kNoStage.
    void resetWiresToBackbone();
    /// Lights a conditional wire for one stage. A name already lit gets
    /// the stage added to its mask; a backbone name is never tagged.
    void lightWire(const QString &name, WireStage stage);

    /// WP-02: one record per cycle, written by the step hooks, read by the
    /// window and the JSON export. Reads state only; see execution_trace.h.
    ExecutionTrace trace_;
    /// Instance ids of the instructions now in IF (held by a stall), IF/ID,
    /// ID/EX, EX/MEM and MEM/WB; 0 = none. The next fetch gets trace_next_id_.
    std::array<uint32_t, kTraceStages> trace_ids_{};
    uint32_t trace_next_id_{1};
    /// The stall and flush split of the whole run (WP-05), kept with the
    /// trace: every recorded cycle adds to it, Undo takes it back off. Not
    /// limited to the ring's 100,000 cycles.
    TraceTotals trace_totals_{};
    /// RVSS: records a cycle in which one instruction (at delta.old_pc)
    /// occupied the single stage, and keeps the record in the delta.
    void TraceSingleCycle(StepDelta &delta, uint32_t instruction)
    {
        TraceCycle record;
        record.cycle        = cycle_s_;
        record.singleCycle  = true;
        record.nextIdBefore = trace_next_id_;
        record.occ[0]       = TraceOccupant{delta.old_pc, instruction, trace_next_id_++};
        record.nextIdAfter  = trace_next_id_;
        delta.trace         = record;
        trace_.push(record);
    }
    /// Forgets the trace and the instance ids (every Reset).
    void ResetTrace()
    {
        trace_.clear();
        trace_ids_.fill(0);
        trace_next_id_ = 1;
        trace_totals_  = TraceTotals{};
    }

    /// The stage table's cells for the state the processor is in now. The
    /// pipelined models return their four pipeline registers, RVSS the
    /// instruction it just executed.
    virtual QList<StageCell> stageCells() const { return {}; }
    /// Sends the circuit view this cycle: updateCircuitStateSignal (names
    /// only, as before) and circuitSnapshotSignal (names, stages, table).
    void emitCircuitState();


    std::unique_ptr<CircuitScene> circuit_scene_; // Circuit scene for visualization
    UndoBuffer<StepDelta> m_undoBuffer{100};
    void LoadProgram(const AssembledProgram &program);
    uint64_t program_size_ = 0;

    uint64_t GetProgramCounter() const;
    void UpdateProgramCounter(int64_t value);

    int32_t ImmGenerator(uint32_t instruction) const;

    /**@brief Sets the breakpoints vector
     */
    void SetBreakpoints(const std::vector<uint64_t> &breakpoints);
    void AddBreakpoint(uint64_t val, bool is_line = true);
    void RemoveBreakpoint(uint64_t val, bool is_line = true);
    bool CheckBreakpoint(uint64_t address);
    /**@brief The run loop's breakpoint check, under breakpoints_mutex_: true
     * if `pc` has a breakpoint the run has not just paused at (it then
     * records the pause). Leaving that PC re-arms it. `willBeRefetched`:
     * an older instruction will flush this fetch and fetch it again, so
     * only the refetch pauses (known_issues 165); the breakpoint stays armed.
     */
    bool TakeBreakpointHit(uint64_t pc, bool willBeRefetched = false);
    /// The run paused at `pc` for another reason (an ebreak): a breakpoint
    /// there does not pause again until the PC has moved on.
    void SuppressBreakpointAt(uint64_t pc);
    /// Reset: forget the last breakpoint paused at.
    void ClearBreakpointTracking();

    /**@brief True when ProcessorManager::step() may step: no run is going,
     * or the run is parked in its pause (a breakpoint, an ebreak, Pause, a
     * Debug Run). A step under a running worker would race it (known_issues
     * 63), so it is refused. A run asked to pause but not parked yet is
     * waited for, up to a second, so a Step in that moment is not lost.
     */
    bool ManualStepAllowed();
    /**@brief The run loop's pause: waits while paused, with worker_parked_
     * set so a manual step is allowed meanwhile. With SetReturnOnPause(true)
     * it does not wait: it clears the pause and the run returns.
     * @return true if the loop must end: a stop ended the wait, or the run
     * returns on a pause.
     */
    bool WaitWhilePaused();
    /**@brief A pause (a breakpoint, an ebreak) ends Run() instead of waiting
     * for a resume, and the next Run() goes on from there. For a caller that
     * runs on its own thread and so could never resume it: the CLI REPL
     * (known_issues 167). Off by default; the window resumes from the UI.
     */
    void SetReturnOnPause(bool on) { return_on_pause_ = on; }
    /// True on the thread that is inside this processor's Run()/DebugRun().
    bool OnRunThread() const;

    void RequestStop();
    void RequestPause();
    void RequestResume();

    /**@brief Entry point for a Run()/DebugRun() reached WITHOUT BeginRun
     * (ProcessorManager::run(), the REPL, the tests, the out-of-tree
     * harnesses). Marks the worker busy and clears a stale stop - the
     * same work BeginRun does, through the same ClearStopLocked, so
     * there is exactly one clearing mechanism. A no-op when BeginRun has
     * already approved this run. Use RunScope, do not call directly.
     */
    void MarkRunEntered();
    void MarkRunExited();

    /**@brief The epoch a run should be requested under (UI thread). */
    quint64 CurrentStopEpoch();

    /**@brief Atomically: has a stop happened since `epoch`? If not, mark
     * the worker busy and return true. If yes, return false and the
     * caller must NOT run - the request was overtaken by a stop.
     */
    bool BeginRun(quint64 epoch);

    /**@brief Blocks the CALLING thread until no Run() loop is executing.
     * @return false on timeout, in which case the caller must not clear state.
     */
    bool WaitForRunIdle(int timeout_ms);

    /**@brief Stops the worker, waits for it to leave Run(), then resets.
     *
     * The whole of known_issues 62 in one call. Returns false if the
     * worker did not become idle within timeout_ms; on false NOTHING is
     * cleared, because a hung UI is better than a corrupted processor.
     */
    bool StopAndReset(int timeout_ms = 3000);

    /**@brief StopAndReset without the reset: the end of a program.
     *
     * Publishes the stop, wakes every wait and waits for the worker to
     * leave Run(), exactly as StopAndReset does, and then leaves the
     * registers, memory, counters and Undo history alone (known_issues
     * 142; 67's "a finished program keeps its results" for every way a
     * program ends). Returns false on timeout, as StopAndReset does.
     */
    bool StopKeepingState(int timeout_ms = 3000);

    /**@brief True when the program has ended: it ran off its last
     * instruction (and, on a pipeline, drained), or it exited by ecall in
     * a cycle that has not been undone. Undo un-ends it; Redo re-ends it.
     */
    bool ProgramEnded() const;

    /**@brief True when the next step serves an ecall read (a7 = 63, fd 0)
     * and no input is queued, so that step would block its thread until
     * input arrives. The window asks this before a manual step, which runs
     * on the UI thread (known_issues 144).
     */
    bool NextStepWaitsForInput();

    /**@brief The stop path for a caller that IS the run loop.
     *
     * The exit service (StopForProgramExit) calls this from inside
     * Run(), on the worker's own thread. Waiting for that thread
     * to leave Run() can only time out - measured at 3016 ms per ecall -
     * and resetting under it would wipe the program mid-run. This
     * publishes the stop and wakes the waits, and does nothing else.
     *
     * @return false if the caller is NOT the run thread, in which case
     * nothing was done and the caller should use StopAndReset().
     */
    bool StopFromRunLoop();

    /**@brief Serves the ecall in flight: a7 picks the service, a0-a2 are
     * its arguments, exactly as rvss always has (print int/float/double/
     * string, exit, read with its input wait, write).
     *
     * One implementation for all five models (known_issues 66). Reads the
     * ARCHITECTURAL registers, so the caller must call it at a point where
     * every older instruction has written back: rvss's Execute, the
     * pipelines' writeback stage.
     *
     * @param delta the step's undo record; a read's memory and a0 changes
     *              go into it.
     * @return true if the program exited (StopForProgramExit has run).
     */
    bool ServeSyscall(StepDelta &delta);

    /**@brief The exit service's stop: StopFromRunLoop() on the run thread;
     * otherwise (a manual step) it only records the exit for
     * TakeProgramExit(). It never calls StopAndReset(), which would take
     * step_mutex_ a second time from inside StepAndNotify()
     * (known_issues 102).
     */
    void StopForProgramExit();

    /**@brief True once after an exit reached by a manual step; clears it.
     * StepAndNotify() returns false on it, so ProcessorManager::step()
     * treats the exit as the end of the program.
     */
    bool TakeProgramExit();

    /**@brief The PC of the ebreak the latest step retired, if it retired
     * one. Set by that step, cleared by the next step, Undo, Redo and Reset.
     * Atomic, so the UI may ask from its own thread while the run is
     * paused on the ebreak.
     */
    std::optional<uint64_t> EbreakRetiredPc() const;

    /// What may still flush the instruction a pipeline is about to fetch.
    enum class FetchRisk
    {
        None,   ///< it runs: nothing older takes the run elsewhere
        Branch, ///< an older branch takes the run elsewhere if taken
        Jump,   ///< an older jump takes the run elsewhere
    };
    /**@brief Asked at a pause before a fetch: whether the instruction at the
     * PC, once fetched, may be flushed by an older branch or jump and so
     * never run (known_issues 168). A pipeline pauses on a breakpoint when
     * its instruction is fetched, before it can know. A branch or jump
     * whose target is the PC, or leads on to it, takes the run there either
     * way: None. rvss runs one instruction at a time: None.
     */
    virtual FetchRisk NextFetchRisk() const { return FetchRisk::None; }

    /// RAII marker for a Run()/DebugRun() loop body.
    struct RunScope
    {
        explicit RunScope(ProcessorBase &vm) : vm_(vm) { vm_.MarkRunEntered(); }
        ~RunScope() { vm_.MarkRunExited(); }
        RunScope(const RunScope &) = delete;
        RunScope &operator=(const RunScope &) = delete;
        ProcessorBase &vm_;
    };

    bool IsStopRequested() const;
    void ClearStop();

  private:
    /**@brief THE place a stop is cleared. run_state_mutex_ must be held,
     * so that the clear is ordered against StopAndReset's publish.
     */
    void ClearStopLocked();

    /**@brief Drops this StopAndReset's claim on the processor. */
    void EndStopInProgress();

  public:
    /// The per-cycle trace (WP-02). Safe to read from any thread.
    const ExecutionTrace &Trace() const { return trace_; }
    /// The run's stall and flush split, from the trace (WP-05).
    TraceTotals TraceTotalsNow() const { return trace_totals_; }

    virtual void SetActiveWireNames() = 0;
    virtual void setProcessorState() = 0;

    /// Prints a NUL-terminated string to std::cout and returns it.
    std::string PrintString(uint64_t address);
    /// The window's copy of what the program printed (programOutputSignal).
    void EmitProgramOutput(const std::string &text);

    virtual void Run()      = 0;
    virtual void DebugRun() = 0;
    virtual void Step()     = 0;
    /**@brief Executes one step and notifies the ui (circuit, highlights, registers).
     * @return true if the program still has work remaining after this step
     */
    virtual bool StepAndNotify() = 0;
    virtual void Undo()     = 0;
    virtual void Redo()     = 0;
    virtual void Reset()    = 0;
    void DumpState(const std::filesystem::path &filename);

    void ModifyRegister(const std::string &reg_name, uint64_t value);
    void PushInput(const std::string &input)
    {
        std::lock_guard<std::mutex> lock(input_mutex_);
        input_queue_.push_back(input);
        input_cv_.notify_one();
    }
    /// Undo of a step that served a read: its line goes back to the front
    /// of the input queue, so re-executing the read takes it again (112).
    void ReturnConsumedInput(const StepDelta &undone);
    /// Redo of that step: the line is taken from the front again, as the
    /// read did.
    void RetakeConsumedInput(const StepDelta &redone);

    /// The step serving an ebreak records it here; EbreakRetiredPc() reads it.
    void NoteEbreakRetired(uint64_t pc);
    /// The start of every step, and Undo, Redo and Reset.
    void ClearEbreakRetired();
    /**@brief Run() calls this after each step, outside step_mutex_. If the
     * step retired an ebreak and the program goes on, it pauses the run like
     * a breakpoint: pause_requested_ set, status VM_BREAKPOINT_HIT, then
     * processorPausedAtBreakpointSignal. No lock is held while it emits, so
     * a directly connected slot may call RequestResume() (the CLI does).
     * @return true if it paused.
     */
    bool PauseIfEbreakRetired();
  signals:
    // vm state will have all the info like pc,cycles, control signals
    void processorClockedSignal(const ProcessorState &processorState);
    // this will send the list of wire that have to
    void updateCircuitStateSignal(const QList<QString> &wireList);
    // the same cycle with each wire's stage and the stage table's cells;
    // this is what the circuit scene is connected to
    void circuitSnapshotSignal(const Atlas::CircuitSnapshot &snapshot);
    // we emit this signal when vm is paused at breakpoint
    //  so that gui can chane paused button to resume
    void processorPausedAtBreakpointSignal();
    /// Text the program printed (print int/float/double/string, write to
    /// fd 1), exactly as printed. Emitted on whichever thread serves the
    /// ecall; connect with Qt::QueuedConnection.
    void programOutputSignal(const QString &text);
    /// An ecall read is about to wait for input (the queue is empty).
    void inputRequestedSignal();
};

}  // namespace Atlas

#endif // VM_BASE_H

#pragma once
/**
 * @file state_lock.h
 * @brief The lock between the run thread's steps and the UI thread's reads
 *        of the same processor state (known_issues 63).
 *
 * One per processor. The run thread holds it while a step changes the
 * registers, memory, caches and counters (StepAndNotify), and the UI holds
 * it while it reads them (the register, memory and cache tables, the
 * counter getters) or reconfigures a cache. A manual step runs on the UI
 * thread with the worker parked, so it does not take it.
 *
 * The rules, and what enforces them:
 *  - The run thread releases it before it emits: StepAndNotify emits its
 *    clocked and circuit signals after the guarded block, and a step that
 *    prints, asks for input or waits for it lets go first (StateUnguard).
 *  - A signal the caches or the memory emit inside a step goes, on the run
 *    thread, to receivers on the UI thread: Qt queues those itself.
 *  - The one slot connected DIRECTLY under the lock is CacheLiveObserver's
 *    access handler. It must see each access before the next one, so it
 *    runs on the run thread, and it takes only its own mutex, never this
 *    lock; nothing that holds that mutex waits for this lock.
 *  - When a program runs on the UI thread itself (the headless tests call
 *    run() there), the table models' update slots are direct too and run
 *    inside the step. The register, memory and cache tables therefore read
 *    through StateGuardUnlessHeld: on the thread that is stepping, the
 *    step's own hold covers them.
 *  - Taking the lock on a thread that already holds it is a deadlock by
 *    construction, so it aborts at once with a message instead of hanging:
 *    a directly connected slot that takes the lock under the emitter's hold
 *    is caught the first time it runs.
 */
#include <QThread>

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <mutex>

namespace Atlas
{
class StateLock
{
  public:
    void lock()
    {
        const Qt::HANDLE me = QThread::currentThreadId();
        if (owner_.load(std::memory_order_relaxed) == me)
        {
            std::fputs("Atlas: the processor state lock was taken twice on one thread "
                       "(a slot connected directly to a signal emitted under it?)\n",
                       stderr);
            std::abort();
        }
        mutex_.lock();
        owner_.store(me, std::memory_order_relaxed);
    }
    void unlock()
    {
        owner_.store(nullptr, std::memory_order_relaxed);
        mutex_.unlock();
    }
    /// True on the thread that holds it.
    bool heldByThisThread() const
    {
        return owner_.load(std::memory_order_relaxed) == QThread::currentThreadId();
    }

  private:
    std::mutex              mutex_; // std::mutex: the race detector sees it
    std::atomic<Qt::HANDLE> owner_{nullptr};
};

/// Holds a StateLock for a scope. A null lock (no processor yet) holds nothing.
class StateGuard
{
  public:
    explicit StateGuard(StateLock *lock) : lock_(lock)
    {
        if (lock_)
            lock_->lock();
    }
    ~StateGuard()
    {
        if (lock_)
            lock_->unlock();
    }
    StateGuard(const StateGuard &)            = delete;
    StateGuard &operator=(const StateGuard &) = delete;

  private:
    StateLock *lock_;
};

/// Takes the lock unless this thread already holds it: for a reader that can
/// be reached from inside a step on the stepping thread, where the step's
/// hold already covers it. Everywhere else it is a StateGuard.
class StateGuardUnlessHeld
{
  public:
    explicit StateGuardUnlessHeld(StateLock *lock)
        : guard_(lock && !lock->heldByThisThread() ? lock : nullptr)
    {
    }

  private:
    StateGuard guard_;
};

/// Lets go of a StateLock this thread holds, for a scope: the run thread's
/// emits and input wait inside a step. Does nothing if it is not held here.
class StateUnguard
{
  public:
    explicit StateUnguard(StateLock *lock)
        : lock_(lock && lock->heldByThisThread() ? lock : nullptr)
    {
        if (lock_)
            lock_->unlock();
    }
    ~StateUnguard()
    {
        if (lock_)
            lock_->lock();
    }
    StateUnguard(const StateUnguard &)            = delete;
    StateUnguard &operator=(const StateUnguard &) = delete;

  private:
    StateLock *lock_;
};
} // namespace Atlas

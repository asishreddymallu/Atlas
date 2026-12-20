/**
 * @file memory_controller.h
 * @brief Contains the declaration of the MemoryController class for managing memory in the VM.
 * @author Vishank Singh, https://github.com/VishankSingh
 */

#ifndef MEMORY_CONTROLLER_H
#define MEMORY_CONTROLLER_H

#include "config/config.h"
#include "cache/cache.h"
#include "main_memory.h"
#include <QObject>
#include <iostream>
#include <string>
#include <vector>

namespace Atlas
{
/// Everything one processor step changed in the memory system: each cache's
/// lines and counters, and main memory's bytes (known_issues 83).
struct MemorySystemChange
{
    CacheChange l1;
    CacheChange l2;
    CacheChange instruction;
    MainMemoryChange memory;
};

/**
 * @brief The MemoryController class is responsible for managing memory in the VM.
 */
class MemoryController : public QObject
{
    Q_OBJECT
  private:
    StateLock *state_lock_{nullptr};
    MainMemory memory_;       ///< The main memory object.
    Cache l2_cache_;          ///< The second level cache object for even faster memory access.
    Cache l1_cache_;          ///< The cache object for faster memory access. 
    Cache instruction_cache_; ///< The cache object for instructions.

  public:
    MemoryController();

    void reset();

    void writeByte(uint64_t address, uint8_t value);
    void writeHalfWord(uint64_t address, uint16_t value);

    void writeWord(uint64_t address, uint32_t value);

    void writeDoubleWord(uint64_t address, uint64_t value);

    [[nodiscard]] uint8_t readByte(uint64_t address);
    [[nodiscard]] uint16_t readHalfWord(uint64_t address);
    [[nodiscard]] uint32_t readWord(uint64_t address);
    [[nodiscard]] uint64_t readDoubleWord(uint64_t address);
    // Functions to read memory directly with cache bypass
    [[nodiscard]] uint8_t readByte_d(uint64_t address);
    [[nodiscard]] uint16_t readHalfWord_d(uint64_t address);
    [[nodiscard]] uint32_t readWord_d(uint64_t address);
    [[nodiscard]] uint64_t readDoubleWord_d(uint64_t address);
    // Current value of a byte as the program would read it (L1, then L2, then memory),
    // without affecting cache state or statistics. For bookkeeping such as undo/redo.
    [[nodiscard]] uint8_t peekByte(uint64_t address);
    // function to read from instruction cache
    [[nodiscard]] uint32_t readInstruction(uint64_t address);
    // Functions to write directly to memory with cache bypass
    void writeByte_d(uint64_t address, uint8_t value);
    void writeHalfWord_d(uint64_t address, uint16_t value);
    void writeWord_d(uint64_t address, uint32_t value);
    void writeDoubleWord_d(uint64_t address, uint64_t value);

    void printMemory(const uint64_t address, unsigned int rows);
   
    void dumpMemory(std::vector<std::string> args);
    void getMemoryPoint(std::string address);

    // Per-step recording for the processors' Undo/Redo: begin before a step,
    // commit after it, and keep the change in the step's record. revertStep
    // and reapplyStep restore every layer exactly, without counting as
    // accesses. They return false, changing nothing, when a cache has been
    // reconfigured since the step: its recorded lines belong to another
    // geometry, and the caller falls back to writing the bytes through the
    // cache, which keeps the architectural state right.
    // fence.i (known_issues 162): fetch reads through the instruction cache,
    // which is backed by L2, while stores go to L1. Write L1's dirty lines
    // back to L2 and invalidate the instruction cache, so the next fetch
    // sees every earlier store. Counters are kept; inside a recorded step
    // Undo reverses it.
    void fenceI();

    void beginStep();
    [[nodiscard]] MemorySystemChange commitStep();
    bool revertStep(const MemorySystemChange &change);
    bool reapplyStep(const MemorySystemChange &change);
    Cache *getL1Cache();
    Cache *getL2Cache();
    Cache *getInstructionCache();

    /// The owning processor's state lock (state_lock.h), passed on to the
    /// three caches. The memory table holds it while it reads.
    void setStateLock(StateLock *lock)
    {
        state_lock_ = lock;
        l1_cache_.setStateLock(lock);
        l2_cache_.setStateLock(lock);
        instruction_cache_.setStateLock(lock);
    }
    [[nodiscard]] StateLock *stateLock() const { return state_lock_; }
 
    // Cache* GetCache() { return &l1_cache_; }
  signals:
    void memoryUpdated(uint64_t address);
    void memoryResetSignal();
};
}// namespace Atlas
#endif // MEMORY_CONTROLLER_H

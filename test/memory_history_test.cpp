// Per-step change records for Undo/Redo (known_issues 83), layer by layer.
// The processor-level behaviour is in cache_undo_test.cpp; these pin the
// pieces it is built from: Cache, MainMemory and MemoryController.

#include <gtest/gtest.h>

#include "processor/cache/cache.h"
#include "processor/main_memory.h"
#include "processor/memory_controller.h"

using namespace Atlas;

namespace
{
struct LineState
{
    bool valid;
    bool dirty;
    uint64_t tag;
    uint64_t lastAccess;
    std::vector<uint8_t> data;
    bool operator==(const LineState &) const = default;
};

std::vector<LineState> lines(const Cache &cache)
{
    std::vector<LineState> out;
    for (size_t set = 0; set < cache.getSetCount(); ++set)
        for (size_t way = 0; way < cache.getWayCount(); ++way)
        {
            const CacheLine &l = cache.getCacheLine(set, way);
            out.push_back({l.valid, l.dirty, l.tag, l.lastAccess, l.data});
        }
    return out;
}
} // namespace

TEST(CacheStepChange, RevertRestoresLinesAndCountersWithoutCountingAnAccess)
{
    MainMemory ram;
    Cache cache(ram, 1, 16, 2, WritePolicy::WriteBack, AllocationPolicy::WriteAllocate);
    cache.readWord(0);
    const auto linesBefore = lines(cache);
    const size_t hits = cache.getHitCount(), misses = cache.getMissCount();

    cache.beginStep();
    cache.writeWord(0, 0xAABBCCDD); // hit, dirty
    cache.readWord(16);             // miss, fill
    const CacheChange change = cache.commitStep();
    ASSERT_NE(lines(cache), linesBefore);

    ASSERT_TRUE(cache.revertStep(change));
    EXPECT_EQ(lines(cache), linesBefore);
    EXPECT_EQ(cache.getHitCount(), hits);
    EXPECT_EQ(cache.getMissCount(), misses);
}

TEST(CacheStepChange, ReapplyRestoresTheStepsResult)
{
    MainMemory ram;
    Cache cache(ram, 1, 16, 2, WritePolicy::WriteBack, AllocationPolicy::WriteAllocate);
    cache.beginStep();
    cache.writeWord(0, 7);
    cache.readWord(16);
    cache.readWord(32); // evicts the dirty line: a write-back
    const CacheChange change = cache.commitStep();
    const auto linesAfter = lines(cache);
    const size_t writeBacks = cache.getWriteBackCount();
    ASSERT_EQ(writeBacks, 1u);

    ASSERT_TRUE(cache.revertStep(change));
    EXPECT_EQ(cache.getWriteBackCount(), 0u);
    ASSERT_TRUE(cache.reapplyStep(change));
    EXPECT_EQ(lines(cache), linesAfter);
    EXPECT_EQ(cache.getWriteBackCount(), writeBacks);
}

TEST(CacheStepChange, AChangeFromBeforeAReconfigureIsRefused)
{
    MainMemory ram;
    Cache cache(ram, 1, 16, 2);
    cache.beginStep();
    cache.readWord(0);
    const CacheChange change = cache.commitStep();
    cache.reconfigure(cache.getConfig());
    const auto linesNow = lines(cache);
    EXPECT_FALSE(cache.revertStep(change));
    EXPECT_FALSE(cache.reapplyStep(change));
    EXPECT_EQ(lines(cache), linesNow) << "a refused change must leave the cache alone";
}

TEST(CacheStepChange, CommitWithoutBeginIsAnEmptyChange)
{
    MainMemory ram;
    Cache cache(ram, 1, 16, 2);
    cache.readWord(0);
    const CacheChange change = cache.commitStep();
    EXPECT_TRUE(change.lines.empty());
    EXPECT_EQ(change.oldMissCount, change.newMissCount);
}

TEST(MainMemoryStepChange, RevertAndReapplyTheRawBytes)
{
    MainMemory ram;
    ram.writeByte(8, 0x11);
    ram.beginStep();
    ram.writeWord(8, 0xDDCCBBAA);
    ram.writeByte(8, 0x55); // the second change to 8 keeps the first old value
    const MainMemoryChange change = ram.commitStep();
    ASSERT_EQ(change.bytes.size(), 4u);

    ram.revertStep(change);
    EXPECT_EQ(ram.readByte(8), 0x11);
    EXPECT_EQ(ram.readByte(9), 0x00);
    ram.reapplyStep(change);
    EXPECT_EQ(ram.readByte(8), 0x55);
    EXPECT_EQ(ram.readByte(11), 0xDD);
}

TEST(MainMemoryStepChange, WritesOutsideAStepAreNotRecorded)
{
    MainMemory ram;
    ram.writeByte(3, 1);
    ram.beginStep();
    const MainMemoryChange change = ram.commitStep();
    EXPECT_TRUE(change.bytes.empty());
}

TEST(MemorySystemStepChange, RevertRewindsEveryLayer)
{
    MemoryController memory;
    memory.beginStep();
    memory.writeWord(0x1000, 42);
    (void)memory.readInstruction(0x0);
    const MemorySystemChange change = memory.commitStep();

    EXPECT_TRUE(memory.revertStep(change));
    EXPECT_EQ(memory.peekByte(0x1000), 0u);
    EXPECT_EQ(memory.readByte_d(0x1000), 0u);
    EXPECT_EQ(memory.getL1Cache()->getMissCount(), change.l1.oldMissCount);
    EXPECT_EQ(memory.getInstructionCache()->getMissCount(), change.instruction.oldMissCount);
    EXPECT_TRUE(memory.reapplyStep(change));
    EXPECT_EQ(memory.peekByte(0x1000), 42u);
}

TEST(MemorySystemStepChange, RefusedAfterAnyCacheIsReconfigured)
{
    MemoryController memory;
    memory.beginStep();
    memory.writeWord(0x1000, 42);
    const MemorySystemChange change = memory.commitStep();
    Cache &l2 = *memory.getL2Cache();
    l2.reconfigure(l2.getConfig());
    EXPECT_FALSE(memory.revertStep(change));
    EXPECT_EQ(memory.peekByte(0x1000), 42u) << "nothing is changed when refused";
}

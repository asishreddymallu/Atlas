/**
 * @file cache_undo_test.cpp
 * @brief Undo and Redo rewind the whole memory system exactly (known_issues 83).
 *
 * Undo used to rewind memory by writing the old bytes back THROUGH the
 * cache. The architectural state came back right, but the caches did not:
 * the replayed cycles accessed them a second time, and Undo's own writes
 * counted as accesses and allocated lines. Hit, miss, write-back and
 * eviction counts, line state, LRU/FIFO order and the raw main memory the
 * Memory tab shows all depended on how the user got there.
 *
 * Every layer - L1, L2, the instruction cache and main memory - now records
 * what each step changed, and Undo/Redo restore exactly that. Checked on all
 * five models, with the default cache policies and with write-back,
 * write-allocate L1 and L2 (so dirty lines, write-backs and evictions occur):
 *
 *   1. Step k, Undo j, Step j equals an uninterrupted run of k steps;
 *   2. Step k, Undo j, Redo j equals it too;
 *   3. after a cache is reconfigured, the steps recorded before it cannot be
 *      replayed exactly (the geometry changed); Undo then falls back to
 *      writing the old bytes through the cache, which keeps the
 *      architectural state right.
 *
 * Every program is padded, so the no-hazard models are inside their contract.
 */
#include "float_test_support.h"

#include <gtest/gtest.h>

#include <ostream>
#include <string>
#include <tuple>
#include <vector>

using namespace Atlas;
using namespace Atlas::test_support;

namespace Atlas::test_support
{
void PrintTo(Model model, std::ostream *os);
} // namespace Atlas::test_support

namespace
{
constexpr uint64_t kDataBase = 0x10000000ULL;
constexpr int kDataBytes = 320;

// Stores and loads that hit, miss, share and evict lines.
const std::vector<std::string> kProgram = {
    "li a1, 0x10000000", "li t0, 0x1122334455667788", "sd t0, 0(a1)",   "ld t1, 0(a1)",
    "sd t1, 64(a1)",     "sb t0, 130(a1)",            "ld t2, 64(a1)",  "lw t3, 128(a1)",
    "sd t3, 192(a1)",    "ld t4, 0(a1)",              "sh t4, 256(a1)", "ld t5, 192(a1)",
    "sw t5, 4(a1)",      "lbu t6, 6(a1)"};

std::string padded(const std::vector<std::string> &lines)
{
    std::string out = ".text\n";
    for (const std::string &line : lines)
        out += "    " + line + "\n" + kGap;
    return out;
}

struct CacheState
{
    size_t hits = 0, misses = 0, writeBacks = 0, evictions = 0;
    // valid, dirty, tag, lastAccess, insertTime, data
    std::vector<std::tuple<bool, bool, uint64_t, uint64_t, uint64_t, std::vector<uint8_t>>> lines;
    bool operator==(const CacheState &) const = default;
};

CacheState cacheState(const Cache &cache)
{
    CacheState s;
    s.hits = cache.getHitCount();
    s.misses = cache.getMissCount();
    s.writeBacks = cache.getWriteBackCount();
    s.evictions = cache.getEvictionCount();
    for (size_t set = 0; set < cache.getSetCount(); ++set)
        for (size_t way = 0; way < cache.getWayCount(); ++way)
        {
            const CacheLine &l = cache.getCacheLine(set, way);
            s.lines.emplace_back(l.valid, l.dirty, l.tag, l.lastAccess, l.insertTime, l.data);
        }
    return s;
}

struct State
{
    std::vector<uint64_t> x;
    std::vector<uint8_t> view;    ///< what the program reads (peekByte)
    std::vector<uint8_t> rawRam;  ///< main memory itself, as the Memory tab shows it
    CacheState l1, l2, icache;
    uint64_t pc = 0;
    unsigned cycles = 0, retired = 0;
    bool operator==(const State &) const = default;
};

State state(ProcessorBase &p)
{
    State s;
    for (int i = 0; i < 32; ++i)
        s.x.push_back(p.registers_.ReadGpr(i));
    for (int i = 0; i < kDataBytes; ++i)
    {
        s.view.push_back(p.memory_controller_.peekByte(kDataBase + i));
        s.rawRam.push_back(p.memory_controller_.readByte_d(kDataBase + i));
    }
    s.l1 = cacheState(*p.memory_controller_.getL1Cache());
    s.l2 = cacheState(*p.memory_controller_.getL2Cache());
    s.icache = cacheState(*p.memory_controller_.getInstructionCache());
    s.pc = p.program_counter_;
    s.cycles = p.cycle_s_;
    s.retired = p.instructions_retired_;
    return s;
}

std::string describe(const State &got, const State &want)
{
    std::string out;
    if (got.x != want.x)
        out += " registers";
    if (got.view != want.view)
        out += " memory-as-read";
    if (got.rawRam != want.rawRam)
        out += " raw-main-memory";
    auto cache = [&out](const char *name, const CacheState &a, const CacheState &b)
    {
        if (a.hits != b.hits)
            out += std::string(" ") + name + "-hits:" + std::to_string(a.hits) +
                   "!=" + std::to_string(b.hits);
        if (a.misses != b.misses)
            out += std::string(" ") + name + "-misses:" + std::to_string(a.misses) +
                   "!=" + std::to_string(b.misses);
        if (a.writeBacks != b.writeBacks)
            out += std::string(" ") + name + "-writebacks:" + std::to_string(a.writeBacks) +
                   "!=" + std::to_string(b.writeBacks);
        if (a.evictions != b.evictions)
            out += std::string(" ") + name + "-evictions:" + std::to_string(a.evictions) +
                   "!=" + std::to_string(b.evictions);
        if (a.lines != b.lines)
            out += std::string(" ") + name + "-lines";
    };
    cache("L1", got.l1, want.l1);
    cache("L2", got.l2, want.l2);
    cache("I$", got.icache, want.icache);
    if (got.pc != want.pc)
        out += " pc";
    if (got.cycles != want.cycles)
        out += " cycles";
    if (got.retired != want.retired)
        out += " retired";
    return out;
}

enum class Policies
{
    Default,
    WriteBack
};

struct Param
{
    Model model;
    Policies policies;
};

void PrintTo(const Param &param, std::ostream *os)
{
    *os << name(param.model) << (param.policies == Policies::WriteBack ? "/writeback" : "/default");
}

std::vector<Param> allParams()
{
    std::vector<Param> out;
    for (Policies policies : {Policies::Default, Policies::WriteBack})
        for (Model model : allModels())
            out.push_back({model, policies});
    return out;
}

void useWriteBack(Cache &cache)
{
    CacheConfig config = cache.getConfig();
    config.writePolicy = WritePolicy::WriteBack;
    config.allocationPolicy = AllocationPolicy::WriteAllocate;
    cache.reconfigure(config);
}

/// A processor with kProgram loaded. rvss prints a line per step, so every
/// call is made with stdout captured.
struct Machine
{
    std::unique_ptr<ProcessorBase> p;

    Machine(const Param &param, const QTemporaryDir &dir, int serial)
    {
        const std::string path = dir.path().toStdString() + "/cu" + std::to_string(serial) + ".s";
        {
            std::ofstream file(path);
            file << padded(kProgram);
        }
        setupVmStateDirectory();
        p = makeProcessor(param.model);
        if (param.policies == Policies::WriteBack)
        {
            useWriteBack(*p->memory_controller_.getL2Cache());
            useWriteBack(*p->memory_controller_.getL1Cache());
        }
        p->LoadProgram(assemble(path));
        p->SetBreakpoints({});
    }
    template <typename F> void quietly(F body)
    {
        testing::internal::CaptureStdout();
        body();
        (void)testing::internal::GetCapturedStdout();
    }
    bool step()
    {
        bool more = false;
        quietly([&] { more = p->StepAndNotify(); });
        return more;
    }
    void step(int n)
    {
        quietly([&] {
            for (int i = 0; i < n; ++i)
                p->StepAndNotify();
        });
    }
    void undo(int n)
    {
        quietly([&] {
            for (int i = 0; i < n; ++i)
                p->Undo();
        });
    }
    void redo(int n)
    {
        quietly([&] {
            for (int i = 0; i < n; ++i)
                p->Redo();
        });
    }
};

int gSerial = 0;

/// after[k] = the state after k uninterrupted steps.
std::vector<State> straight(const Param &param, const QTemporaryDir &dir)
{
    Machine m(param, dir, gSerial++);
    std::vector<State> after{state(*m.p)};
    for (int k = 1; k <= 1000; ++k)
    {
        const bool more = m.step();
        after.push_back(state(*m.p));
        if (!more)
            break;
    }
    return after;
}
} // namespace

class CacheUndo : public testing::TestWithParam<Param>
{
};

INSTANTIATE_TEST_SUITE_P(AllModels, CacheUndo, testing::ValuesIn(allParams()),
                         [](const testing::TestParamInfo<Param> &info)
                         {
                             std::string label = std::string(name(info.param.model)) +
                                                 (info.param.policies == Policies::WriteBack
                                                      ? "_writeback"
                                                      : "_default");
                             for (char &c : label)
                                 if (c == '-')
                                     c = '_';
                             return label;
                         });

TEST_P(CacheUndo, StepKUndoJStepJMatchesAnUninterruptedRun)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const std::vector<State> after = straight(GetParam(), dir);
    const int steps = static_cast<int>(after.size()) - 1;
    ASSERT_GT(steps, 10);

    int failures = 0;
    for (int k = 1; k <= steps && failures < 5; ++k)
    {
        for (int j : {1, 2, 3, k})
        {
            if (j > k || (j == k && k <= 3))
                continue;
            Machine m(GetParam(), dir, gSerial++);
            m.step(k);
            m.undo(j);
            const State back = state(*m.p);
            m.step(j);
            const State again = state(*m.p);
            if (!(back == after[k - j]) || !(again == after[k]))
            {
                ADD_FAILURE() << "step " << k << ", undo " << j << ":"
                              << describe(back, after[k - j]) << " | step " << j
                              << " again:" << describe(again, after[k]);
                ++failures;
            }
        }
    }
}

TEST_P(CacheUndo, StepKUndoJRedoJMatchesAnUninterruptedRun)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const std::vector<State> after = straight(GetParam(), dir);
    const int steps = static_cast<int>(after.size()) - 1;
    ASSERT_GT(steps, 10);

    int failures = 0;
    for (int k = 1; k <= steps && failures < 5; ++k)
    {
        for (int j : {1, 3, k})
        {
            if (j > k || (j == k && k <= 3))
                continue;
            Machine m(GetParam(), dir, gSerial++);
            m.step(k);
            m.undo(j);
            m.redo(j);
            const State got = state(*m.p);
            if (!(got == after[k]))
            {
                ADD_FAILURE() << "step " << k << ", undo " << j << ", redo " << j << ":"
                              << describe(got, after[k]);
                ++failures;
            }
        }
    }
}

// The steps recorded before a reconfigure refer to the old geometry; they
// cannot be replayed into the new one. Undo must still bring the program's
// view of memory and the registers back.
TEST_P(CacheUndo, UndoAfterAReconfigureKeepsTheArchitecturalState)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const std::vector<State> after = straight(GetParam(), dir);
    const int steps = static_cast<int>(after.size()) - 1;
    ASSERT_GT(steps, 10);

    Machine m(GetParam(), dir, gSerial++);
    m.step(steps);
    Cache &l1 = *m.p->memory_controller_.getL1Cache();
    l1.reconfigure(l1.getConfig()); // same geometry, new generation: the lines are gone
    m.undo(steps);
    const State back = state(*m.p);
    EXPECT_EQ(back.x, after[0].x);
    EXPECT_EQ(back.view, after[0].view) << "the program's view of memory";
    EXPECT_EQ(back.pc, after[0].pc);
}

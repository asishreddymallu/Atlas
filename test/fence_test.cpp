// fence, fence.i and fence_i (known_issues 55, 141, 162).
//
// fence and fence_i parsed, but the code generator had no encoding for them
// and threw "Invalid instruction type"; fence.i (the RISC-V spelling) was not
// accepted at all. Now fence assembles to 0x0FF0000F (pred = succ = iorw),
// fence.i and fence_i to 0x0000100F.
//
// fence retires as a no-op, which is correct: there is one hart, so there
// is no other observer for it to order memory against.
//
// fence.i makes earlier stores to code visible to fetch (Zifencei, known_issues
// 162). Atlas fetches through its own instruction cache (backed by L2) while
// stores go to the L1 data cache, and the pipelines hold younger instructions
// already fetched in IF and ID. So fence.i writes the L1 data cache's dirty
// lines back to L2, invalidates the instruction cache, and in the pipelines
// is served at writeback like a CSR instruction: everything younger is
// flushed and refetched from pc + 4. The invalidate keeps the counters and is
// recorded for Undo like any other change to a line.
//
// fence with explicit pred/succ operands is not supported yet; it must say
// so, not throw from the code generator.

#include <gtest/gtest.h>

#include <memory>
#include <sstream>
#include <string>
#include <tuple>
#include <type_traits>
#include <vector>

#include "assembler/assembler.h"
#include "common/instructions.h"
#include "processor/rv5s/rv5s_processor_h_f.h"
#include "processor/rv5s/rv5s_processor_h_nf.h"
#include "processor/rv5s/rv5s_processor_nh_f.h"
#include "processor/rv5s/rv5s_processor_nh_nf.h"
#include "processor/memory_controller.h"
#include "processor/rvss/rvss_processor.h"
#include "utils/utils.h"

namespace
{

Atlas::AssembledProgram assembleSource(const std::string &source)
{
    std::istringstream stream(source);
    return Atlas::assemble(stream);
}

uint32_t onlyWord(const std::string &line)
{
    const Atlas::AssembledProgram program = assembleSource(line + "\n");
    EXPECT_EQ(program.text_buffer.size(), 1u) << line;
    return program.text_buffer.empty() ? 0 : program.text_buffer[0];
}

std::string streamError(const std::string &source)
{
    std::istringstream stream(source);
    try
    {
        Atlas::assemble(stream);
    }
    catch (const std::exception &e)
    {
        return e.what();
    }
    return "";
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

// Dependent instructions are padded so the program gives the same answer on
// the variants without hazard detection or forwarding.
constexpr const char *kPad = "addi x0, x0, 0\n"
                             "addi x0, x0, 0\n"
                             "addi x0, x0, 0\n";

// Four nops: a result reaches writeback before the next instruction decodes,
// on the variants with no hazard detection and no forwarding.
constexpr const char *kGap = "nop\nnop\nnop\nnop\n";

void useWriteBack(Atlas::Cache &cache)
{
    Atlas::CacheConfig config = cache.getConfig();
    config.writePolicy = Atlas::WritePolicy::WriteBack;
    config.allocationPolicy = Atlas::AllocationPolicy::WriteAllocate;
    cache.reconfigure(config);
}

/// Like runSource, with the L1 data cache made write-back first, so a store
/// sits in a dirty L1 line instead of reaching L2.
template <typename VmType>
std::unique_ptr<VmType> runSourceWriteBack(const std::string &source)
{
    Atlas::setupVmStateDirectory();
    auto vm = std::make_unique<VmType>();
    useWriteBack(*vm->memory_controller_.getL1Cache());
    vm->LoadProgram(assembleSource(source));
    vm->DebugRun();
    return vm;
}

// Probe 1: the target is fetched while the store is still in flight (in the
// pipelines it is in IF/ID when the store writes memory). The store and
// fence.i follow each other with no padding on purpose.
//   0 jal t0, here (t0 = 4); 4 lui; 24 addi; 44 sw; 48 fence.i; 52 target
const std::string kProbeStoreBeforeTheTargetIsFetched = std::string("jal t0, here\n"
                                                                     "here:\n"
                                                                     "lui t1, 0x200\n") +
                                                         kGap + "addi t1, t1, 0x513\n" + kGap +
                                                         "sw t1, 48(t0)\n" // writes 52
                                                         "fence.i\n"
                                                         "addi x10, x0, 1\n";

// Probe 2: the target ran once, so its line is in the instruction cache; it
// is rewritten, fence.i, and a jump goes back to it.
//   0 jal; 4 lui; 24 addi; 44 addi x11; 64 target; 68 bne; 72 addi x11;
//   76 sw; 80 fence.i; 84 j target; 88 done
const std::string kProbeStoreAfterTheTargetWasFetched =
    std::string("jal t0, here\n"
                "here:\n"
                "lui t1, 0x200\n") +
    kGap + "addi t1, t1, 0x513\n" + kGap + "addi x11, x0, 0\n" + kGap +
    "target:\n"
    "addi x10, x0, 1\n"
    "bne x11, x0, done\n"
    "addi x11, x0, 1\n"
    "sw t1, 60(t0)\n" // writes 64
    "fence.i\n"
    "j target\n"
    "done:\n"
    "nop\n";

} // namespace

TEST(Fence, FenceAssemblesToIorwIorw)
{
    EXPECT_EQ(onlyWord("fence"), 0x0FF0000Fu);
}

TEST(Fence, FenceDotIAssemblesToTheZifenceiWord)
{
    EXPECT_EQ(onlyWord("fence.i"), 0x0000100Fu);
}

TEST(Fence, FenceUnderscoreIIsTheSameInstruction)
{
    EXPECT_EQ(onlyWord("fence_i"), 0x0000100Fu);
}

TEST(Fence, FenceUnderscoreIIsRecordedAsFenceDotI)
{
    const Atlas::AssembledProgram program = assembleSource("fence_i\n");
    ASSERT_EQ(program.intermediate_code.size(), 1u);
    EXPECT_EQ(program.intermediate_code[0].first.getOpcode(), "fence.i");
}

TEST(Fence, ExplicitOperandsAreRejectedAsNotSupportedYet)
{
    const std::string message = streamError(".text\nfence rw, rw\n");
    ASSERT_FALSE(message.empty()) << "fence rw, rw assembled";
    EXPECT_NE(message.find("line 2"), std::string::npos) << message;
    EXPECT_NE(message.find("not supported yet"), std::string::npos) << message;
    EXPECT_EQ(message.find("Invalid instruction type"), std::string::npos) << message;
}

TEST(Fence, OperandsOnFenceDotIAreRejected)
{
    const std::string message = streamError("fence.i x5\n");
    ASSERT_FALSE(message.empty()) << "fence.i x5 assembled";
    EXPECT_NE(message.find("Expected: fence.i"), std::string::npos) << message;
}

template <typename VmType>
class FenceRuns : public ::testing::Test
{
};

using AllModels = ::testing::Types<Atlas::RVSSProcessor, Atlas::RV5StageProcessorHF,
                                   Atlas::RV5StageProcessorHNF, Atlas::RV5StageProcessorNHF,
                                   Atlas::RV5StageProcessorNHNF>;
TYPED_TEST_SUITE(FenceRuns, AllModels);

// A store, a fence, then a load of the same word: the fences change no
// result, and the instructions around them run exactly once (fence.i's flush
// refetches only what had not run yet).
TYPED_TEST(FenceRuns, FencesLeaveTheProgramsResultsAlone)
{
    auto vm = runSource<TypeParam>(std::string(".data\n"
                                               "w: .word 0\n"
                                               ".text\n"
                                               "la x7, w\n"
                                               "addi x5, x0, 1\n") +
                                   kPad +
                                   "sw x5, 0(x7)\n"
                                   "fence\n" +
                                   kPad +
                                   "lw x6, 0(x7)\n"
                                   "fence.i\n"
                                   "fence_i\n" +
                                   kPad +
                                   "addi x6, x6, 2\n"
                                   "addi x8, x8, 1\n");
    EXPECT_EQ(vm->registers_.ReadGpr(5), 1u);
    EXPECT_EQ(vm->registers_.ReadGpr(6), 3u);
    EXPECT_EQ(vm->registers_.ReadGpr(8), 1u); // ran once, so nothing was refetched twice
    EXPECT_EQ(vm->registers_.ReadGpr(0), 0u);
}

// The processor view labels each stage cell with disassemble(); fence and
// fence.i must not show as unknown(0x...) now that they reach the models.
TEST(Fence, DisassemblesToItsMnemonic)
{
    EXPECT_EQ(Atlas::instruction_set::disassemble(onlyWord("fence")), "fence");
    EXPECT_EQ(Atlas::instruction_set::disassemble(onlyWord("fence.i")), "fence.i");
    EXPECT_EQ(Atlas::instruction_set::disassemble(onlyWord("fence_i")), "fence.i");
}

// ── fence.i makes stores to code visible (known_issues 162) ─────────────
//
// Each probe stores the word for addi x10, x0, 2 over a later
// addi x10, x0, 1, runs fence.i, then reaches the rewritten instruction.
// Zifencei says x10 must be 2. Before 162 was fixed, probe 1 gave 1 on the
// pipelines (the old word, already in IF/ID) and probe 2 gave 1 on every
// model (the stale instruction-cache line).

TYPED_TEST(FenceRuns, FenceI_StoreBeforeTheTargetIsFetched)
{
    auto vm = runSource<TypeParam>(kProbeStoreBeforeTheTargetIsFetched);
    EXPECT_EQ(vm->registers_.ReadGpr(10), 2u);
}

TYPED_TEST(FenceRuns, FenceI_StoreAfterTheTargetWasFetched)
{
    auto vm = runSource<TypeParam>(kProbeStoreAfterTheTargetWasFetched);
    EXPECT_EQ(vm->registers_.ReadGpr(11), 1u); // the loop ran twice
    EXPECT_EQ(vm->registers_.ReadGpr(10), 2u);
}

// With a write-back L1 the store stays in a dirty L1 line; the instruction
// cache refills from L2, so fence.i must write L1 back as well as invalidate.
TYPED_TEST(FenceRuns, FenceI_WritesBackAWriteBackL1)
{
    auto vm = runSourceWriteBack<TypeParam>(kProbeStoreAfterTheTargetWasFetched);
    EXPECT_EQ(vm->registers_.ReadGpr(11), 1u);
    EXPECT_EQ(vm->registers_.ReadGpr(10), 2u);
    EXPECT_GE(vm->memory_controller_.getL1Cache()->getWriteBackCount(), 1u);
}

// fence_i is the same instruction.
TYPED_TEST(FenceRuns, FenceUnderscoreIMakesTheStoreVisibleToo)
{
    std::string source = kProbeStoreAfterTheTargetWasFetched;
    source.replace(source.find("fence.i"), 7, "fence_i");
    auto vm = runSource<TypeParam>(source);
    EXPECT_EQ(vm->registers_.ReadGpr(10), 2u);
}

// The pipelines serve fence.i at writeback with the CSR instructions' flush,
// so it costs exactly what a CSR instruction costs; rvss, one cycle.
TYPED_TEST(FenceRuns, FenceICostsWhatACsrInstructionCosts)
{
    const std::string around = "addi x5, x0, 1\n"
                               "@\n"
                               "addi x6, x0, 2\n"
                               "addi x7, x0, 3\n";
    std::string withFence = around, withCsr = around;
    withFence.replace(withFence.find('@'), 1, "fence.i");
    withCsr.replace(withCsr.find('@'), 1, "csrrs x0, fflags, x0");
    auto a = runSource<TypeParam>(withFence);
    auto b = runSource<TypeParam>(withCsr);
    EXPECT_EQ(a->cycle_s_, b->cycle_s_);
    EXPECT_EQ(a->instructions_retired_, 4u);
    EXPECT_EQ(a->registers_.ReadGpr(7), 3u);
}

// The trace names the redirect, so the pipeline view can say why the younger
// instructions were flushed.
TYPED_TEST(FenceRuns, FenceIIsTracedAsAFenceIRedirect)
{
    if constexpr (std::is_same_v<TypeParam, Atlas::RVSSProcessor>)
    {
        GTEST_SKIP() << "rvss has no pipeline to redirect";
    }
    else
    {
        auto vm = runSource<TypeParam>("addi x5, x0, 1\n"
                                       "fence.i\n"
                                       "addi x6, x0, 2\n");
        int fenceRedirects = 0;
        for (const auto &record : vm->Trace().all())
            if (record.redirect.kind == Atlas::RedirectKind::FenceI)
                ++fenceRedirects;
        EXPECT_EQ(fenceRedirects, 1);
        EXPECT_STREQ(Atlas::redirectKindName(Atlas::RedirectKind::FenceI), "fence.i");
    }
}

// Undo across fence.i puts the instruction cache's lines and counters back;
// stepping forward again gives the same machine as before.
TYPED_TEST(FenceRuns, UndoAcrossFenceIRestoresTheInstructionCache)
{
    Atlas::setupVmStateDirectory();
    auto vm = std::make_unique<TypeParam>();
    useWriteBack(*vm->memory_controller_.getL1Cache());
    vm->LoadProgram(assembleSource(kProbeStoreAfterTheTargetWasFetched));
    vm->SetBreakpoints({});
    Atlas::ProcessorBase *p = vm.get();
    const Atlas::Cache &icache = *vm->memory_controller_.getInstructionCache();
    const Atlas::Cache &l1 = *vm->memory_controller_.getL1Cache();
    auto lines = [](const Atlas::Cache &c)
    {
        std::vector<std::tuple<bool, bool, uint64_t, uint64_t, std::vector<uint8_t>>> out;
        for (size_t set = 0; set < c.getSetCount(); ++set)
            for (size_t way = 0; way < c.getWayCount(); ++way)
            {
                const Atlas::CacheLine &l = c.getCacheLine(set, way);
                out.emplace_back(l.valid, l.dirty, l.tag, l.lastAccess, l.data);
            }
        return out;
    };
    const auto icacheAtStart = lines(icache);
    const auto l1AtStart = lines(l1);

    // rvss prints a line per step: captured around the stepping only, so a
    // failure message (also on stdout) is not swallowed.
    testing::internal::CaptureStdout();
    // The call that returns false has still run a step (the last one), so it
    // is counted; an Undo too many on an empty history does nothing.
    int steps = 0;
    while (steps < 500)
    {
        ++steps;
        if (!p->StepAndNotify())
            break;
    }
    (void)testing::internal::GetCapturedStdout();
    const auto icacheAtEnd = lines(icache);
    const size_t hitsAtEnd = icache.getHitCount(), missesAtEnd = icache.getMissCount();
    const size_t l1WriteBacksAtEnd = l1.getWriteBackCount();
    ASSERT_EQ(vm->registers_.ReadGpr(10), 2u);

    testing::internal::CaptureStdout();
    for (int i = 0; i < steps; ++i)
        p->Undo();
    (void)testing::internal::GetCapturedStdout();
    EXPECT_EQ(lines(icache), icacheAtStart);
    EXPECT_EQ(lines(l1), l1AtStart);
    EXPECT_EQ(icache.getHitCount(), 0u);
    EXPECT_EQ(icache.getMissCount(), 0u);
    EXPECT_EQ(l1.getWriteBackCount(), 0u);

    testing::internal::CaptureStdout();
    for (int i = 0; i < steps; ++i)
        p->StepAndNotify();
    (void)testing::internal::GetCapturedStdout();
    EXPECT_EQ(lines(icache), icacheAtEnd);
    EXPECT_EQ(icache.getHitCount(), hitsAtEnd);
    EXPECT_EQ(icache.getMissCount(), missesAtEnd);
    EXPECT_EQ(l1.getWriteBackCount(), l1WriteBacksAtEnd);
    EXPECT_EQ(vm->registers_.ReadGpr(10), 2u);
}

// ── The memory side of fence.i, on its own ───────────────────────────────

TEST(FenceIMemory, WritesBackDirtyL1LinesAndKeepsThemValid)
{
    Atlas::MemoryController memory;
    useWriteBack(*memory.getL1Cache());
    memory.writeWord(0x40, 0x00200513);
    const Atlas::Cache &l1 = *memory.getL1Cache();
    ASSERT_EQ(l1.getWriteBackCount(), 0u);
    const size_t hits = l1.getHitCount(), misses = l1.getMissCount();

    memory.fenceI();
    EXPECT_EQ(l1.getWriteBackCount(), 1u);
    EXPECT_EQ(l1.getHitCount(), hits) << "a write-back is not an access";
    EXPECT_EQ(l1.getMissCount(), misses);
    const size_t set = l1.getSetIndex(0x40);
    bool stillCached = false;
    for (size_t way = 0; way < l1.getWayCount(); ++way)
    {
        const Atlas::CacheLine &line = l1.getCacheLine(set, way);
        if (line.valid && line.tag == l1.getTag(0x40))
        {
            stillCached = true;
            EXPECT_FALSE(line.dirty);
        }
    }
    EXPECT_TRUE(stillCached) << "the line stays valid, now clean";
    EXPECT_EQ(memory.readInstruction(0x40), 0x00200513u) << "fetch sees the stored word";
}

TEST(FenceIMemory, InvalidatesTheInstructionCacheAndKeepsItsCounters)
{
    Atlas::MemoryController memory;
    (void)memory.readInstruction(0x0);
    (void)memory.readInstruction(0x40);
    const Atlas::Cache &icache = *memory.getInstructionCache();
    const size_t hits = icache.getHitCount(), misses = icache.getMissCount();
    const size_t evictions = icache.getEvictionCount();

    memory.fenceI();
    for (size_t set = 0; set < icache.getSetCount(); ++set)
        for (size_t way = 0; way < icache.getWayCount(); ++way)
            EXPECT_FALSE(icache.getCacheLine(set, way).valid);
    EXPECT_EQ(icache.getHitCount(), hits);
    EXPECT_EQ(icache.getMissCount(), misses);
    EXPECT_EQ(icache.getEvictionCount(), evictions) << "an invalidate is not an eviction";
}

TEST(FenceIMemory, IsRecordedLikeAnyOtherChangeToALine)
{
    Atlas::MemoryController memory;
    useWriteBack(*memory.getL1Cache());
    memory.writeWord(0x40, 7);
    (void)memory.readInstruction(0x40);
    memory.beginStep();
    memory.fenceI();
    const Atlas::MemorySystemChange change = memory.commitStep();
    ASSERT_TRUE(memory.revertStep(change));
    const Atlas::Cache &icache = *memory.getInstructionCache();
    bool anyValid = false;
    for (size_t set = 0; set < icache.getSetCount(); ++set)
        for (size_t way = 0; way < icache.getWayCount(); ++way)
            anyValid = anyValid || icache.getCacheLine(set, way).valid;
    EXPECT_TRUE(anyValid) << "the invalidated line is back after revert";
    EXPECT_EQ(memory.getL1Cache()->getWriteBackCount(), 0u);
}

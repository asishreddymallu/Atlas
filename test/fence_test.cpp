// fence, fence.i and fence_i (known_issues 55, 141, 162).
//
// fence and fence_i parsed, but the code generator had no encoding for them
// and threw "Invalid instruction type"; fence.i (the RISC-V spelling) was not
// accepted at all. Now fence assembles to 0x0FF0000F (pred = succ = iorw),
// fence.i and fence_i to 0x0000100F, and on every model both retire as
// no-ops.
//
// For fence that is correct: there is one hart, so there is no other
// observer for it to order memory against.
//
// For fence.i it is not. Atlas fetches through its own instruction cache
// while stores go to the L1 data cache, and the pipelines hold younger
// instructions already fetched in IF and ID. A no-op fence.i therefore does
// not make a store to code visible (known_issues 162). The
// FenceI_CurrentLimitation_* tests pin today's behaviour; Phase 1b
// implements fence.i and flips their expectations.
//
// fence with explicit pred/succ operands is not supported yet; it must say
// so, not throw from the code generator.

#include <gtest/gtest.h>

#include <memory>
#include <sstream>
#include <string>
#include <type_traits>

#include "assembler/assembler.h"
#include "common/instructions.h"
#include "processor/rv5s/rv5s_processor_h_f.h"
#include "processor/rv5s/rv5s_processor_h_nf.h"
#include "processor/rv5s/rv5s_processor_nh_f.h"
#include "processor/rv5s/rv5s_processor_nh_nf.h"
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

// A store, a fence, then a load of the same word: the fences change nothing,
// and the instructions around them run exactly once.
TYPED_TEST(FenceRuns, FencesRetireAsNoOps)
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

// ── fence.i: current limitation (known_issues 162) ─────────────────────────
//
// Each program stores the word for addi x10, x0, 2 over a later
// addi x10, x0, 1, runs fence.i, then reaches the rewritten instruction.
// Zifencei says x10 must be 2. These tests pin what Atlas does TODAY;
// Phase 1b makes fence.i work and flips every expectation to 2.

// Probe 1: the target has not been fetched before the store.
TYPED_TEST(FenceRuns, FenceI_CurrentLimitation_StoreBeforeTheTargetIsFetched)
{
    // here = 4; li is lui + addi (4, 8); sw 12; fence.i 16; target 20.
    const std::string source = "jal t0, here\n"
                               "here:\n"
                               "li t1, 0x00200513\n" // addi x10, x0, 2
                               "sw t1, 16(t0)\n"
                               "fence.i\n"
                               "addi x10, x0, 1\n";
    ASSERT_EQ(assembleSource(source).text_buffer.size(), 6u);
    auto vm = runSource<TypeParam>(source);
    if constexpr (std::is_same_v<TypeParam, Atlas::RVSSProcessor>)
    {
        // rvss fetches the target's line only after the store: new word.
        EXPECT_EQ(vm->registers_.ReadGpr(10), 2u);
    }
    else
    {
        // The pipelines fetched the target into IF/ID before the store, and
        // fence.i does not flush it: the old word runs. Phase 1b: 2.
        EXPECT_EQ(vm->registers_.ReadGpr(10), 1u);
    }
}

// Probe 2: the target ran once, so its line is in the I-cache; it is then
// rewritten, fence.i, and a jump goes back to it. The jump refetches on
// every model, so only the stale I-cache line can run the old word.
TYPED_TEST(FenceRuns, FenceI_CurrentLimitation_StoreAfterTheTargetWasFetched)
{
    const std::string source = "jal t0, here\n"      // 0: t0 = 4
                               "here:\n"
                               "li t1, 0x00200513\n" // 4, 8: addi x10, x0, 2
                               "addi x11, x0, 0\n"   // 12
                               "target:\n"
                               "addi x10, x0, 1\n"   // 16
                               "bne x11, x0, done\n" // 20
                               "addi x11, x0, 1\n"   // 24
                               "sw t1, 12(t0)\n"     // 28: writes 16
                               "fence.i\n"           // 32
                               "j target\n"          // 36
                               "done:\n"
                               "nop\n";              // 40
    ASSERT_EQ(assembleSource(source).text_buffer.size(), 11u);
    auto vm = runSource<TypeParam>(source);
    EXPECT_EQ(vm->registers_.ReadGpr(11), 1u); // the loop ran twice
    // All five run the stale word from the I-cache. Phase 1b: 2.
    EXPECT_EQ(vm->registers_.ReadGpr(10), 1u);
}

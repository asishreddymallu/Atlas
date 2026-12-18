// ebreak (known_issues 120).
//
// It assembled to 0x00001073 (funct3 001), which every model executed as
// csrrw x0, 0x000, x0. The spec word is 0x00100073: SYSTEM, funct3 0, imm 1.
// With the right word it shares funct3 0 with ecall, so the models must tell
// them apart by imm: ebreak retires as a no-op and is never served as a
// syscall. (Pausing the run like a breakpoint is Phase 1b.)

#include <gtest/gtest.h>

#include <memory>
#include <sstream>
#include <string>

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

template <typename VmType>
std::unique_ptr<VmType> runSource(const std::string &source)
{
    Atlas::setupVmStateDirectory();
    auto vm = std::make_unique<VmType>();
    vm->LoadProgram(assembleSource(source));
    vm->DebugRun();
    return vm;
}

} // namespace

TEST(Ebreak, AssemblesToTheSpecWord)
{
    const Atlas::AssembledProgram program = assembleSource("ebreak\n");
    ASSERT_EQ(program.text_buffer.size(), 1u);
    EXPECT_EQ(program.text_buffer[0], 0x00100073u);
}

TEST(Ebreak, EcallIsUnchanged)
{
    const Atlas::AssembledProgram program = assembleSource("ecall\n");
    ASSERT_EQ(program.text_buffer.size(), 1u);
    EXPECT_EQ(program.text_buffer[0], 0x00000073u);
}

TEST(Ebreak, AssembledWordDisassemblesAsEbreak)
{
    const Atlas::AssembledProgram program = assembleSource("ebreak\n");
    ASSERT_EQ(program.text_buffer.size(), 1u);
    EXPECT_EQ(Atlas::instruction_set::disassemble(program.text_buffer[0]), "ebreak");
}

template <typename VmType>
class EbreakRuns : public ::testing::Test
{
};

using AllModels = ::testing::Types<Atlas::RVSSProcessor, Atlas::RV5StageProcessorHF,
                                   Atlas::RV5StageProcessorHNF, Atlas::RV5StageProcessorNHF,
                                   Atlas::RV5StageProcessorNHNF>;
TYPED_TEST_SUITE(EbreakRuns, AllModels);

// a7 = 10 is the exit syscall. Served as an ecall, ebreak would end the
// program before the addi, leaving x5 = 0 and exit_cycle_ set. (exit_cycle_,
// not output_status_: rvss overwrites the status after the exit step.)
TYPED_TEST(EbreakRuns, RetiresAsANoOpAndIsNotServedAsASyscall)
{
    auto vm = runSource<TypeParam>("li a7, 10\n"
                                   "li a0, 3\n"
                                   "ebreak\n"
                                   "addi x5, x0, 7\n");
    EXPECT_EQ(vm->registers_.ReadGpr(5), 7u);
    EXPECT_EQ(vm->registers_.ReadGpr(10), 3u);
    EXPECT_FALSE(vm->exit_cycle_.has_value());
    EXPECT_EQ(vm->instructions_retired_, 4u);
}

// ecall with the same registers still exits: the imm test must not catch it.
TYPED_TEST(EbreakRuns, EcallWithTheSameRegistersStillExits)
{
    auto vm = runSource<TypeParam>("li a7, 10\n"
                                   "li a0, 3\n"
                                   "ecall\n"
                                   "addi x5, x0, 7\n");
    EXPECT_EQ(vm->registers_.ReadGpr(5), 0u);
    EXPECT_TRUE(vm->exit_cycle_.has_value());
}

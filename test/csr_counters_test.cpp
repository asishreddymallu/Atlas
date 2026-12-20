// cycle, instret, rdcycle/rdinstret and numeric CSR addresses
// (known_issues 117).
//
// Only fflags, frm and fcsr could be named, and a CSR operand had to be one
// of those names. Now:
//   - cycle (0xC00) and instret (0xC02) are accepted at the CSR operand
//     sites only. They are not lexer keywords, so labels named cycle: and
//     instret: keep working.
//   - A numeric address is accepted when it names a CSR Atlas implements
//     (0x001-0x003, 0xC00, 0xC02). Any other in 0..0xFFF is "not
//     implemented in Atlas"; above 0xFFF is "out of range".
//   - Writing a read-only CSR (address bits [11:10] == 0b11) is a parse
//     error: csrrw/csrrwi always write; csrrs/csrrc(i) write when rs1/uimm
//     is not 0.
//   - Reads are live: cycle is the model's cycle count, instret its retired
//     count, both as they stood before the reading instruction retired.

#include <gtest/gtest.h>

#include <memory>
#include <sstream>
#include <string>
#include <type_traits>

#include "assembler/assembler.h"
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

void expectRejected(const std::string &line, const std::string &fragment)
{
    const std::string message = streamError(line + "\n");
    ASSERT_FALSE(message.empty()) << line << " assembled";
    EXPECT_NE(message.find(fragment), std::string::npos) << line << " -> " << message;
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

// csrrs x5, <csr>, x0
constexpr uint32_t readWord(uint32_t csr)
{
    return (csr << 20) | (0b010u << 12) | (5u << 7) | 0b1110011u;
}

} // namespace

// ── Names and numbers ──────────────────────────────────────────────────────

TEST(CsrCounters, CycleAndInstretAreNamedAtTheCsrOperand)
{
    EXPECT_EQ(onlyWord("csrr x5, cycle"), readWord(0xC00));
    EXPECT_EQ(onlyWord("csrr x5, instret"), readWord(0xC02));
    EXPECT_EQ(onlyWord("csrrs x5, cycle, x0"), readWord(0xC00));
    EXPECT_EQ(onlyWord("csrrsi x5, instret, 0"), readWord(0xC02) | (0b100u << 12));
}

TEST(CsrCounters, NumericAddressesAssemble)
{
    EXPECT_EQ(onlyWord("csrrs x5, 0xC00, x0"), readWord(0xC00));
    EXPECT_EQ(onlyWord("csrrs x5, 3072, x0"), readWord(0xC00));
    EXPECT_EQ(onlyWord("csrr x5, 0x003"), onlyWord("csrr x5, fcsr"));
    EXPECT_EQ(onlyWord("csrw 0x001, x6"), onlyWord("csrw fflags, x6"));
    EXPECT_EQ(onlyWord("csrrwi x0, 0x002, 3"), onlyWord("csrrwi x0, frm, 3"));
}

TEST(CsrCounters, RdcycleAndRdinstretAreCsrrReads)
{
    EXPECT_EQ(onlyWord("rdcycle x5"), readWord(0xC00));
    EXPECT_EQ(onlyWord("rdinstret x5"), readWord(0xC02));
    EXPECT_EQ(onlyWord("rdcycle t0"), readWord(0xC00));
}

TEST(CsrCounters, AddressAboveTwelveBitsIsRejected)
{
    expectRejected("csrrs x5, 0x1000, x0", "out of range");
    expectRejected("csrr x5, 4096", "out of range");
}

TEST(CsrCounters, UnimplementedNumericAddressesAreRejected)
{
    expectRejected("csrrw x0, 0x340, x5", "CSR 0x340 is not implemented in Atlas");
    expectRejected("csrw 0x800, x5", "CSR 0x800 is not implemented in Atlas");
    expectRejected("csrr x5, 0", "CSR 0x000 is not implemented in Atlas");
    expectRejected("csrr x5, 0xC01", "CSR 0xC01 is not implemented in Atlas"); // time
    expectRejected("csrsi 0x004, 1", "CSR 0x004 is not implemented in Atlas");
    expectRejected("csrrci x5, 0xFFF, 0", "CSR 0xFFF is not implemented in Atlas");
}

TEST(CsrCounters, UnknownCsrNameIsStillRejected)
{
    expectRejected("csrr x5, time", "Expected: csrr");
}

// ── Read-only CSRs ─────────────────────────────────────────────────────────

TEST(CsrCounters, WritesToReadOnlyCsrsAreRejected)
{
    expectRejected("csrw cycle, x5", "cycle (0xC00) is read-only");
    expectRejected("csrrw x0, instret, x5", "instret (0xC02) is read-only");
    expectRejected("csrrw x5, cycle, x0", "cycle (0xC00) is read-only"); // csrrw always writes
    expectRejected("csrrwi x0, 0xC00, 0", "cycle (0xC00) is read-only");
    expectRejected("csrrs x5, cycle, x6", "cycle (0xC00) is read-only");
    expectRejected("csrrc x5, instret, x6", "instret (0xC02) is read-only");
    expectRejected("csrrsi x5, cycle, 1", "cycle (0xC00) is read-only");
    expectRejected("csrrci x5, cycle, 31", "cycle (0xC00) is read-only");
    expectRejected("csrs cycle, x5", "cycle (0xC00) is read-only");
    expectRejected("csrci instret, 4", "instret (0xC02) is read-only");
    expectRejected("csrw 0xC00, x5", "cycle (0xC00) is read-only");
    expectRejected("csrrs x0, 0xC02, x5", "instret (0xC02) is read-only");
}

TEST(CsrCounters, ReadsOfReadOnlyCsrsAreLegal)
{
    EXPECT_NO_THROW(onlyWord("csrrs x5, cycle, x0"));
    EXPECT_NO_THROW(onlyWord("csrrc x5, instret, x0"));
    EXPECT_NO_THROW(onlyWord("csrrsi x5, cycle, 0"));
    EXPECT_NO_THROW(onlyWord("csrrci x5, 0xC02, 0"));
    EXPECT_NO_THROW(onlyWord("csrs cycle, x0"));
    EXPECT_NO_THROW(onlyWord("csrsi cycle, 0"));
}

TEST(CsrCounters, ReadWriteCsrsAreNotAffected)
{
    EXPECT_NO_THROW(onlyWord("csrrw x0, 0x001, x5"));
    EXPECT_NO_THROW(onlyWord("csrw 0x003, x5"));
    EXPECT_NO_THROW(onlyWord("csrsi frm, 1"));
}

// ── Labels named like the counters ─────────────────────────────────────────

TEST(CsrCounters, LabelsNamedCycleAndInstretStillWork)
{
    auto vm = runSource<Atlas::RVSSProcessor>("li x5, 3\n"
                                              "cycle:\n"
                                              "addi x5, x5, -1\n"
                                              "bnez x5, cycle\n"
                                              "j instret\n"
                                              "addi x6, x0, 99\n"
                                              "instret:\n"
                                              "csrr x7, instret\n"
                                              "csrr x8, cycle\n");
    EXPECT_EQ(vm->registers_.ReadGpr(5), 0u); // the loop branched to cycle: 3 times
    EXPECT_EQ(vm->registers_.ReadGpr(6), 0u); // j instret skipped the addi
    EXPECT_EQ(vm->registers_.ReadGpr(7), 8u); // li + 3 x (addi, bnez) + j
    EXPECT_EQ(vm->registers_.ReadGpr(8), 9u);
}

TEST(CsrCounters, LabelNamedCycleCanBeLoadedAsAnAddress)
{
    EXPECT_NO_THROW(assembleSource(".data\n"
                                   "cycle: .word 1\n"
                                   "instret: .word 2\n"
                                   ".text\n"
                                   "la x5, cycle\n"
                                   "la x6, instret\n"));
}

// ── Live values, pinned per model ──────────────────────────────────────────
//
// Instruction k (0-based) reads instret = k: the count before it retires.
//
// cycle is read where the model serves a CSR instruction:
//   - rvss, in execute, before the step is counted: cycle = k.
//   - rv5s, in writeback, before that cycle is counted. Instruction k=3
//     reaches WB in cycle 7 (IF in cycle 3, then 4 stages). Each CSR
//     instruction flushes the younger stages and refetches pc + 4, so the
//     next one reaches WB 5 cycles later: 7, 12, 17, 22.

constexpr const char *kCounterProgram = "addi x1, x0, 1\n"
                                        "addi x2, x0, 2\n"
                                        "addi x3, x0, 3\n"
                                        "csrr x5, instret\n"
                                        "csrr x6, cycle\n"
                                        "rdinstret x7\n"
                                        "rdcycle x8\n";

template <typename VmType>
class CsrCounterValues : public ::testing::Test
{
};

using AllModels = ::testing::Types<Atlas::RVSSProcessor, Atlas::RV5StageProcessorHF,
                                   Atlas::RV5StageProcessorHNF, Atlas::RV5StageProcessorNHF,
                                   Atlas::RV5StageProcessorNHNF>;
TYPED_TEST_SUITE(CsrCounterValues, AllModels);

TYPED_TEST(CsrCounterValues, InstretIsTheCountBeforeTheReadingInstruction)
{
    auto vm = runSource<TypeParam>(kCounterProgram);
    EXPECT_EQ(vm->registers_.ReadGpr(5), 3u);
    EXPECT_EQ(vm->registers_.ReadGpr(7), 5u);
    EXPECT_EQ(vm->instructions_retired_, 7u);
}

TYPED_TEST(CsrCounterValues, CycleIsReadWhereTheModelServesTheCsr)
{
    auto vm = runSource<TypeParam>(kCounterProgram);
    if constexpr (std::is_same_v<TypeParam, Atlas::RVSSProcessor>)
    {
        EXPECT_EQ(vm->registers_.ReadGpr(6), 4u);
        EXPECT_EQ(vm->registers_.ReadGpr(8), 6u);
    }
    else
    {
        EXPECT_EQ(vm->registers_.ReadGpr(6), 12u);
        EXPECT_EQ(vm->registers_.ReadGpr(8), 22u);
    }
}

// csrw by number to fflags (0x001) must be undone like csrw fflags, on the
// pipelines (which serve CSRs at writeback) as well as rvss.
TYPED_TEST(CsrCounterValues, UndoRestoresANumericCsrWrite)
{
    Atlas::setupVmStateDirectory();
    auto vm = std::make_unique<TypeParam>();
    vm->LoadProgram(assembleSource("li x5, 21\n"
                                   "csrw 0x001, x5\n"
                                   "csrr x6, 0x001\n"
                                   "nop\n"
                                   "nop\n"
                                   "nop\n"
                                   "nop\n"
                                   "nop\n"));
    Atlas::ProcessorBase *p = vm.get(); // StepAndNotify is public on the base
    int steps = 0;
    while (vm->registers_.ReadGpr(6) != 21u && steps < 100)
    {
        p->StepAndNotify();
        ++steps;
    }
    ASSERT_EQ(vm->registers_.ReadGpr(6), 21u) << "csrr x6, 0x001 never read 21";
    EXPECT_EQ(vm->registers_.ReadCsr(0x001), 21u);
    EXPECT_EQ(vm->registers_.ReadCsr(0x003), 21u); // fflags is fcsr's low 5 bits
    for (int i = 0; i < steps; ++i)
        p->Undo();
    EXPECT_EQ(vm->registers_.ReadCsr(0x001), 0u);
    EXPECT_EQ(vm->registers_.ReadCsr(0x003), 0u);
    EXPECT_EQ(vm->registers_.ReadGpr(6), 0u);
}

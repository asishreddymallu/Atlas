// Loads, stores and jalr print in the form they are written: `lw x3, 0(x1)`,
// `sw x2, 0(x1)`, `jalr x1, 0(x5)`.
//
// The timing grid's row labels, the trace JSON's "disassembly" and the
// editor's Disassembly view all print the assembler's intermediate code
// (ICUnit's operator<<), which wrote its fields in storage order: rd, rs1,
// rs2, imm. A store came out as `sw x1, x2, 0`, base register first, and a
// load as `lw x3, x1, 0`: neither is a form the assembler accepts, and
// neither matches the datapath's stage labels (instruction_set::disassemble).

#include <gtest/gtest.h>

#include <QTemporaryDir>

#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

#include "assembler/assembler.h"
#include "common/instructions.h"
#include "processor/trace_json.h"
#include "utils/utils.h"

using namespace Atlas;

namespace
{

const char *kProgram = ".text\n"
                       "lw x3, 0(x1)\n"       // 0
                       "sw x2, 0(x1)\n"       // 1
                       "lb x4, -8(x1)\n"      // 2
                       "sd x5, 16(x2)\n"      // 3
                       "lbu x6, 3(x7)\n"      // 4
                       "flw f1, 4(x2)\n"      // 5
                       "fsd f2, -16(x3)\n"    // 6
                       "jalr x1, 0(x5)\n"     // 7
                       "addi x1, x0, 5\n"     // 8
                       "add x6, x3, x1\n"     // 9
                       "beq x1, x2, end\n"    // 10
                       "end: sh x9, 2(x8)\n"; // 11

AssembledProgram assembled()
{
    std::istringstream source(kProgram);
    return assemble(source);
}

std::string at(const AssembledProgram &program, int index)
{
    return traceDisassembly(program, static_cast<uint64_t>(index) * 4).toStdString();
}

} // namespace

TEST(LoadStoreDisassembly, LoadsReadDestinationThenOffsetAndBase)
{
    const AssembledProgram program = assembled();
    EXPECT_EQ(at(program, 0), "lw x3, 0(x1)");
    EXPECT_EQ(at(program, 2), "lb x4, -8(x1)");
    EXPECT_EQ(at(program, 4), "lbu x6, 3(x7)");
    EXPECT_EQ(at(program, 5), "flw f1, 4(x2)");
}

TEST(LoadStoreDisassembly, StoresReadValueThenOffsetAndBase)
{
    const AssembledProgram program = assembled();
    EXPECT_EQ(at(program, 1), "sw x2, 0(x1)");
    EXPECT_EQ(at(program, 3), "sd x5, 16(x2)");
    EXPECT_EQ(at(program, 6), "fsd f2, -16(x3)");
    EXPECT_EQ(at(program, 11), "sh x9, 2(x8)");
}

TEST(LoadStoreDisassembly, JalrReadsAsWritten)
{
    EXPECT_EQ(at(assembled(), 7), "jalr x1, 0(x5)");
}

TEST(LoadStoreDisassembly, MatchesTheDatapathLabels)
{
    // The stage labels come from instruction_set::disassemble(word).
    const AssembledProgram program = assembled();
    for (int i : {0, 1, 2, 3, 4, 5, 6, 7, 11})
        EXPECT_EQ(at(program, i), instruction_set::disassemble(program.text_buffer[i]))
            << "instruction " << i;
}

TEST(LoadStoreDisassembly, RegisterFormsAreUnchanged)
{
    const AssembledProgram program = assembled();
    EXPECT_EQ(at(program, 8), "addi x1, x0, 5");
    EXPECT_EQ(at(program, 9), "add x6, x3, x1");
    EXPECT_EQ(at(program, 10), "beq x1, x2, 4 <end>");
}

TEST(LoadStoreDisassembly, TheDisassemblyViewUsesTheSameForm)
{
    AssembledProgram program = assembled();
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const std::filesystem::path file = dir.filePath("disassembly.txt").toStdString();
    DumpDisasssembly(file, program);
    std::ifstream in(file);
    std::stringstream text;
    text << in.rdbuf();
    EXPECT_NE(text.str().find("lw x3, 0(x1)\n"), std::string::npos) << text.str();
    EXPECT_NE(text.str().find("sw x2, 0(x1)\n"), std::string::npos) << text.str();
    EXPECT_NE(text.str().find("jalr x1, 0(x5)\n"), std::string::npos) << text.str();
}

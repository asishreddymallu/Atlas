// fmv.x.s and fmv.s.x, the pre-2.2 names of fmv.x.w and fmv.w.x
// (known_issues 54, 141).
//
// Both were in instruction_string_map but missing from valid_instructions and
// instruction_syntax_map, so the lexer rejected them ("Unexpected token").
// They are accepted now and become the canonical instruction at parse time,
// so everything downstream (encoding, profiler, disassembly) sees fmv.x.w /
// fmv.w.x.

#include <gtest/gtest.h>

#include <memory>
#include <sstream>
#include <string>

#include "assembler/assembler.h"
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

std::unique_ptr<Atlas::RVSSProcessor> run(const std::string &source)
{
    Atlas::setupVmStateDirectory();
    auto vm = std::make_unique<Atlas::RVSSProcessor>();
    vm->LoadProgram(assembleSource(source));
    vm->DebugRun();
    return vm;
}

} // namespace

TEST(FmvAlias, FmvXSEncodesLikeFmvXW)
{
    EXPECT_EQ(onlyWord("fmv.x.s x5, f1"), onlyWord("fmv.x.w x5, f1"));
}

TEST(FmvAlias, FmvSXEncodesLikeFmvWX)
{
    EXPECT_EQ(onlyWord("fmv.s.x f1, x5"), onlyWord("fmv.w.x f1, x5"));
}

TEST(FmvAlias, AliasesAcceptAbiRegisterNames)
{
    EXPECT_EQ(onlyWord("fmv.x.s t0, ft1"), onlyWord("fmv.x.w x5, f1"));
    EXPECT_EQ(onlyWord("fmv.s.x ft1, t0"), onlyWord("fmv.w.x f1, x5"));
}

// The parser records the canonical name, so the profiler and the code
// generator never see the alias.
TEST(FmvAlias, IntermediateCodeCarriesTheCanonicalName)
{
    const Atlas::AssembledProgram program = assembleSource("fmv.x.s x5, f1\n"
                                                           "fmv.s.x f1, x5\n");
    ASSERT_EQ(program.intermediate_code.size(), 2u);
    EXPECT_EQ(program.intermediate_code[0].first.getOpcode(), "fmv.x.w");
    EXPECT_EQ(program.intermediate_code[1].first.getOpcode(), "fmv.w.x");
}

// A round trip through the float register, with a negative value so the
// sign extension of fmv.x.w's 32-bit result is exercised too.
TEST(FmvAlias, RoundTripMatchesTheCanonicalNames)
{
    const std::string body = "li x5, -1082130432\n"; // 0xBF800000, -1.0f
    auto alias = run(body + "fmv.s.x f1, x5\n"
                            "fmv.x.s x6, f1\n");
    auto canonical = run(body + "fmv.w.x f1, x5\n"
                                "fmv.x.w x6, f1\n");
    EXPECT_EQ(alias->registers_.ReadGpr(6), canonical->registers_.ReadGpr(6));
    EXPECT_EQ(alias->registers_.ReadFpr(1), canonical->registers_.ReadFpr(1));
    EXPECT_EQ(alias->registers_.ReadGpr(6), 0xFFFFFFFFBF800000ULL);
}

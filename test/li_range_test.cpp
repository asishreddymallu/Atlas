// `li rd, imm`: the range it accepts, and the diagnostic past it
// (known_issues 2).
//
// li parsed its immediate with std::stoull, so a value past 2^64 - 1 escaped
// as a bare std::out_of_range ("stoull") instead of the assembler's
// ImmediateOutOfRangeError, and a negative value below -2^63 wrapped around
// silently. The range check meant to catch both was `imm <= UINT64_MAX`,
// always true. li now accepts -2^63 to 2^64 - 1, the values a 64-bit register
// can hold read as signed or unsigned, and reports anything else.

#include <gtest/gtest.h>

#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

#include "assembler/assembler.h"
#include "assembler/lexer.h"
#include "assembler/parser.h"

namespace
{

/// What assemble(std::istream &) throws for `source`, or "" if it does not throw.
std::string assembleError(const std::string &source)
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

/// The verbose error print (atlas-cli's), which carries the expected range.
std::string printedErrors(const std::string &source)
{
    std::istringstream stream(source);
    Atlas::Lexer lexer(stream);
    Atlas::Parser parser(lexer.getFilename(), lexer.getTokenList(), lexer.getSourceLines());
    parser.parse();
    testing::internal::CaptureStdout();
    parser.printErrors();
    return testing::internal::GetCapturedStdout();
}

void expectOutOfRange(const std::string &source)
{
    const std::string message = assembleError(source);
    ASSERT_FALSE(message.empty()) << "did not throw:\n" << source;
    EXPECT_NE(message.find("line 1: Immediate value out of range"), std::string::npos) << message;
    const std::string printed = printedErrors(source);
    EXPECT_NE(printed.find("Expected: -2^63 <= imm <= 2^64 - 1"), std::string::npos) << printed;
}

} // namespace

TEST(LiRange, TwoToTheSixtyFourIsOutOfRange)
{
    expectOutOfRange("li x5, 18446744073709551616\n");
}

TEST(LiRange, AHexValuePastSixtyFourBitsIsOutOfRange)
{
    expectOutOfRange("li x5, 0x10000000000000000\n");
}

TEST(LiRange, BelowMinusTwoToTheSixtyThreeIsOutOfRange)
{
    expectOutOfRange("li x5, -9223372036854775809\n");
}

TEST(LiRange, TheLargestUnsignedValueAssembles)
{
    EXPECT_EQ(assembleError("li x5, 18446744073709551615\n"), "");
}

TEST(LiRange, TheSmallestSignedValueAssembles)
{
    EXPECT_EQ(assembleError("li x5, -9223372036854775808\n"), "");
}

// The lexer writes every integer literal in decimal. Past 64 bits it threw
// std::out_of_range ("stoull") itself, before any instruction could report the
// literal; it now keeps the exact value, and the user of the literal decides.
TEST(LexerWideLiteral, HexPastSixtyFourBitsKeepsItsDecimalValue)
{
    std::istringstream stream("li x5, 0x10000000000000000\n");
    Atlas::Lexer lexer(stream);
    const std::vector<Atlas::Token> tokens = lexer.getTokenList();
    ASSERT_GE(tokens.size(), 4u);
    EXPECT_EQ(tokens[3].type, Atlas::TokenType::NUM);
    EXPECT_EQ(tokens[3].value, "18446744073709551616");
}

TEST(LexerWideLiteral, NegativeBinaryPastSixtyFourBitsKeepsItsDecimalValue)
{
    std::istringstream stream("li x5, -0b1" + std::string(64, '0') + "1\n");
    Atlas::Lexer lexer(stream);
    const std::vector<Atlas::Token> tokens = lexer.getTokenList();
    ASSERT_GE(tokens.size(), 4u);
    EXPECT_EQ(tokens[3].value, "-36893488147419103233"); // -(2^65 + 1)
}

TEST(LiRange, MinusOneStillAssembles)
{
    EXPECT_EQ(assembleError("li x5, -1\n"), "");
}

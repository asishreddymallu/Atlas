// Parse errors through the in-memory overload, assemble(std::istream &)
// (known_issues 69, and the message half of 59).
//
// Every parser error site quoted the offending line by re-reading it from
// disk. A stream has no file, so building the diagnostic threw
// "Could not open the file." and that replaced the parser's own message.

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <string>

#include "assembler/assembler.h"
#include "utils/utils.h"

namespace
{

/// What assemble(std::istream &) throws for `source`, or "" if it does not throw.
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

void expectRealDiagnostic(const std::string &source, const std::string &expected_fragment)
{
    const std::string message = streamError(source);
    ASSERT_FALSE(message.empty()) << "did not throw:\n" << source;
    EXPECT_EQ(message.find("Could not open the file"), std::string::npos) << message;
    EXPECT_NE(message.find("Failed to parse stream"), std::string::npos) << message;
    EXPECT_NE(message.find(expected_fragment), std::string::npos)
        << "expected \"" << expected_fragment << "\" in: " << message;
}

} // namespace

TEST(StreamParseError, IntegerDirectiveGivenAFloatKeepsTheParserMessage)
{
    expectRealDiagnostic(".data\n.word 1.5\n", "line 2");
}

TEST(StreamParseError, OutOfRangeFloatKeepsTheParserMessage)
{
    expectRealDiagnostic(".data\n.float 1e400\n", "out of range");
}

// known_issues 59: a register-named label is still rejected (the collision is
// open), but the message must be the parser's, not an I/O failure.
TEST(StreamParseError, RegisterNamedLabelReportsTheExpectedSyntax)
{
    expectRealDiagnostic(".data\n  s9: .float 9.0\n.text\nmain:\n  la x5, s9\n", "Expected: la");
}

TEST(StreamParseError, BranchToRegisterNamedLabelReportsTheLine)
{
    expectRealDiagnostic(".text\nmain:\n  beq x5, x5, s9\n", "line 3");
}

TEST(StreamParseError, ImmediateOutOfRangeInACsrInstruction)
{
    expectRealDiagnostic("csrrwi x5, fflags, 99\n", "Immediate value out of range");
}

// The file overload already reported correctly; it must keep doing so.
TEST(StreamParseError, FileOverloadIsUnchanged)
{
    Atlas::setupVmStateDirectory();
    const auto path =
        std::filesystem::temp_directory_path() / "atlas_stream_parse_error_test.s";
    {
        std::ofstream file(path);
        file << ".text\nmain:\n  la x5, s9\n";
    }
    try
    {
        Atlas::assemble(path.string());
        FAIL() << "did not throw";
    }
    catch (const std::exception &e)
    {
        EXPECT_NE(std::string(e.what()).find("Failed to parse file"), std::string::npos)
            << e.what();
    }
    std::filesystem::remove(path);
}

/**
 * @file test_isolation_test.cpp
 * @brief Every test process keeps its scratch files to itself, so the suite
 *        can run under `ctest -j` (known_issues 150).
 *
 * ctest starts each test as its own process, in test/. The state files (the
 * editor's program in temp.asm, the dumps, config.ini) followed the working
 * directory, so every process shared test/vm_state/: one could overwrite
 * another's program between its write and its read. Some tests also write
 * fixed names under the temporary directory. test_main.cpp now gives each
 * process its own directory for both, inside its settings sandbox.
 */
#include "common/globals.h"

#include <QByteArray>
#include <QDir>
#include <QtGlobal>

#include <gtest/gtest.h>

#include <filesystem>
#include <vector>

using namespace Atlas;

namespace
{
/// The process's sandbox: the parent of the XDG_CONFIG_HOME test_main.cpp
/// made for this process alone.
std::filesystem::path processSandbox()
{
    const QByteArray configHome = qgetenv("XDG_CONFIG_HOME");
    return std::filesystem::path(configHome.toStdString()).parent_path();
}

bool isInside(const std::filesystem::path &path, const std::filesystem::path &dir)
{
    const std::filesystem::path relative =
        std::filesystem::weakly_canonical(path).lexically_relative(std::filesystem::weakly_canonical(dir));
    return !relative.empty() && *relative.begin() != "..";
}
} // namespace

TEST(TestIsolation, TheVmStateDirectoryIsThisProcesssOwn)
{
    const std::filesystem::path sandbox = processSandbox();
    ASSERT_FALSE(sandbox.empty());
    EXPECT_TRUE(isInside(globals::vm_state_directory, sandbox))
        << globals::vm_state_directory << " is not inside " << sandbox;
    // The directory every process shared before.
    EXPECT_NE(std::filesystem::weakly_canonical(globals::vm_state_directory),
              std::filesystem::weakly_canonical(std::filesystem::current_path() / "vm_state"));
}

// Many tests assemble without calling setupVmStateDirectory() first, and the
// assembler writes its error dump there. They relied on test/vm_state/
// existing; each process's own directory must exist from the start too.
// ctest runs this test in a process of its own, so nothing ran before it.
TEST(TestIsolation, TheVmStateDirectoryExistsBeforeAnyTestRuns)
{
    EXPECT_TRUE(std::filesystem::is_directory(globals::vm_state_directory)) << globals::vm_state_directory;
    EXPECT_TRUE(std::filesystem::exists(globals::errors_dump_file_path));
    EXPECT_TRUE(std::filesystem::exists(globals::config_file_path));
}

TEST(TestIsolation, EveryStateFileIsInTheVmStateDirectory)
{
    const std::vector<std::filesystem::path> files = {
        globals::config_file_path,         globals::disassembly_file_path,
        globals::temporary_assembly_file_path, globals::errors_dump_file_path,
        globals::registers_dump_file_path, globals::memory_dump_file_path,
        globals::cache_dump_file_path,     globals::vm_state_dump_file_path,
        globals::custom_pseudo_instructions_file_path};
    for (const std::filesystem::path &file : files)
        EXPECT_EQ(file.parent_path(), globals::vm_state_directory) << file;
    EXPECT_EQ(globals::vm_state_directory, globals::invokation_path / "vm_state");
}

TEST(TestIsolation, TheTemporaryDirectoryIsThisProcesssOwn)
{
    // Tests that write a fixed name there (atlas_map_errors.json and
    // others) would otherwise share it with every other process.
    const std::filesystem::path sandbox = processSandbox();
    ASSERT_FALSE(sandbox.empty());
    EXPECT_TRUE(isInside(std::filesystem::temp_directory_path(), sandbox))
        << std::filesystem::temp_directory_path() << " is not inside " << sandbox;
    EXPECT_TRUE(isInside(QDir::tempPath().toStdString(), sandbox))
        << QDir::tempPath().toStdString() << " is not inside " << sandbox;
}

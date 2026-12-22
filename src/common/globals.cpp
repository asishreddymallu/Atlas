#include "globals.h"
#include <cstdlib>
#include <filesystem>

namespace Atlas
{
namespace globals
{
namespace
{
std::filesystem::path getWritableDataDirectory()
{
#ifdef __APPLE__
    if (const char *home = std::getenv("HOME"); home != nullptr && *home != '\0')
    {
        return std::filesystem::path(home) /
               "Library" /
               "Application Support" /
               "Atlas";
    }
#endif

    return std::filesystem::current_path();
}
} // namespace

std::filesystem::path invokation_path;
std::filesystem::path vm_state_directory;
std::filesystem::path config_file_path;
std::filesystem::path disassembly_file_path;
std::filesystem::path temporary_assembly_file_path;
std::filesystem::path errors_dump_file_path;
std::filesystem::path registers_dump_file_path;
std::filesystem::path memory_dump_file_path;
std::filesystem::path cache_dump_file_path;
std::filesystem::path vm_state_dump_file_path;
std::filesystem::path custom_pseudo_instructions_file_path;

void setStateRoot(const std::filesystem::path &root)
{
    invokation_path    = root;
    vm_state_directory = root / "vm_state";
    config_file_path                     = vm_state_directory / "config.ini";
    disassembly_file_path                = vm_state_directory / "disassembly.txt";
    temporary_assembly_file_path         = vm_state_directory / "temp.asm";
    errors_dump_file_path                = vm_state_directory / "errors_dump.json";
    registers_dump_file_path             = vm_state_directory / "registers_dump.json";
    memory_dump_file_path                = vm_state_directory / "memory_dump.json";
    cache_dump_file_path                 = vm_state_directory / "cache_dump.json";
    vm_state_dump_file_path              = vm_state_directory / "vm_state_dump.json";
    custom_pseudo_instructions_file_path = vm_state_directory / "custom_pseudo_instructions.json";
}

namespace
{
// After the paths above in this file, so they are constructed first.
[[maybe_unused]] const bool kStateRootSet = (setStateRoot(getWritableDataDirectory()), true);
} // namespace

bool verbose_errors_print = false;
bool verbose_warnings = false;
bool vm_as_backend = false;

unsigned int text_section_start = 0x00000000;
unsigned int data_section_start = 0x10000000;
}//namespace globals
}//namespace Atlas
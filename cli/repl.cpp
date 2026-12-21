/**
 * @file repl.cpp
 * @brief Interactive REPL loop for atlas-cli.
 */
#include "repl.h"

#include "common/globals.h"
#include "processor/registers.h"
#include "utils/utils.h"

#include <QObject>
#include <QString>

#include <fstream>
#include <iomanip>
#include <iostream>
#include <optional>
#include <sstream>

namespace Atlas
{
namespace
{
void PrintRegisters(std::ostream &os, RegisterFile &registers)
{
    std::vector<uint64_t> gpr = registers.GetGprValues();
    os << "General-purpose registers:\n";
    for (size_t i = 0; i < gpr.size(); ++i)
    {
        os << "  x" << std::left << std::setw(3) << i << " = 0x" << std::hex << std::setw(16)
           << std::setfill('0') << gpr[i] << std::dec << std::setfill(' ') << "\n";
    }

    std::vector<uint64_t> fpr = registers.GetFprValues();
    os << "Floating-point registers:\n";
    for (size_t i = 0; i < fpr.size(); ++i)
    {
        os << "  f" << std::left << std::setw(3) << i << " = 0x" << std::hex << std::setw(16)
           << std::setfill('0') << fpr[i] << std::dec << std::setfill(' ') << "\n";
    }

    os << "Control and status registers:\n";
    for (const auto &[name, address] : csr_to_address)
    {
        os << "  " << std::left << std::setw(7) << name << " = 0x" << std::hex << std::setw(16)
           << std::setfill('0') << registers.ReadCsr(address) << std::dec << std::setfill(' ')
           << "\n";
    }
}

void PrintInfo(std::ostream &os, ProcessorManager &manager)
{
    os << "PC:                    0x" << std::hex << manager.getProgramCounter() << std::dec
       << "\n"
       << "Cycles:                " << manager.getCycles() << "\n"
       << "Instructions retired:  " << manager.getInstructionsRetired() << "\n"
       << "CPI:                   " << manager.getCPI() << "\n"
       << "IPC:                   " << manager.getIPC() << "\n"
       << "Stall cycles:          " << manager.getStallCycles() << "\n"
       << "Branch mispredictions: " << manager.getBranchMispredictions() << "\n";
}

void PrintBreakpoints(std::ostream &os, const command_handler::ReplState &state)
{
    if (state.breakpoints.empty())
    {
        os << "(no breakpoints set)\n";
        return;
    }
    os << "Breakpoints (source line numbers):\n";
    for (uint64_t line : state.breakpoints)
    {
        os << "  " << line << "\n";
    }
}

void PrintDisassembly(std::ostream &os, AssembledProgram &program)
{
    DumpDisasssembly(globals::disassembly_file_path, program);
    std::ifstream in(globals::disassembly_file_path);
    os << in.rdbuf();
}

void PrintHelp(std::ostream &os)
{
    os << "Commands:\n"
       << "  load <file> [--vm <name>]     assemble and load a program\n"
       << "                                 vm: rvss (default) | rv5-nh-nf | rv5-h-nf | "
          "rv5-nh-f | rv5-h-f\n"
       << "  run                           run to the end, a breakpoint or an ebreak\n"
       << "  run_debug | rd                run until the next breakpoint\n"
       << "  step [n] | s [n]              execute n instructions (default 1)\n"
       << "  stop                          request the running program to stop\n"
       << "  undo | u                      step backward through executed instructions\n"
       << "  redo | r                      step forward through undone instructions\n"
       << "  reset                         reset the VM to its initial state\n"
       << "  add_breakpoint <line>         break at a source line number\n"
       << "  remove_breakpoint <line>      remove a breakpoint\n"
       << "  breakpoints                   list current breakpoints\n"
       << "  modify_register <reg> <val> | mreg\n"
       << "  print_mem <hex_addr> <rows> | pmem\n"
       << "  dump_mem <hex_addr> <rows> [<hex_addr> <rows>]... | dmem\n"
       << "  vm_stdin <text> | vmsin       feed input to a program blocked on a read syscall\n"
       << "  regs                          print all registers\n"
       << "  disas                         print disassembly of the loaded program\n"
       << "  info                          print PC/cycles/CPI/IPC/stats\n"
       << "  help                          show this message\n"
       << "  exit | quit | q               leave the REPL\n";
}

std::string FirstToken(const std::string &line)
{
    std::istringstream iss(line);
    std::string token;
    iss >> token;
    return token;
}
} // namespace

void ContinuePastEbreaks(ProcessorManager &manager)
{
    QObject::connect(&manager, &ProcessorManager::processorPausedAtBreakpointSignal, &manager,
                     [&manager]()
                     {
                         const std::optional<uint64_t> pc = manager.ebreakPc();
                         if (!pc)
                             return; // a breakpoint, not an ebreak
                         std::cout << "ebreak";
                         if (const std::optional<int> line = manager.ebreakLine())
                             std::cout << " at line " << *line;
                         std::cout << " (PC=0x" << std::hex << *pc << std::dec
                                   << "), continuing" << std::endl;
                         manager.resume();
                     });
}

int RunRepl(ProcessorManager &manager, command_handler::ReplState &state)
{
    // `run` runs on this thread, so nothing could resume a paused run: a
    // breakpoint or an ebreak ends it, and the next `run` goes on (167).
    manager.setRunReturnsOnPause(true);
    QObject::connect(&manager, &ProcessorManager::runErrorSignal, &manager,
                      [](const QString &message, int sourceLine)
                      {
                          std::cerr << "run error: " << message.toStdString();
                          if (sourceLine > 0)
                          {
                              std::cerr << " (line " << sourceLine << ")";
                          }
                          std::cerr << std::endl;
                      });
    QObject::connect(&manager, &ProcessorManager::processorPausedAtBreakpointSignal, &manager,
                      [&manager]()
                      {
                          const std::optional<uint64_t> ebreak = manager.ebreakPc();
                          // A breakpoint whose instruction an older branch or
                          // jump may flush says so (known_issues 168).
                          if (const QString risky = ebreak ? QString() : manager.breakpointPauseStatus();
                              !risky.isEmpty())
                          {
                              std::cout << risky.toStdString() << "; 'run' goes on" << std::endl;
                              return;
                          }
                          const uint64_t pc = ebreak ? *ebreak : manager.getProgramCounter();
                          std::cout << "Paused at " << (ebreak ? "ebreak" : "breakpoint");
                          if (const std::optional<int> line = manager.lineOfPc(pc))
                              std::cout << " (line " << *line << ")";
                          else
                              std::cout << " (PC=0x" << std::hex << pc << std::dec << ")";
                          std::cout << "; 'run' goes on" << std::endl;
                      });

    std::cout << "Atlas CLI REPL. Type 'help' for commands, 'exit' to quit.\n";

    std::string line;
    while (true)
    {
        std::cout << "atlas> " << std::flush;
        if (!std::getline(std::cin, line))
        {
            std::cout << std::endl;
            break;
        }

        std::string first = FirstToken(line);
        if (first.empty())
        {
            continue;
        }

        if (first == "help")
        {
            PrintHelp(std::cout);
            continue;
        }
        if (first == "regs")
        {
            PrintRegisters(std::cout, *manager.getRegisterFile());
            continue;
        }
        if (first == "info")
        {
            PrintInfo(std::cout, manager);
            continue;
        }
        if (first == "breakpoints")
        {
            PrintBreakpoints(std::cout, state);
            continue;
        }
        if (first == "disas")
        {
            if (!state.programLoaded)
            {
                std::cerr << "error: no program loaded\n";
                continue;
            }
            PrintDisassembly(std::cout, state.currentProgram);
            continue;
        }

        command_handler::Command command = command_handler::ParseCommand(line);
        if (command.type == command_handler::CommandType::INVALID)
        {
            std::cerr << "error: unknown command '" << first << "' (try 'help')\n";
            continue;
        }
        if (command.type == command_handler::CommandType::EXIT)
        {
            break;
        }

        try
        {
            command_handler::ExecuteCommand(command, manager, state);
            // As the window does after every load: push the (now empty)
            // breakpoint list, which also clears the one LoadProgram plants
            // past the last instruction. A pipelined run stops on that one
            // while draining and never finishes (known issue 86).
            if (command.type == command_handler::CommandType::LOAD)
                manager.setBreakpoints(state.breakpoints);
        }
        catch (const std::exception &e)
        {
            std::cerr << "error: " << e.what() << std::endl;
        }
    }

    return 0;
}
} // namespace Atlas

/**
 * @file repl.h
 * @brief Interactive REPL loop for atlas-cli.
 */
#pragma once

#include "command_handler/command_handler.h"
#include "processor/processor_manager.h"

namespace Atlas
{
/**
 * @brief Runs the interactive command loop against an already-constructed VM manager until the
 * user exits (via 'exit'/'quit'/'q' or EOF on stdin).
 * @return process exit code (0 on a clean exit).
 */
int RunRepl(ProcessorManager &manager, command_handler::ReplState &state);

/**
 * @brief Makes a run go on past every ebreak, printing a line for each.
 *
 * For batch mode, which runs on its own thread and has no prompt to come
 * back to: it prints "ebreak at line N (PC=0x...), continuing" and resumes
 * from inside the pause signal. Breakpoints are untouched. The REPL instead
 * returns to its prompt on a pause (ProcessorManager::setRunReturnsOnPause).
 */
void ContinuePastEbreaks(ProcessorManager &manager);
} // namespace Atlas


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
 * The CLI runs on its own thread, so a run paused on an ebreak could never
 * be resumed: it prints "ebreak at line N (PC=0x...), continuing" and
 * resumes from inside the pause signal instead. Breakpoints are untouched.
 */
void ContinuePastEbreaks(ProcessorManager &manager);
} // namespace Atlas


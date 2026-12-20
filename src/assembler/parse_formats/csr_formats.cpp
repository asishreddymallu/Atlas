/**
 * File Name: csr_formats.cpp
 * Author: Vishank Singh
 * Github: https://github.com/VishankSingh
 */

#include "assembler/parser.h"
#include "common/instructions.h"
#include "utils/utils.h"
#include "processor/registers.h"

#include <optional>
#include <string>
namespace Atlas
{
bool Parser::parse_O_GPR_C_CSR_C_GPR()
{
    if (peekToken(1).line_number == currentToken().line_number &&
        peekToken(1).type == TokenType::GP_REGISTER &&
        peekToken(2).line_number == currentToken().line_number &&
        peekToken(2).type == TokenType::COMMA &&
        peekToken(3).line_number == currentToken().line_number &&
        isCsrOperand(peekToken(3)) &&
        peekToken(4).line_number == currentToken().line_number &&
        peekToken(4).type == TokenType::COMMA &&
        peekToken(5).line_number == currentToken().line_number &&
        peekToken(5).type == TokenType::GP_REGISTER &&
        (peekToken(6).type == TokenType::EOF_ ||
         peekToken(6).line_number != currentToken().line_number))
    {
        ICUnit block;
        block.setOpcode(currentToken().value);
        block.setLineNumber(currentToken().line_number);
        block.setInstructionIndex(instruction_index_);
        std::string reg;

        reg = reg_alias_to_name.at(peekToken(1).value);
        block.setRd(reg);
        const std::optional<uint32_t> csr_value = resolveCsrAddress(peekToken(3));
        reg = reg_alias_to_name.at(peekToken(5).value);
        // csrrs / csrrc with rs1 = x0 only read (Zicsr); csrrw always writes.
        const bool writes = block.getOpcode() == "csrrw" || reg != "x0";
        if (!csr_value || rejectReadOnlyCsrWrite(*csr_value, peekToken(3), writes))
        {
            skipCurrentLine();
            return true;
        }
        block.setCsr(*csr_value);
        block.setRs1(reg);

        skipCurrentLine();
        intermediate_code_.emplace_back(block, true);
        instruction_number_line_number_mapping_[instruction_index_] = block.getLineNumber();
        instruction_index_++;
        return true;
    }
    return false;
}

bool Parser::parse_O_GPR_C_CSR_C_I()
{
    if (peekToken(1).line_number == currentToken().line_number &&
        peekToken(1).type == TokenType::GP_REGISTER &&
        peekToken(2).line_number == currentToken().line_number &&
        peekToken(2).type == TokenType::COMMA &&
        peekToken(3).line_number == currentToken().line_number &&
        isCsrOperand(peekToken(3)) &&
        peekToken(4).line_number == currentToken().line_number &&
        peekToken(4).type == TokenType::COMMA &&
        peekToken(5).line_number == currentToken().line_number &&
        peekToken(5).type == TokenType::NUM &&
        (peekToken(6).type == TokenType::EOF_ ||
         peekToken(6).line_number != currentToken().line_number))
    {
        ICUnit block;
        block.setOpcode(currentToken().value);
        block.setLineNumber(currentToken().line_number);
        block.setInstructionIndex(instruction_index_);
        std::string reg;

        reg = reg_alias_to_name.at(peekToken(1).value);
        block.setRd(reg);
        const std::optional<uint32_t> csr_value = resolveCsrAddress(peekToken(3));
        if (!csr_value)
        {
            skipCurrentLine();
            return true;
        }
        block.setCsr(*csr_value);
        int64_t imm = std::stoll(peekToken(5).value);
        if (0 <= imm && imm <= 31)
        {
            block.setImm(std::to_string(imm));
        }
        else
        {
            recordError(ParseError(peekToken(5).line_number, peekToken(5).column_number, peekToken(5).end_column, "Immediate value out of range", DiagnosticSeverity::Error, DiagnosticCategory::Assembler));
            errors_.all_errors.emplace_back(errors::ImmediateOutOfRangeError(
                "Immediate value out of range", "Expected:0 <= imm <= 31", filename_,
                peekToken(5).line_number, peekToken(5).column_number,
                sourceLine(peekToken(5).line_number)));
            skipCurrentLine();
            return true;
        }
        // csrrsi / csrrci with uimm = 0 only read (Zicsr); csrrwi always writes.
        if (rejectReadOnlyCsrWrite(*csr_value, peekToken(3),
                                   block.getOpcode() == "csrrwi" || imm != 0))
        {
            skipCurrentLine();
            return true;
        }

        skipCurrentLine();
        intermediate_code_.emplace_back(block, true);
        instruction_number_line_number_mapping_[instruction_index_] = block.getLineNumber();
        instruction_index_++;
        return true;
    }
    return false;
}
}// namespace Atlas

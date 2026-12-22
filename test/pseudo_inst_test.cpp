#include <gtest/gtest.h>

#include <QFile>
#include <QTemporaryDir>

#include "common/globals.h"

#define private public
#include "custom_pseudo_manager/custom_pseudo_manager.h"
#undef private

using namespace Atlas;

class CustomPseudoManagerTest : public ::testing::Test {
protected:
	void SetUp() override
	{
		original_custom_pseudo_path_ = globals::custom_pseudo_instructions_file_path;

		ASSERT_TRUE(temp_dir_.isValid());
		globals::custom_pseudo_instructions_file_path =
			std::filesystem::path(temp_dir_.path().toStdString()) / "custom_pseudo_instructions.json";

		QFile seedFile(QString::fromStdString(globals::custom_pseudo_instructions_file_path.string()));
		ASSERT_TRUE(seedFile.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text));
		ASSERT_EQ(seedFile.write("{}"), 2);
		seedFile.close();
	}

	void TearDown() override
	{
		globals::custom_pseudo_instructions_file_path = original_custom_pseudo_path_;
	}

	// Replaces the saved instructions, as a hand-edited file would.
	void saveInstructions(const QByteArray &json)
	{
		QFile file(QString::fromStdString(globals::custom_pseudo_instructions_file_path.string()));
		ASSERT_TRUE(file.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text));
		ASSERT_EQ(file.write(json), json.size());
	}

	QTemporaryDir temp_dir_;
	std::filesystem::path original_custom_pseudo_path_;
};

// A use written "myadd x3, x4" expands: the comma ending "x3," is not an
// empty argument (known_issues 8). The expander joins the operands it
// writes with ", ".
TEST_F(CustomPseudoManagerTest, AddPseudoInstructionAndExpandSingleLine)
{
	QString error;
	const bool added = customPseudoManager::addCustomPseudoInstruction(
		"myadd r1, r2",
		"add x10 r1 r2",
		error);

	ASSERT_TRUE(added) << error.toStdString();

	const std::string source = "myadd x3, x4";
	const std::string expanded = customPseudoManager::expandPseudoInstruction(source);

	EXPECT_EQ(expanded, "add x10, x3, x4");
}

TEST_F(CustomPseudoManagerTest, ExpandPseudoInstructionWithMultipleExpansionLines)
{
	QString error;
	const bool added = customPseudoManager::addCustomPseudoInstruction(
		"save2 r1, r2",
		"addi x2 x2 -8\n"
		"sw r1 x2 0\n"
		"sw r2 x2 4",
		error);

	ASSERT_TRUE(added) << error.toStdString();

	const std::string source = "save2 x8, x9";
	const std::string expanded = customPseudoManager::expandPseudoInstruction(source);

	EXPECT_EQ(expanded,
			  "addi x2, x2, -8\n"
			  "sw x8, x2, 0\n"
			  "sw x9, x2, 4");
}

TEST_F(CustomPseudoManagerTest, KeepsSourceLineWhenArgumentCountDoesNotMatch)
{
	QString error;
	const bool added = customPseudoManager::addCustomPseudoInstruction(
		"mov2 r1, r2",
		"add r1 r2 x0",
		error);

	ASSERT_TRUE(added) << error.toStdString();

	const std::string source = "mov2 x1";
	const std::string expanded = customPseudoManager::expandPseudoInstruction(source);

	EXPECT_EQ(expanded, "mov2 x1");
}

// A double comma leaves an argument out, so the use is left as written for
// the assembler to report, even when the arguments either side of it are
// the right number.
TEST_F(CustomPseudoManagerTest, RejectsADoubleCommaBetweenArguments)
{
	QString error;
	ASSERT_TRUE(customPseudoManager::addCustomPseudoInstruction("myadd r1, r2", "add x10 r1 r2", error))
		<< error.toStdString();

	EXPECT_EQ(customPseudoManager::expandPseudoInstruction("myadd x3,,x4"), "myadd x3,,x4");
	EXPECT_EQ(customPseudoManager::expandPseudoInstruction("myadd x3,x4,,"), "myadd x3,x4,,");
	EXPECT_EQ(customPseudoManager::expandPseudoInstruction("myadd x3, x4,,"), "myadd x3, x4,,");
}

// The Add dialog's template, typed as instructions are: the commas ending
// "x10," and "r1," are not empty operands (known_issues 8).
TEST_F(CustomPseudoManagerTest, AcceptsATemplateWrittenWithCommaSpace)
{
	QString error;
	ASSERT_TRUE(customPseudoManager::addCustomPseudoInstruction("myadd r1, r2", "add x10, r1, r2", error))
		<< error.toStdString();

	EXPECT_EQ(customPseudoManager::expandPseudoInstruction("myadd x3, x4"), "add x10, x3, x4");
}

// known_issues 8 as reported: a saved template written with ", " was
// abandoned, and "push t0" was left in the text.
TEST_F(CustomPseudoManagerTest, ExpandsASavedTemplateWrittenWithCommaSpace)
{
	ASSERT_NO_FATAL_FAILURE(saveInstructions(
		R"json({ "push": { "args": ["rs"], "expansion": ["addi sp, sp, -8", "sd rs, 0(sp)"] } })json"));

	EXPECT_EQ(customPseudoManager::expandPseudoInstruction("push t0"),
			  "addi sp, sp, -8\n"
			  "sd t0, 0(sp)");
}

// A template line with a double comma is refused when it is added. A saved
// one leaves the use as written: no line of the template is expanded, and
// the use is still one line.
TEST_F(CustomPseudoManagerTest, RejectsADoubleCommaInATemplate)
{
	QString error;
	EXPECT_FALSE(customPseudoManager::addCustomPseudoInstruction("myadd r1, r2", "add x10,, r1, r2", error));
	EXPECT_FALSE(error.isEmpty());

	ASSERT_NO_FATAL_FAILURE(saveInstructions(
		R"json({ "myadd": { "args": ["r1", "r2"], "expansion": ["add x10 r1 r2", "add x11,,r1 r2"] } })json"));
	std::vector<int> expandedToOriginal;
	EXPECT_EQ(customPseudoManager::expandPseudoInstruction("myadd x3 x4", expandedToOriginal), "myadd x3 x4");
	EXPECT_EQ(expandedToOriginal, (std::vector<int>{1}));
}

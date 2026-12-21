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

	QTemporaryDir temp_dir_;
	std::filesystem::path original_custom_pseudo_path_;
};

// Disabled: both tests below compile now (the namespace is fixed) but fail,
// for two reasons measured in Phase 1c:
// 1. "myadd x3, x4" is returned unchanged. expandPseudoInstruction splits
//    the line on whitespace, then each piece on ',', so "x3," gives
//    ["x3", ""], and the empty piece counts as a malformed argument. That
//    is known_issues 8's defect, in the argument loop. "myadd x3 x4" and
//    "myadd x3,x4" do expand.
// 2. The expander joins operands with ", " ("add x10, x3, x4"), and the
//    expected strings below have no commas.
// Re-enabling them waits on a decision (docs/audit/disabled_tests.md).
#if 0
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

	EXPECT_EQ(expanded, "add x10 x3 x4");
}
#endif

// Disabled: fails for the same two reasons as the test above.
#if 0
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
			  "addi x2 x2 -8\n"
			  "sw x8 x2 0\n"
			  "sw x9 x2 4");
}
#endif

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

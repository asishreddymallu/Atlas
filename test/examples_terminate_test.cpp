/**
 * @file examples_terminate_test.cpp
 * @brief Every shipped example ends, on every model, within a cycle cap
 *        (known_issues 134, 166).
 *
 * An example that never ends keeps a Run in the window going until Stop,
 * and a batch atlas-cli run going until it is killed. cache_test_simple.asm,
 * cache_test_2.s and custom_policy_lfu_read_1000.s closed on a self-loop
 * (`end: beq x0, x0, end`); they now end with the exit ecall. This walks
 * every .s and .asm under examples/, so a new example that loops fails here.
 */
#include "profiler_metrics_test_support.h"

#include <QDirIterator>

#include <gtest/gtest.h>

#include <algorithm>
#include <ostream>
#include <string>
#include <vector>

using namespace Atlas;
using namespace Atlas::test_support::metrics;

namespace
{
// The longest run is cache_test_2.s on h_nf: 22,280 cycles (9,548 on
// rvss, where the two cache_lab matmul programs are longest, 15,117). The cap
// leaves room for a longer example without letting a loop through. The
// same cap as the rvss sweep in profiler_metrics_speedup_test.cpp.
constexpr unsigned kCycleCap = 40000;

struct ModelParam
{
    const char   *name;
    ProcessorType type;
};

/// ctest names each test by its parameter as printed: the model's name.
void PrintTo(const ModelParam &model, std::ostream *os)
{
    *os << model.name;
}

std::vector<ModelParam> models()
{
    std::vector<ModelParam> out;
    for (const auto &[name, type] : allModels())
        out.push_back({name, type});
    return out;
}

std::vector<std::string> examplePrograms()
{
    std::vector<std::string> out;
    QDirIterator it(QStringLiteral("../examples"), {QStringLiteral("*.s"), QStringLiteral("*.asm")},
                    QDir::Files, QDirIterator::Subdirectories);
    while (it.hasNext())
        out.push_back(it.next().toStdString());
    std::sort(out.begin(), out.end());
    return out;
}
} // namespace

class ExamplesEnd : public ::testing::TestWithParam<ModelParam>
{
};

TEST_P(ExamplesEnd, EveryExampleEndsWithinTheCycleCap)
{
    const std::vector<std::string> programs = examplePrograms();
    // All of examples/ was found (58 programs when this was written), not
    // an empty directory from a wrong working directory.
    ASSERT_GT(programs.size(), 50u);

    std::vector<std::string> notEnded;
    for (const std::string &path : programs)
    {
        try
        {
            const MetricsRun run = runFile(path, GetParam().type, kCycleCap);
            if (!run.halted)
                notEnded.push_back(path + " (still running after " +
                                   std::to_string(run.processor->cycle_s_) + " cycles)");
        }
        catch (const std::exception &e)
        {
            notEnded.push_back(path + " (" + e.what() + ")");
        }
    }
    std::string listed;
    for (const std::string &n : notEnded)
        listed += "\n  " + n;
    EXPECT_TRUE(notEnded.empty()) << GetParam().name << ":" << listed;
}

INSTANTIATE_TEST_SUITE_P(AllModels, ExamplesEnd, ::testing::ValuesIn(models()),
                         [](const ::testing::TestParamInfo<ModelParam> &info)
                         { return std::string(info.param.name); });

/**
 * @file cache_stats_test_support.h
 * @brief Tells whether a cache level's config panel shows the cache's own
 *        counters. Shared by the two cache window harnesses
 *        (cache_tab_gui_test.cpp and cache_window_harness.h).
 *
 * A cache announces its counters with cacheStatsUpdatedSignal. During a Run
 * the cache is on the worker thread, so the panel receives them as queued
 * events, and a run can look finished to the window before the panel has
 * shown the last of them. A fixed spin(50) after the run was a bet on how
 * fast the event loop is; a busy machine can lose it. The condition that
 * matters is that the panel's hits, misses, evictions and write-backs equal
 * the cache's: wait for that.
 */
#ifndef ATLAS_TEST_CACHE_STATS_TEST_SUPPORT_H
#define ATLAS_TEST_CACHE_STATS_TEST_SUPPORT_H

#include "processor/cache/cache.h"
#include "ui/cache_tab/cache_config_widget.h"

#include <QLineEdit>
#include <QString>

namespace Atlas::test_support::cache_stats
{
/// True once `panel` shows `cache`'s hit, miss, eviction and write-back counts.
inline bool shown(const CacheConfigWidget *panel, const Cache *cache)
{
    if (!panel || !cache)
        return false;
    const auto text = [panel](const char *field)
    {
        const QLineEdit *edit = panel->findChild<QLineEdit *>(field);
        return edit ? edit->text() : QStringLiteral("<no field>");
    };
    const auto number = [](size_t n) { return QString::number(static_cast<qulonglong>(n)); };
    return text("hitsLineEdit") == number(cache->getHitCount()) &&
           text("missesLineEdit") == number(cache->getMissCount()) &&
           text("evictionsLineEdit") == number(cache->getEvictionCount()) &&
           text("writeBackLineEdit") == number(cache->getWriteBackCount());
}
} // namespace Atlas::test_support::cache_stats

#endif // ATLAS_TEST_CACHE_STATS_TEST_SUPPORT_H

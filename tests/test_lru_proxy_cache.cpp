#include "xinchuang/core/LruProxyCache.hpp"

#include "mini_test.hpp"

int main() {
    using namespace xc::core;

    LruProxyCache defaultCache;
    EXPECT_EQ(defaultCache.usedBytes(), static_cast<Bytes>(0));
    EXPECT_EQ(defaultCache.size(), static_cast<std::size_t>(0));

    LruProxyCache cache(1000);

    FileMeta metaA;
    metaA.size = 100;
    metaA.inode = 1;
    metaA.path = "/cache/a.mp4";
    FileMeta metaB;
    metaB.size = 200;
    metaB.inode = 2;
    metaB.path = "/cache/b.mp4";

    auto makeEntry = [](const char* path, const FileMeta& meta, Bytes size,
                        const char* fpValue) {
        ProxyEntry entry;
        entry.proxyPath = path;
        entry.sourceMeta = meta;
        entry.fileSizeBytes = size;
        entry.ready = true;
        entry.fingerprint.value = fpValue;
        return entry;
    };

    cache.upsert(makeEntry("/cache/a.mp4", metaA, 600, "a"), 1);
    cache.upsert(makeEntry("/cache/b.mp4", metaB, 300, "b"), 2);
    EXPECT_EQ(cache.size(), static_cast<std::size_t>(2));
    EXPECT_EQ(cache.usedBytes(), static_cast<Bytes>(900));

    Result<std::string> hit = cache.findByMeta(metaA, 10);
    EXPECT_TRUE(hit.isOk());
    EXPECT_EQ(hit.value, std::string("/cache/a.mp4"));

    // 配额未超，不产生淘汰计划。
    EvictionPlan noPlan = cache.planEviction(100);
    EXPECT_TRUE(noPlan.pathsToRemove.empty());

    // 需要 200 字节时，总占用 1100 超过 1000，应淘汰最久未访问的 b(300)。
    EvictionPlan plan = cache.planEviction(200);
    EXPECT_EQ(plan.pathsToRemove.size(), static_cast<std::size_t>(1));
    EXPECT_EQ(plan.pathsToRemove[0], std::string("/cache/b.mp4"));
    EXPECT_EQ(plan.bytesFreed, static_cast<Bytes>(300));
    EXPECT_EQ(cache.size(), static_cast<std::size_t>(2));  // 计划阶段不改索引

    cache.applyEviction(plan);
    EXPECT_EQ(cache.size(), static_cast<std::size_t>(1));
    EXPECT_EQ(cache.usedBytes(), static_cast<Bytes>(600));

    // 并发槽位上限为 1，不排队。
    EXPECT_TRUE(cache.tryAcquireSlot());
    EXPECT_TRUE(cache.isSlotBusy());
    EXPECT_FALSE(cache.tryAcquireSlot());
    cache.releaseSlot();
    EXPECT_FALSE(cache.isSlotBusy());
    EXPECT_TRUE(cache.tryAcquireSlot());

    Fingerprint fpA;
    fpA.value = "a";
    Result<std::string> fpHit = cache.find(fpA, 20);
    EXPECT_TRUE(fpHit.isOk());

    return MINI_TEST_REPORT("test_lru_proxy_cache");
}

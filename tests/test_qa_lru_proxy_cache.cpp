#include <fstream>
#include <limits>
#include <string>
#include <sys/stat.h>
#include <unistd.h>

#include "mini_test.hpp"
#include "xinchuang/core/LruProxyCache.hpp"

namespace {

using namespace xc::core;

ProxyEntry makeEntry(const std::string& path, Bytes size,
                     const std::string& fingerprintValue) {
    ProxyEntry entry;
    entry.proxyPath = path;
    entry.fileSizeBytes = size;
    entry.fingerprint.value = fingerprintValue;
    entry.ready = true;
    return entry;
}

bool pathExists(const std::string& path) {
    struct stat info {};
    return ::stat(path.c_str(), &info) == 0;
}

}  // namespace

// QA 补充测试：与 test_lru_proxy_cache.cpp 不重复。
// 关注点：恰好 2 GB 配额边界、三条目按 lastAccessTick 升序淘汰、
//        upsert/findByMeta 更新访问时间后淘汰顺序改变、槽位状态幂等性、
//        planEviction/applyEviction 均不执行物理删除、uint64 溢出保护。
int main() {
    // --- 1. 配额恰好等于默认 2 GB 的边界 ---
    LruProxyCache quotaCache(kDefaultQuotaBytes);
    quotaCache.upsert(makeEntry("/proxy/big.mp4", kDefaultQuotaBytes, "big"), 1);
    EXPECT_EQ(quotaCache.usedBytes(), kDefaultQuotaBytes);
    // 占用恰好等于配额：无新增需求时不淘汰。
    EvictionPlan exact = quotaCache.planEviction(0);
    EXPECT_TRUE(exact.pathsToRemove.empty());
    EXPECT_EQ(exact.bytesFreed, static_cast<Bytes>(0));
    // 仅多 1 字节即触发淘汰。
    EvictionPlan overByOne = quotaCache.planEviction(1);
    EXPECT_EQ(overByOne.pathsToRemove.size(), static_cast<std::size_t>(1));
    EXPECT_EQ(overByOne.pathsToRemove[0], std::string("/proxy/big.mp4"));

    // --- 2. 三个条目按 lastAccessTick 升序淘汰（插入顺序与访问顺序不同） ---
    LruProxyCache cache(1000);
    cache.upsert(makeEntry("/proxy/c1", 100, "f1"), 30);
    cache.upsert(makeEntry("/proxy/c2", 200, "f2"), 10);
    cache.upsert(makeEntry("/proxy/c3", 300, "f3"), 20);
    EXPECT_EQ(cache.usedBytes(), static_cast<Bytes>(600));
    // 需释放 1 字节：最旧的 c2(tick=10) 入选。
    EvictionPlan one = cache.planEviction(401);
    EXPECT_EQ(one.pathsToRemove.size(), static_cast<std::size_t>(1));
    EXPECT_EQ(one.pathsToRemove[0], std::string("/proxy/c2"));
    // 需释放 201 字节：先 c2(200) 再 c3(300)，累计 500 后停。
    EvictionPlan two = cache.planEviction(601);
    EXPECT_EQ(two.pathsToRemove.size(), static_cast<std::size_t>(2));
    EXPECT_EQ(two.pathsToRemove[0], std::string("/proxy/c2"));
    EXPECT_EQ(two.pathsToRemove[1], std::string("/proxy/c3"));
    EXPECT_EQ(two.bytesFreed, static_cast<Bytes>(500));

    // tick 相同按插入顺序，保证淘汰计划可复现。
    LruProxyCache tieCache(150);
    tieCache.upsert(makeEntry("/proxy/first", 100, "t1"), 5);
    tieCache.upsert(makeEntry("/proxy/second", 100, "t2"), 5);
    EvictionPlan tie = tieCache.planEviction(1);
    EXPECT_EQ(tie.pathsToRemove.size(), static_cast<std::size_t>(1));
    EXPECT_EQ(tie.pathsToRemove[0], std::string("/proxy/first"));

    // --- 3. upsert 更新访问时间后，淘汰顺序改变 ---
    LruProxyCache upsertCache(1000);
    upsertCache.upsert(makeEntry("/proxy/a", 100, "fa"), 10);
    upsertCache.upsert(makeEntry("/proxy/b", 200, "fb"), 20);
    upsertCache.upsert(makeEntry("/proxy/c", 300, "fc"), 30);
    EvictionPlan before = upsertCache.planEviction(401);
    EXPECT_EQ(before.pathsToRemove.size(), static_cast<std::size_t>(1));
    EXPECT_EQ(before.pathsToRemove[0], std::string("/proxy/a"));
    // 用相同指纹 upsert 刷新 a 的访问时间为 40，此时最旧的是 b。
    upsertCache.upsert(makeEntry("/proxy/a", 100, "fa"), 40);
    EXPECT_EQ(upsertCache.size(), static_cast<std::size_t>(3));  // 更新而非新增
    EvictionPlan after = upsertCache.planEviction(401);
    EXPECT_EQ(after.pathsToRemove.size(), static_cast<std::size_t>(1));
    EXPECT_EQ(after.pathsToRemove[0], std::string("/proxy/b"));

    // findByMeta 命中同样刷新 LRU。
    LruProxyCache metaCache(1000);
    FileMeta metaA;
    metaA.size = 100;
    metaA.mtimeNs = 123;
    metaA.inode = 1;
    ProxyEntry entryA = makeEntry("/proxy/ma", 100, "ma");
    entryA.sourceMeta = metaA;
    metaCache.upsert(entryA, 10);
    metaCache.upsert(makeEntry("/proxy/mb", 200, "mb"), 20);
    EXPECT_EQ(metaCache.usedBytes(), static_cast<Bytes>(300));
    // 占用 300 + 需求 701 = 1001 > 配额 1000，触发 1 字节的淘汰需求。
    EvictionPlan metaBefore = metaCache.planEviction(701);
    EXPECT_EQ(metaBefore.pathsToRemove.size(), static_cast<std::size_t>(1));
    EXPECT_EQ(metaBefore.pathsToRemove[0], std::string("/proxy/ma"));
    const Result<std::string> hit = metaCache.findByMeta(metaA, 50);
    EXPECT_TRUE(hit.isOk());
    EvictionPlan metaAfter = metaCache.planEviction(701);
    EXPECT_EQ(metaAfter.pathsToRemove.size(), static_cast<std::size_t>(1));
    EXPECT_EQ(metaAfter.pathsToRemove[0], std::string("/proxy/mb"));

    // --- 4. 并发槽位状态：失败获取不改变状态，release 幂等 ---
    LruProxyCache slotCache;
    EXPECT_FALSE(slotCache.isSlotBusy());
    EXPECT_TRUE(slotCache.tryAcquireSlot());
    EXPECT_TRUE(slotCache.isSlotBusy());
    EXPECT_FALSE(slotCache.tryAcquireSlot());  // 第二次必然失败
    EXPECT_TRUE(slotCache.isSlotBusy());       // 失败不改变占用状态
    slotCache.releaseSlot();
    slotCache.releaseSlot();                   // 幂等释放
    EXPECT_FALSE(slotCache.isSlotBusy());
    EXPECT_TRUE(slotCache.tryAcquireSlot());   // 可重新获取

    // --- 5. planEviction / applyEviction 都不执行物理删除 ---
    const std::string suffix = std::to_string(::getpid());
    const std::string path1 = "/tmp/xc_qa_lru_p1_" + suffix;
    const std::string path2 = "/tmp/xc_qa_lru_p2_" + suffix;
    {
        std::ofstream out1(path1);
        out1 << "qa";
        std::ofstream out2(path2);
        out2 << "qa";
    }
    EXPECT_TRUE(pathExists(path1));
    EXPECT_TRUE(pathExists(path2));
    LruProxyCache diskCache(1000);
    diskCache.upsert(makeEntry(path1, 600, "p1"), 1);
    diskCache.upsert(makeEntry(path2, 300, "p2"), 2);
    EvictionPlan diskPlan = diskCache.planEviction(200);
    EXPECT_EQ(diskPlan.pathsToRemove.size(), static_cast<std::size_t>(1));
    EXPECT_EQ(diskPlan.pathsToRemove[0], path1);
    EXPECT_TRUE(pathExists(path1));            // plan 阶段不删
    diskCache.applyEviction(diskPlan);
    EXPECT_EQ(diskCache.size(), static_cast<std::size_t>(1));
    EXPECT_TRUE(pathExists(path1));            // apply 阶段仍不删（由 app 层删）
    ::remove(path1.c_str());
    ::remove(path2.c_str());

    // --- 6. uint64 溢出保护：required 极大时产出完整淘汰计划而非整数回绕 ---
    LruProxyCache overflowCache(1000);
    overflowCache.upsert(makeEntry("/proxy/x", 100, "fx"), 1);
    EvictionPlan overflow =
        overflowCache.planEviction(std::numeric_limits<Bytes>::max());
    EXPECT_EQ(overflow.pathsToRemove.size(), static_cast<std::size_t>(1));
    EXPECT_EQ(overflow.bytesFreed, static_cast<Bytes>(100));

    return MINI_TEST_REPORT("test_qa_lru_proxy_cache");
}

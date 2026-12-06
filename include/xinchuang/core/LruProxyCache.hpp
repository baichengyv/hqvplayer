#pragma once

#include <cstddef>
#include <string>
#include <vector>

#include "xinchuang/core/FileFingerprint.hpp"
#include "xinchuang/core/Types.hpp"

namespace xc::core {

constexpr Bytes kDefaultQuotaBytes = 2ULL * 1024ULL * 1024ULL * 1024ULL;
constexpr int kMaxConcurrentRepairs = 1;

struct ProxyEntry {
    Fingerprint fingerprint;
    FileMeta sourceMeta;
    ProfileDigest digest;
    std::string proxyPath;
    Bytes fileSizeBytes{0};
    Tick lastAccessTick{0};
    bool ready{false};
    bool generating{false};
};

struct EvictionPlan {
    std::vector<std::string> pathsToRemove;
    Bytes bytesFreed{0};
};

class LruProxyCache {
public:
    explicit LruProxyCache(Bytes quotaBytes = kDefaultQuotaBytes);

    // 命中时更新 lastAccessTick 并返回代理路径。
    Result<std::string> findByMeta(const FileMeta& meta, Tick now);
    Result<std::string> find(const Fingerprint& fp, Tick now);
    void upsert(const ProxyEntry& entry, Tick now);

    bool tryAcquireSlot() noexcept;
    void releaseSlot() noexcept;
    bool isSlotBusy() const noexcept;

    // 按 lastAccessTick 升序产出淘汰计划；不执行物理删除。
    EvictionPlan planEviction(Bytes requiredBytes) const;
    // 仅更新内存索引，物理删除由 app 层执行。
    void applyEviction(const EvictionPlan& plan);

    Bytes usedBytes() const noexcept;
    void setQuota(Bytes quota) noexcept;  // P1 预留，本轮 UI 不暴露
    std::size_t size() const noexcept;

private:
    Bytes quotaBytes_{kDefaultQuotaBytes};
    std::vector<ProxyEntry> entries_;
    bool slotBusy_{false};
};

}  // namespace xc::core

#include "xinchuang/core/LruProxyCache.hpp"

#include <algorithm>
#include <limits>
#include <numeric>

namespace xc::core {

LruProxyCache::LruProxyCache(Bytes quotaBytes) : quotaBytes_(quotaBytes) {}

Result<std::string> LruProxyCache::findByMeta(const FileMeta& meta, Tick now) {
    for (auto& entry : entries_) {
        if (!entry.ready) {
            continue;
        }
        if (!FileFingerprint::metaMatches(entry.sourceMeta, meta)) {
            continue;
        }
        entry.lastAccessTick = now;
        return Result<std::string>::ok(entry.proxyPath);
    }
    return Result<std::string>::fail(ResultCode::NotFound, "缓存未命中");
}

Result<std::string> LruProxyCache::find(const Fingerprint& fp, Tick now) {
    for (auto& entry : entries_) {
        if (!entry.ready || entry.fingerprint.value != fp.value) {
            continue;
        }
        entry.lastAccessTick = now;
        return Result<std::string>::ok(entry.proxyPath);
    }
    return Result<std::string>::fail(ResultCode::NotFound, "缓存未命中");
}

void LruProxyCache::upsert(const ProxyEntry& entry, Tick now) {
    for (auto& existing : entries_) {
        if (existing.fingerprint.value == entry.fingerprint.value) {
            existing = entry;
            existing.lastAccessTick = now;
            return;
        }
    }
    ProxyEntry copied = entry;
    copied.lastAccessTick = now;
    entries_.push_back(copied);
}

bool LruProxyCache::tryAcquireSlot() noexcept {
    if (slotBusy_) {
        return false;
    }
    slotBusy_ = true;
    return true;
}

void LruProxyCache::releaseSlot() noexcept { slotBusy_ = false; }

bool LruProxyCache::isSlotBusy() const noexcept { return slotBusy_; }

EvictionPlan LruProxyCache::planEviction(Bytes requiredBytes) const {
    EvictionPlan plan;
    const Bytes used = usedBytes();
    // 溢出保护：used + required 超过 uint64 上限时按无限大处理。
    const Bytes projected =
        (requiredBytes > std::numeric_limits<Bytes>::max() - used)
            ? std::numeric_limits<Bytes>::max()
            : used + requiredBytes;
    if (projected <= quotaBytes_) {
        return plan;
    }
    const Bytes needToFree = projected - quotaBytes_;

    std::vector<std::size_t> indices(entries_.size());
    std::iota(indices.begin(), indices.end(), static_cast<std::size_t>(0));
    std::sort(indices.begin(), indices.end(), [this](std::size_t a, std::size_t b) {
        if (entries_[a].lastAccessTick != entries_[b].lastAccessTick) {
            return entries_[a].lastAccessTick < entries_[b].lastAccessTick;
        }
        return a < b;  // tick 相同时保持插入顺序，保证计划可复现
    });

    Bytes freed = 0;
    for (std::size_t index : indices) {
        if (freed >= needToFree) {
            break;
        }
        plan.pathsToRemove.push_back(entries_[index].proxyPath);
        freed += entries_[index].fileSizeBytes;
    }
    plan.bytesFreed = freed;
    return plan;
}

void LruProxyCache::applyEviction(const EvictionPlan& plan) {
    entries_.erase(
        std::remove_if(entries_.begin(), entries_.end(),
                       [&plan](const ProxyEntry& entry) {
                           return std::find(plan.pathsToRemove.begin(),
                                            plan.pathsToRemove.end(),
                                            entry.proxyPath) !=
                                  plan.pathsToRemove.end();
                       }),
        entries_.end());
}

Bytes LruProxyCache::usedBytes() const noexcept {
    Bytes total = 0;
    for (const auto& entry : entries_) {
        total += entry.fileSizeBytes;
    }
    return total;
}

void LruProxyCache::setQuota(Bytes quota) noexcept { quotaBytes_ = quota; }

std::size_t LruProxyCache::size() const noexcept { return entries_.size(); }

}  // namespace xc::core

#pragma once

#include <string>

#include "xinchuang/core/Disposition.hpp"
#include "xinchuang/core/LruProxyCache.hpp"

namespace xc::core {

enum class RepairDecision {
    Skip,
    RemuxNeeded,
    DegradeNoSpace,
    DegradeBusy
};

struct RepairContext {
    Disposition disposition{Disposition::DirectPlay};
    bool fingerprintCached{false};
    bool slotAvailable{false};
    Bytes availableDiskBytes{0};
    Bytes cacheUsedBytes{0};
    Bytes quotaBytes{kDefaultQuotaBytes};
};

struct RepairVerdict {
    RepairDecision decision{RepairDecision::Skip};
    std::string reason;
};

class RepairPolicy {
public:
    RepairVerdict decide(const RepairContext& ctx) const;
};

}  // namespace xc::core

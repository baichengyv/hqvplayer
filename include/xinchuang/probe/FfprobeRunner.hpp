#pragma once

#include <string>

#include "xinchuang/core/MediaProfile.hpp"
#include "xinchuang/core/Types.hpp"

namespace xc::probe {

struct ProbeRequest {
    std::string filePath;
    std::string ffprobePath;
    int timeoutMs{2000};
};

class IFfprobeRunner {
public:
    virtual ~IFfprobeRunner() = default;
    virtual xc::core::Result<xc::core::MediaProfile> probe(const ProbeRequest& req) = 0;
};

// 子进程实现：崩溃隔离在子进程，失败按扩展名降级。
class FfprobeRunner : public IFfprobeRunner {
public:
    xc::core::Result<xc::core::MediaProfile> probe(const ProbeRequest& req) override;
};

}  // namespace xc::probe

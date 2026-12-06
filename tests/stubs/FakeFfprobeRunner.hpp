#pragma once

#include <utility>
#include <vector>

#include "xinchuang/probe/FfprobeRunner.hpp"

namespace xc::probe {

// 探测桩：返回固定画像并记录调用序列，供本机替换真实 ffprobe 子进程。
class FakeFfprobeRunner : public IFfprobeRunner {
public:
    explicit FakeFfprobeRunner(xc::core::Result<xc::core::MediaProfile> toReturn)
        : toReturn_(std::move(toReturn)) {}

    xc::core::Result<xc::core::MediaProfile> probe(const ProbeRequest& req) override {
        requests.push_back(req);
        return toReturn_;
    }

    std::vector<ProbeRequest> requests;

private:
    xc::core::Result<xc::core::MediaProfile> toReturn_;
};

}  // namespace xc::probe

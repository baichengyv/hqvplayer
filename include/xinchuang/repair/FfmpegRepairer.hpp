#pragma once

#include <string>

namespace xc::repair {

struct RepairRequest {
    std::string sourcePath;
    std::string proxyPath;
    std::string ffmpegPath;
    int niceLevel{10};
    int maxThreads{2};
};

struct RepairResult {
    bool success{false};
    std::string message;
};

class IFfmpegRepairer {
public:
    virtual ~IFfmpegRepairer() = default;
    virtual RepairResult repair(const RepairRequest& req) = 0;
};

// 子进程实现：由 app 层放到后台线程调用，低优先级 + 限线程。
class FfmpegRepairer : public IFfmpegRepairer {
public:
    RepairResult repair(const RepairRequest& req) override;
};

}  // namespace xc::repair

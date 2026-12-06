#pragma once

#include <chrono>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "xinchuang/repair/FfmpegRepairer.hpp"

namespace xc::repair {

// 重封装桩：可模拟成功 / 失败 / 延迟，并记录调用序列。
class FakeFfmpegRepairer : public IFfmpegRepairer {
public:
    FakeFfmpegRepairer(bool success, std::string message, int delayMs = 0)
        : success_(success), message_(std::move(message)), delayMs_(delayMs) {}

    RepairResult repair(const RepairRequest& req) override {
        requests.push_back(req);
        if (delayMs_ > 0) {
            std::this_thread::sleep_for(std::chrono::milliseconds(delayMs_));
        }
        return RepairResult{success_, message_};
    }

    std::vector<RepairRequest> requests;

private:
    bool success_{false};
    std::string message_;
    int delayMs_{0};
};

}  // namespace xc::repair

#pragma once

#include <cstdint>
#include <string>
#include <utility>

namespace xc::core {

// 统一结果码：语义固定，禁止用异常承载业务失败。
enum class ResultCode {
    Ok,
    InvalidArgument,
    NotFound,
    Timeout,
    ParseError,
    IoError,
    Unsupported,
    QuotaExceeded,
    ConcurrencyLimit,
    Failed
};

// 通用返回值。value 在失败时为默认构造值，message 为中文可读文本。
template <typename T>
struct Result {
    ResultCode code{ResultCode::Failed};
    T value{};
    std::string message;

    static Result ok(T v) {
        Result r;
        r.code = ResultCode::Ok;
        r.value = std::move(v);
        return r;
    }

    static Result fail(ResultCode c, std::string msg) {
        Result r;
        r.code = c;
        r.message = std::move(msg);
        return r;
    }

    bool isOk() const noexcept { return code == ResultCode::Ok; }
    explicit operator bool() const noexcept { return isOk(); }
};

// void 特化：只返回码与消息。
template <>
struct Result<void> {
    ResultCode code{ResultCode::Failed};
    std::string message;

    static Result<void> ok() {
        Result<void> r;
        r.code = ResultCode::Ok;
        return r;
    }

    static Result<void> fail(ResultCode c, std::string msg) {
        Result<void> r;
        r.code = c;
        r.message = std::move(msg);
        return r;
    }

    bool isOk() const noexcept { return code == ResultCode::Ok; }
};

using Bytes = std::uint64_t;
using Tick = std::uint64_t;  // 逻辑时钟，由 app 层单调递增注入，不读系统时钟。

}  // namespace xc::core

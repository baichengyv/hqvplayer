#include "xinchuang/video/ChildProcessEnv.hpp"

#include <cstdlib>
#include <cstring>

#include <sys/stat.h>

extern char** environ;

namespace xc::video {
namespace {

const char* kLibraryPathKey = "LD_LIBRARY_PATH=";

bool directoryExists(const std::string& path) {
    struct stat info {};
    if (path.empty() || ::stat(path.c_str(), &info) != 0) {
        return false;
    }
    return S_ISDIR(info.st_mode);
}

}  // namespace

std::string ChildProcessEnv::siblingLibDir(const std::string& executablePath) {
    if (executablePath.empty()) {
        return std::string();
    }
    const std::size_t slash = executablePath.find_last_of('/');
    if (slash == std::string::npos) {
        return std::string();
    }
    std::string base = executablePath.substr(0, slash);
    // 去掉末尾多余的斜杠（例如 "dir//ffmpeg"）。
    while (!base.empty() && base.back() == '/') {
        base.pop_back();
    }
    const std::string candidate = base + "/../lib";
    if (!directoryExists(candidate)) {
        return std::string();
    }
    return candidate;
}

ChildProcessEnv::ChildProcessEnv(const std::string& executablePath) {
    const std::string libDir = siblingLibDir(executablePath);
    if (libDir.empty()) {
        // 无同包库目录：直接完整继承当前环境。
        for (char** entry = environ; entry != nullptr && *entry != nullptr; ++entry) {
            storage_.emplace_back(*entry);
        }
    } else {
        bool replaced = false;
        const std::size_t keyLength = std::strlen(kLibraryPathKey);
        for (char** entry = environ; entry != nullptr && *entry != nullptr; ++entry) {
            const std::string item(*entry);
            if (item.compare(0, keyLength, kLibraryPathKey) == 0) {
                const std::string existing = item.substr(keyLength);
                std::string merged = libDir;
                if (!existing.empty()) {
                    merged += ":" + existing;
                }
                storage_.push_back(std::string(kLibraryPathKey) + merged);
                replaced = true;
                patched_ = true;
                continue;
            }
            storage_.emplace_back(item);
        }
        if (!replaced) {
            storage_.push_back(std::string(kLibraryPathKey) + libDir);
            patched_ = true;
        }
    }

    pointers_.reserve(storage_.size() + 1);
    for (std::string& item : storage_) {
        pointers_.push_back(const_cast<char*>(item.c_str()));
    }
    pointers_.push_back(nullptr);
}

char** ChildProcessEnv::data() noexcept { return pointers_.data(); }

}  // namespace xc::video

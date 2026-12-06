#include "xinchuang/probe/FfprobeRunner.hpp"

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <iostream>
#include <string>
#include <vector>

#include <fcntl.h>
#include <poll.h>
#include <sys/wait.h>
#include <unistd.h>

#include "FfprobeJsonParser.hpp"

namespace xc::probe {
namespace {

using xc::core::AudioCodec;
using xc::core::Bytes;
using xc::core::Container;
using xc::core::MediaProfile;
using xc::core::Result;
using xc::core::ResultCode;
using xc::core::VideoCodec;

const char* kLogPrefix = "[probe]";

std::string extensionOf(const std::string& path) {
    const std::size_t dot = path.find_last_of('.');
    const std::size_t slash = path.find_last_of('/');
    if (dot != std::string::npos && (slash == std::string::npos || dot > slash)) {
        return path.substr(dot);
    }
    return std::string();
}

Container containerFromFormat(const std::string& formatName) {
    if (formatName.find("mp4") != std::string::npos ||
        formatName.find("mov") != std::string::npos) {
        return Container::Mp4;
    }
    if (formatName.find("matroska") != std::string::npos) {
        return Container::Mkv;
    }
    if (formatName.find("avi") != std::string::npos) {
        return Container::Avi;
    }
    if (formatName.find("mpegts") != std::string::npos) {
        return Container::Ts;
    }
    return Container::Unknown;
}

const detail::JsonValue* child(const detail::JsonValue* parent, const char* key) {
    return parent == nullptr ? nullptr : parent->get(key);
}

std::string stringField(const detail::JsonValue* parent, const char* key) {
    const detail::JsonValue* value = child(parent, key);
    return value == nullptr ? std::string() : value->asString();
}

double numberField(const detail::JsonValue* parent, const char* key) {
    const detail::JsonValue* value = child(parent, key);
    return value == nullptr ? 0.0 : value->asNumber();
}

double parseFrameRate(const std::string& rational) {
    int numerator = 0;
    int denominator = 0;
    if (std::sscanf(rational.c_str(), "%d/%d", &numerator, &denominator) != 2 ||
        denominator <= 0 || numerator <= 0) {
        return 0.0;
    }
    return static_cast<double>(numerator) / static_cast<double>(denominator);
}

bool fillProfile(const std::string& json, MediaProfile& profile,
                 const std::string& fallbackExtension) {
    detail::JsonParser parser(json);
    detail::JsonValue root;
    if (!parser.parse(root)) {
        return false;
    }
    const detail::JsonValue* format = root.get("format");
    if (format == nullptr) {
        return false;
    }

    profile.probeSucceeded = true;
    profile.extension = fallbackExtension;
    const std::string formatName = stringField(format, "format_name");
    profile.container = containerFromFormat(formatName);
    profile.durationSec = numberField(format, "duration");
    profile.durationKnown = profile.durationSec > 0.0;
    profile.fileSizeBytes = static_cast<Bytes>(numberField(format, "size"));

    const detail::JsonValue* streams = root.get("streams");
    if (streams == nullptr || streams->type != detail::JsonValue::Type::Array) {
        return true;
    }
    for (const detail::JsonValue& stream : streams->arrayValue) {
        const std::string codecType = stringField(&stream, "codec_type");
        if (codecType == "video" && profile.videoCodec == VideoCodec::Unknown) {
            const std::string codec = stringField(&stream, "codec_name");
            if (codec == "h264") {
                profile.videoCodec = VideoCodec::H264;
            } else if (codec == "hevc" || codec == "h265") {
                profile.videoCodec = VideoCodec::H2658Bit;
            }
            profile.width = static_cast<int>(numberField(&stream, "width"));
            profile.height = static_cast<int>(numberField(&stream, "height"));
            profile.frameRate = parseFrameRate(stringField(&stream, "avg_frame_rate"));
            profile.hasFrameRateMeta = profile.frameRate > 0.0;
            if (numberField(&stream, "start_time") < 0.0) {
                profile.timestamp.negativeStart = true;
            }
        } else if (codecType == "audio" && !profile.hasAudio) {
            profile.hasAudio = true;
            const std::string codec = stringField(&stream, "codec_name");
            if (codec == "aac") {
                profile.audioCodec = AudioCodec::Aac;
            } else if (codec == "mp3") {
                profile.audioCodec = AudioCodec::Mp3;
            } else if (codec == "pcm_s16le" || codec == "pcm_s24le") {
                profile.audioCodec = AudioCodec::Pcm;
            }
        }
    }
    return true;
}

Result<MediaProfile> degrade(const ProbeRequest& req, const std::string& reason) {
    std::cerr << kLogPrefix << " 探测失败，按扩展名降级：" << reason << std::endl;
    MediaProfile profile = MediaProfile::guessByExtension(extensionOf(req.filePath), 0);
    return Result<MediaProfile>::ok(profile);
}

}  // namespace

Result<MediaProfile> FfprobeRunner::probe(const ProbeRequest& req) {
    if (req.filePath.empty() || req.ffprobePath.empty()) {
        return Result<MediaProfile>::fail(ResultCode::InvalidArgument,
                                          "探测参数不完整");
    }

    int pipeFds[2] = {-1, -1};
    if (::pipe(pipeFds) != 0) {
        return degrade(req, "无法创建管道");
    }

    const pid_t childPid = ::fork();
    if (childPid < 0) {
        ::close(pipeFds[0]);
        ::close(pipeFds[1]);
        return degrade(req, "无法 fork 子进程");
    }
    if (childPid == 0) {
        ::dup2(pipeFds[1], STDOUT_FILENO);
        ::close(pipeFds[0]);
        ::close(pipeFds[1]);
        const int nullFd = ::open("/dev/null", O_WRONLY);
        if (nullFd >= 0) {
            ::dup2(nullFd, STDERR_FILENO);
            ::close(nullFd);
        }

        std::vector<std::string> arguments = {
            req.ffprobePath, "-v", "error", "-show_format", "-show_streams",
            "-of", "json", "-probesize", "1048576", "-analyzeduration", "1000000",
            "-read_intervals", "%+#2", req.filePath};
        std::vector<char*> argv;
        argv.reserve(arguments.size() + 1);
        for (std::string& argument : arguments) {
            argv.push_back(const_cast<char*>(argument.c_str()));
        }
        argv.push_back(nullptr);
        ::execvp(argv[0], argv.data());
        ::_exit(127);
    }

    ::close(pipeFds[1]);
    std::string output;
    char buffer[4096] = {0};
    const auto start = std::chrono::steady_clock::now();
    bool timedOut = false;

    while (true) {
        const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
                                 std::chrono::steady_clock::now() - start).count();
        int remaining = req.timeoutMs - static_cast<int>(elapsed);
        if (remaining <= 0) {
            timedOut = true;
            ::kill(childPid, SIGKILL);
            break;
        }
        struct pollfd pollFd;
        pollFd.fd = pipeFds[0];
        pollFd.events = POLLIN;
        pollFd.revents = 0;
        const int ready = ::poll(&pollFd, 1, remaining);
        if (ready == 0) {
            timedOut = true;
            ::kill(childPid, SIGKILL);
            break;
        }
        if (ready < 0) {
            if (errno == EINTR) {
                continue;
            }
            break;
        }
        const ssize_t bytes = ::read(pipeFds[0], buffer, sizeof(buffer));
        if (bytes <= 0) {
            break;
        }
        output.append(buffer, static_cast<std::size_t>(bytes));
    }

    ::close(pipeFds[0]);
    int status = 0;
    while (::waitpid(childPid, &status, 0) < 0 && errno == EINTR) {
    }

    if (timedOut) {
        return degrade(req, "探测超时");
    }
    if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) {
        return degrade(req, "ffprobe 异常退出");
    }

    MediaProfile profile;
    if (!fillProfile(output, profile, extensionOf(req.filePath))) {
        return degrade(req, "JSON 解析失败");
    }
    return Result<MediaProfile>::ok(profile);
}

}  // namespace xc::probe

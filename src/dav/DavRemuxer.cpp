#include "xinchuang/dav/DavRemuxer.hpp"

#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <vector>

#include <fcntl.h>
#include <sys/wait.h>
#include <unistd.h>

namespace xc::dav {
namespace {

constexpr std::size_t kDahuaFileHeaderSize = 0x400;
constexpr std::size_t kBlockHeaderSize = 24;
constexpr std::size_t kBlockTailSize = 8;  // 块尾 "dhav" + 回退偏移
constexpr std::uint32_t kMinBlockLength = 24;

// 块类型（块头第 4 字节）。
constexpr unsigned kTypeVideoKey = 0xfd;    // 视频关键帧（含 SPS/PPS）
constexpr unsigned kTypeVideoInter = 0xfc;  // 视频非关键帧
constexpr unsigned kTypeAudio = 0xf0;       // 音频帧
constexpr unsigned kTypeMeta = 0xf1;        // JSON 元数据，直接跳过

// 与 FFmpeg dhav.c 相同的采样率索引表。
constexpr int kSampleRates[] = {8000,  4000,  8000,  11025, 16000, 20000, 22050,
                                32000, 44100, 48000, 96000, 192000, 64000};

std::uint32_t readLe32(const unsigned char* p) {
    return static_cast<std::uint32_t>(p[0]) |
           (static_cast<std::uint32_t>(p[1]) << 8) |
           (static_cast<std::uint32_t>(p[2]) << 16) |
           (static_cast<std::uint32_t>(p[3]) << 24);
}

std::uint16_t readLe16(const unsigned char* p) {
    return static_cast<std::uint16_t>(static_cast<std::uint16_t>(p[0]) |
                                      (static_cast<std::uint16_t>(p[1]) << 8));
}

// 视频编码号 -> ffmpeg 裸流输入格式。映射与 dhav.c 的 codec_id 分支一致。
std::string videoFormatOf(unsigned codec) {
    switch (codec) {
        case 0x1: return "m4v";     // MPEG-4 Part 2
        case 0x3: return "mjpeg";   // MJPEG
        case 0x2:
        case 0x4:
        case 0x8: return "h264";    // H.264
        case 0xc: return "hevc";    // H.265
        default: return std::string();
    }
}

// 音频编码号 -> ffmpeg 裸流输入格式。ADPCM 无裸流解封装器，返回空表示放弃音频。
std::string audioFormatOf(unsigned codec) {
    switch (codec) {
        case 0x07: return "s8";      // PCM signed 8-bit
        case 0x0c:
        case 0x10: return "s16le";   // PCM signed 16-bit LE
        case 0x0a:
        case 0x16: return "mulaw";   // G.711 mu-law
        case 0x0e: return "alaw";    // G.711 A-law
        case 0x1a: return "aac";     // AAC (ADTS)
        case 0x1f: return "mp2";     // MPEG-1 Layer II
        case 0x21: return "mp3";     // MPEG-1 Layer III
        default: return std::string();
    }
}

// 解析块头扩展区，填充流参数。字段布局照搬 dhav.c 的 parse_ext()。
void parseExt(const unsigned char* ext, std::size_t length, DavStreamInfo& info,
              bool& videoCodecSeen, unsigned& videoCodec, bool& audioCodecSeen,
              unsigned& audioCodec, int& audioRateIndex) {
    std::size_t pos = 0;
    while (pos < length) {
        const unsigned type = ext[pos];
        switch (type) {
            case 0x80:
                if (pos + 4 > length) return;
                info.width = 8 * ext[pos + 2];
                info.height = 8 * ext[pos + 3];
                pos += 4;
                break;
            case 0x81:
                if (pos + 4 > length) return;
                videoCodec = ext[pos + 2];
                info.frameRate = ext[pos + 3];
                videoCodecSeen = true;
                pos += 4;
                break;
            case 0x82:
                if (pos + 8 > length) return;
                info.width = readLe16(ext + pos + 4);
                info.height = readLe16(ext + pos + 6);
                pos += 8;
                break;
            case 0x83:
                if (pos + 4 > length) return;
                info.audioChannels = ext[pos + 1];
                audioCodec = ext[pos + 2];
                audioRateIndex = ext[pos + 3];
                audioCodecSeen = true;
                pos += 4;
                break;
            case 0x8c:
                if (pos + 8 > length) return;
                info.audioChannels = ext[pos + 2];
                audioCodec = ext[pos + 3];
                audioRateIndex = ext[pos + 4];
                audioCodecSeen = true;
                pos += 8;
                break;
            case 0x91:
            case 0x92:
            case 0x93:
            case 0x95:
            case 0x9a:
            case 0x9b:
            case 0xb3:
            case 0x88:
                pos += 8;
                break;
            case 0x84:
            case 0x85:
            case 0x8b:
            case 0x94:
            case 0x96:
            case 0xa0:
            case 0xb2:
            case 0xb4:
                pos += 4;
                break;
            default:
                // 未知扩展项：无法确定长度，放弃剩余部分（与 dhav.c 行为一致）。
                return;
        }
    }
}

// 子进程执行 ffmpeg：stdout 丢弃，stderr 归集用于失败诊断。
bool runFfmpeg(const std::string& ffmpegPath,
               const std::vector<std::string>& arguments, std::string& stderrOut) {
    stderrOut.clear();
    if (ffmpegPath.empty()) {
        stderrOut = "ffmpeg 路径为空";
        return false;
    }
    int errPipe[2] = {-1, -1};
    if (::pipe(errPipe) != 0) {
        stderrOut = "创建管道失败";
        return false;
    }
    const pid_t childPid = ::fork();
    if (childPid < 0) {
        ::close(errPipe[0]);
        ::close(errPipe[1]);
        stderrOut = "fork 失败";
        return false;
    }
    if (childPid == 0) {
        ::close(errPipe[0]);
        ::dup2(errPipe[1], STDERR_FILENO);
        ::close(errPipe[1]);
        const int nullFd = ::open("/dev/null", O_WRONLY);
        if (nullFd >= 0) {
            ::dup2(nullFd, STDOUT_FILENO);
            ::close(nullFd);
        }
        std::vector<std::string> argvStrings = arguments;
        argvStrings.insert(argvStrings.begin(), ffmpegPath);
        std::vector<char*> argv;
        argv.reserve(argvStrings.size() + 1);
        for (std::string& item : argvStrings) {
            argv.push_back(const_cast<char*>(item.c_str()));
        }
        argv.push_back(nullptr);
        ::execv(argv[0], argv.data());
        ::_exit(127);
    }

    ::close(errPipe[1]);
    // 只保留尾部若干字节，避免长日志占用内存。
    constexpr std::size_t kKeepBytes = 2048;
    char buffer[1024];
    while (true) {
        const ssize_t bytes = ::read(errPipe[0], buffer, sizeof(buffer));
        if (bytes > 0) {
            stderrOut.append(buffer, static_cast<std::size_t>(bytes));
            if (stderrOut.size() > kKeepBytes) {
                stderrOut.erase(0, stderrOut.size() - kKeepBytes);
            }
            continue;
        }
        if (bytes < 0 && errno == EINTR) {
            continue;
        }
        break;
    }
    ::close(errPipe[0]);

    int status = 0;
    while (::waitpid(childPid, &status, 0) < 0 && errno == EINTR) {
    }
    return WIFEXITED(status) && WEXITSTATUS(status) == 0;
}

}  // namespace

bool isDahuaDav(const std::string& path) {
    std::ifstream input(path, std::ios::binary);
    if (!input) {
        return false;
    }
    char magic[5] = {0};
    input.read(magic, 5);
    if (input.gcount() < 5) {
        return false;
    }
    if (std::memcmp(magic, "DAHUA", 5) == 0) {
        return true;
    }
    return std::memcmp(magic, "DHAV", 4) == 0;
}

bool remuxToMatroska(const std::string& sourcePath, const std::string& ffmpegPath,
                     const std::string& outputPath, DavStreamInfo* infoOut,
                     std::string* errorOut) {
    DavStreamInfo info;
    const auto fail = [&](const std::string& message) {
        info.error = message;
        if (infoOut != nullptr) {
            *infoOut = info;
        }
        if (errorOut != nullptr) {
            *errorOut = message;
        }
        return false;
    };

    std::ifstream input(sourcePath, std::ios::binary);
    if (!input) {
        return fail("无法读取源文件");
    }
    char magic[5] = {0};
    input.read(magic, 5);
    if (input.gcount() < 5) {
        return fail("文件过短，不是有效的大华 DAV");
    }
    std::size_t offset = 0;
    if (std::memcmp(magic, "DAHUA", 5) == 0) {
        offset = kDahuaFileHeaderSize;
    } else if (std::memcmp(magic, "DHAV", 4) != 0) {
        return fail("文件头不是 DAHUA/DHAV，非大华专有封装");
    }
    input.clear();
    input.seekg(static_cast<std::streamoff>(offset), std::ios::beg);

    // 裸流临时文件放在输出同目录，避免跨文件系统拷贝。
    const std::string videoTemp = outputPath + ".v.tmp";
    const std::string audioTemp = outputPath + ".a.tmp";
    std::ofstream videoOut(videoTemp, std::ios::binary | std::ios::trunc);
    if (!videoOut) {
        return fail("无法创建视频临时文件");
    }
    std::ofstream audioOut(audioTemp, std::ios::binary | std::ios::trunc);
    if (!audioOut) {
        return fail("无法创建音频临时文件");
    }

    unsigned videoCodec = 0;
    unsigned audioCodec = 0;
    int audioRateIndex = -1;
    bool videoCodecSeen = false;
    bool audioCodecSeen = false;

    std::vector<unsigned char> extBuffer;
    std::vector<char> payloadBuffer(256 * 1024);
    unsigned char blockHeader[kBlockHeaderSize] = {0};

    while (true) {
        // 以块起始偏移为锚点定位，块长度（块头第 12 字节）已含块尾 8 字节标记。
        const std::streamoff blockStart = input.tellg();
        if (blockStart < 0) {
            break;
        }
        input.read(reinterpret_cast<char*>(blockHeader), kBlockHeaderSize);
        if (input.gcount() < static_cast<std::streamsize>(kBlockHeaderSize)) {
            break;  // 正常收尾
        }
        if (std::memcmp(blockHeader, "DHAV", 4) != 0) {
            // 遇到非块头：向后扫描，容忍零散填充。
            bool resynced = false;
            for (int i = 1; i < static_cast<int>(kBlockHeaderSize) - 3; ++i) {
                if (std::memcmp(blockHeader + i, "DHAV", 4) == 0) {
                    input.seekg(blockStart + i, std::ios::beg);
                    resynced = true;
                    break;
                }
            }
            if (!resynced) {
                break;
            }
            continue;
        }

        const unsigned type = blockHeader[4];
        const std::uint32_t blockLength = readLe32(blockHeader + 12);
        if (blockLength < kMinBlockLength) {
            break;
        }
        if (type == kTypeMeta) {
            input.seekg(blockStart + static_cast<std::streamoff>(blockLength),
                        std::ios::beg);
            continue;
        }

        const std::uint8_t extLength = blockHeader[22];
        if (extLength > 0) {
            extBuffer.assign(extLength, 0);
            input.read(reinterpret_cast<char*>(extBuffer.data()), extLength);
            if (input.gcount() < static_cast<std::streamsize>(extLength)) {
                break;
            }
            // 每个块都解析扩展区：视频参数（0x80/0x81）通常只在关键帧出现，
            // 音频参数（0x83/0x8c）则在音频块里，必须逐块累积。
            parseExt(extBuffer.data(), extLength, info, videoCodecSeen, videoCodec,
                     audioCodecSeen, audioCodec, audioRateIndex);
        }

        const std::size_t consumed = kBlockHeaderSize + extLength;
        if (blockLength < consumed + kBlockTailSize) {
            break;
        }
        std::size_t remaining = blockLength - consumed - kBlockTailSize;
        const bool wantVideo = (type == kTypeVideoKey || type == kTypeVideoInter);
        const bool wantAudio = (type == kTypeAudio);
        while (remaining > 0) {
            const std::size_t chunk =
                remaining < payloadBuffer.size() ? remaining : payloadBuffer.size();
            input.read(payloadBuffer.data(), static_cast<std::streamsize>(chunk));
            const std::streamsize got = input.gcount();
            if (got <= 0) {
                break;
            }
            if (wantVideo) {
                videoOut.write(payloadBuffer.data(), got);
            } else if (wantAudio) {
                audioOut.write(payloadBuffer.data(), got);
            }
            remaining -= static_cast<std::size_t>(got);
            if (static_cast<std::size_t>(got) < chunk) {
                break;
            }
        }
        if (wantVideo) {
            ++info.videoFrames;
        } else if (wantAudio) {
            ++info.audioBlocks;
        }
        input.clear();
        input.seekg(blockStart + static_cast<std::streamoff>(blockLength),
                    std::ios::beg);
    }
    videoOut.close();
    audioOut.close();

    const auto cleanup = [&]() {
        ::remove(videoTemp.c_str());
        ::remove(audioTemp.c_str());
    };

    if (info.videoFrames == 0) {
        cleanup();
        return fail("未解析到视频帧，文件可能不是完整的大华录像");
    }

    info.videoFormat = videoFormatOf(videoCodec);
    if (info.videoFormat.empty()) {
        cleanup();
        char message[128] = {0};
        std::snprintf(message, sizeof(message), "不支持的视频编码号 0x%X",
                      videoCodec);
        return fail(message);
    }

    if (audioCodecSeen) {
        info.audioFormat = audioFormatOf(audioCodec);
        if (audioRateIndex >= 0 &&
            audioRateIndex < static_cast<int>(sizeof(kSampleRates) /
                                              sizeof(kSampleRates[0]))) {
            info.sampleRate = kSampleRates[audioRateIndex];
        }
        if (info.sampleRate <= 0) {
            info.sampleRate = 8000;
        }
        if (info.audioChannels <= 0) {
            info.audioChannels = 1;
        }
    }
    if (info.videoFrames > 0 && info.frameRate > 0) {
        info.durationSec =
            static_cast<double>(info.videoFrames) / static_cast<double>(info.frameRate);
    }

    const std::string videoRate =
        info.frameRate > 0 ? std::to_string(info.frameRate) : std::string();
    const bool hasAudio = !info.audioFormat.empty() && info.audioBlocks > 0;

    // 重封装：音视频一律 copy，不做解码/重编码。
    const auto buildArgs = [&](bool withAudio) {
        std::vector<std::string> args = {"-y", "-hide_banner", "-loglevel", "error",
                                         "-f", info.videoFormat};
        if (!videoRate.empty()) {
            args.push_back("-r");
            args.push_back(videoRate);
        }
        args.push_back("-i");
        args.push_back(videoTemp);
        if (withAudio) {
            args.push_back("-f");
            args.push_back(info.audioFormat);
            args.push_back("-ar");
            args.push_back(std::to_string(info.sampleRate));
            args.push_back("-ac");
            args.push_back(std::to_string(info.audioChannels));
            args.push_back("-i");
            args.push_back(audioTemp);
        }
        args.push_back("-c");
        args.push_back("copy");
        args.push_back("-f");
        args.push_back("matroska");
        args.push_back(outputPath);
        return args;
    };

    std::string ffmpegError;
    bool ok = false;
    if (hasAudio) {
        ok = runFfmpeg(ffmpegPath, buildArgs(true), ffmpegError);
        if (!ok) {
            // 音频封装失败时退化为纯视频，至少保证能看。
            ok = runFfmpeg(ffmpegPath, buildArgs(false), ffmpegError);
            if (ok) {
                info.audioFormat.clear();
            }
        }
    } else {
        ok = runFfmpeg(ffmpegPath, buildArgs(false), ffmpegError);
    }
    cleanup();

    if (!ok) {
        ::remove(outputPath.c_str());
        std::string message = "重封装失败";
        if (!ffmpegError.empty()) {
            message += "：" + ffmpegError;
        }
        return fail(message);
    }

    info.valid = true;
    if (infoOut != nullptr) {
        *infoOut = info;
    }
    if (errorOut != nullptr) {
        errorOut->clear();
    }
    return true;
}

}  // namespace xc::dav

// 手工验证工具：解封装大华 .dav 并重封装为 Matroska，用于样本取证。
// 不参与构建，编译方式见 docs/qa/QA-REPORT-KYLIN-V0.4.0-DAV.md。
//
//   g++ -std=c++17 -I include tools/manual/dav_remux_probe.cpp \
//       src/dav/DavRemuxer.cpp -o /tmp/dav_probe
//   /tmp/dav_probe <input.dav> <ffmpeg> [output.mkv]

#include <iostream>
#include <string>

#include "xinchuang/dav/DavRemuxer.hpp"

int main(int argc, char** argv) {
    if (argc < 3) {
        std::cout << "usage: dav_probe <input.dav> <ffmpeg> [output.mkv]\n";
        return 2;
    }
    const std::string source = argv[1];
    const std::string ffmpeg = argv[2];
    const std::string output = argc > 3 ? argv[3] : "/tmp/dav_remux_out.mkv";

    std::cout << "isDahuaDav=" << xc::dav::isDahuaDav(source) << "\n";

    xc::dav::DavStreamInfo info;
    std::string error;
    const bool ok =
        xc::dav::remuxToMatroska(source, ffmpeg, output, &info, &error);
    std::cout << "ok=" << ok << " error=" << error << "\n";
    std::cout << "video=" << info.videoFormat << " " << info.width << "x"
              << info.height << " fps=" << info.frameRate
              << " frames=" << info.videoFrames << "\n";
    std::cout << "audio=" << info.audioFormat << " ch=" << info.audioChannels
              << " sr=" << info.sampleRate << " blocks=" << info.audioBlocks
              << "\n";
    std::cout << "duration=" << info.durationSec << "s output=" << output << "\n";
    return ok ? 0 : 1;
}

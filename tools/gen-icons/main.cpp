// 桌面图标再生成工具（不随包、不参与默认构建）。
//
// 本机没有 rsvg-convert / inkscape / cairosvg，交付 Qt 也没有 QtSvg，
// 因此唯一可用的 SVG 光栅化器就是 Qt 自己：这里直接调 xc::brand::paintLogo
// 把同一份矢量定义画成 8 个尺寸的 PNG，由工程师跑一次后提交进仓库。
//
// 用法：hqvplayer-icon-gen <输出目录>
#include <QCoreApplication>
#include <QDir>
#include <QGuiApplication>
#include <QImage>
#include <QPainter>
#include <QString>
#include <QStringList>

#include <cstdio>

#include "xinchuang/brand/LogoArt.hpp"

int main(int argc, char* argv[]) {
    QGuiApplication application(argc, argv);
    QCoreApplication::setApplicationName(QStringLiteral("hqvplayer-icon-gen"));

    QString outputDir = QStringLiteral("resources/icons/app");
    const QStringList arguments = QCoreApplication::arguments();
    if (arguments.size() > 1) {
        outputDir = arguments.at(1);
    }
    if (!QDir().mkpath(outputDir)) {
        std::fprintf(stderr, "[icon-gen] 无法创建输出目录：%s\n",
                     outputDir.toLocal8Bit().constData());
        return 1;
    }

    const int sizes[] = {16, 24, 32, 48, 64, 128, 256, 512};
    int written = 0;
    for (int size : sizes) {
        QImage image(size, size, QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::transparent);
        {
            QPainter painter(&image);
            xc::brand::paintLogo(painter, QRectF(0.0, 0.0, size, size), true);
        }
        const QString path =
            outputDir + QStringLiteral("/hqvplayer-%1.png").arg(size);
        if (!image.save(path, "PNG")) {
            std::fprintf(stderr, "[icon-gen] 写入失败：%s\n",
                         path.toLocal8Bit().constData());
            return 1;
        }
        ++written;
        std::printf("[icon-gen] %s\n", path.toLocal8Bit().constData());
    }
    std::printf("[icon-gen] 完成：%d 张 PNG\n", written);
    return 0;
}

/*
 * xclick —— 自测用的鼠标注入小工具（只依赖 libX11 + libXtst）。
 *
 * 为什么需要它：麒麟 kare 兼容容器里没有 xdotool，而 UI 自测必须"真的点一下"
 * 控制栏按钮（例如 0.6.1 的停止键），才能证明信号槽真的接到了既有回调上。
 * XTest 扩展注入的是真实输入事件（不是 XSendEvent 的合成标志），
 * Qt xcb 平台插件与窗口管理器都按真实鼠标对待，因此可用来手动复现点击。
 *
 * 编译（本机没有 libXtst-dev / X11 开发包，用工作副本里解包的头文件 +
 *       宿主的 libXtst.so.6 运行库直接链接）：
 *   gcc -O2 -Wall -Wextra -o /tmp/xclick tools/xclick.c \
 *       -I.local-deps/root/usr/include \
 *       .local-deps/root/usr/lib/x86_64-linux-gnu/libX11.so.6 \
 *       /usr/lib/x86_64-linux-gnu/libXtst.so.6
 *
 * 用法：
 *   xclick <x> <y>                     # 移动鼠标到 (x,y) 并点一下左键
 *   xclick move <x> <y>                # 只移动（用于 hover 态截图）
 *   xclick click <x> <y> [n]           # 点击 n 次（默认 1，用于双击）
 *   xclick drag <x1> <y1> <x2> <y2>    # 按住左键从 (x1,y1) 拖到 (x2,y2) 后松开
 *                                      # （缩放窗口 / 验证"按在按钮上拖不动窗口"）
 *
 * 退出码：0 成功；1 无 DISPLAY / 连不上；2 无 XTest 扩展；3 参数错误。
 */

#include <X11/Xlib.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

/* 目标机没有 libXtst-dev 头文件，这里按 XTest.h 的公开签名自行声明。 */
extern Bool XTestQueryExtension(Display *dpy, int *event_basep, int *error_basep,
                                int *majorp, int *minorp);
extern int XTestFakeMotionEvent(Display *dpy, int screen_number, int x, int y,
                                unsigned long delay);
extern int XTestFakeButtonEvent(Display *dpy, unsigned int button, Bool is_press,
                                unsigned long delay);

static void usage(void) {
    fprintf(stderr,
            "用法: xclick <x> <y> | xclick move <x> <y> | xclick click <x> <y> [次数] | "
            "xclick drag <x1> <y1> <x2> <y2>\n");
}

/* 按住左键从 (x1,y1) 拖到 (x2,y2)：分步发送 motion，让 Qt 收到连续的拖动事件
 * （一步到位的跳跃会被 ukui/FramelessWindow 判成"没移动"）。 */
static void drag_path(Display *dpy, int x1, int y1, int x2, int y2) {
    const int steps = 16;
    XTestFakeMotionEvent(dpy, -1, x1, y1, 0);
    XFlush(dpy);
    usleep(120 * 1000);
    XTestFakeButtonEvent(dpy, 1, True, 0);
    XFlush(dpy);
    usleep(80 * 1000);
    for (int i = 1; i <= steps; ++i) {
        const int x = x1 + (x2 - x1) * i / steps;
        const int y = y1 + (y2 - y1) * i / steps;
        XTestFakeMotionEvent(dpy, -1, x, y, 0);
        XFlush(dpy);
        usleep(25 * 1000);
    }
    usleep(80 * 1000);
    XTestFakeButtonEvent(dpy, 1, False, 0);
    XFlush(dpy);
}

int main(int argc, char **argv) {
    int argi = 1;
    int do_click = 1;
    int repeat = 1;

    if (argc >= 2 && strcmp(argv[1], "move") == 0) {
        do_click = 0;
        argi = 2;
    } else if (argc >= 2 && strcmp(argv[1], "click") == 0) {
        do_click = 1;
        argi = 2;
    } else if (argc >= 2 && strcmp(argv[1], "drag") == 0) {
        do_click = 2;  // 2 = 拖动模式
        argi = 2;
    }

    if (argc < argi + 2) {
        usage();
        return 3;
    }
    const int x = atoi(argv[argi]);
    const int y = atoi(argv[argi + 1]);
    int drag_x = 0;
    int drag_y = 0;
    if (do_click == 2) {
        if (argc < argi + 4) {
            usage();
            return 3;
        }
        drag_x = atoi(argv[argi + 2]);
        drag_y = atoi(argv[argi + 3]);
    } else if (argc >= argi + 3) {
        repeat = atoi(argv[argi + 2]);
        if (repeat < 1) {
            repeat = 1;
        }
    }

    Display *dpy = XOpenDisplay(NULL);
    if (dpy == NULL) {
        fprintf(stderr, "[xclick] 无法连接 X（DISPLAY=%s）\n",
                getenv("DISPLAY") != NULL ? getenv("DISPLAY") : "(空)");
        return 1;
    }

    int event_base = 0, error_base = 0, major = 0, minor = 0;
    if (!XTestQueryExtension(dpy, &event_base, &error_base, &major, &minor)) {
        fprintf(stderr, "[xclick] X 服务器无 XTest 扩展\n");
        XCloseDisplay(dpy);
        return 2;
    }

    if (do_click == 2) {
        drag_path(dpy, x, y, drag_x, drag_y);
        XSync(dpy, False);
        XCloseDisplay(dpy);
        printf("[xclick] drag (%d,%d) -> (%d,%d)\n", x, y, drag_x, drag_y);
        return 0;
    }

    XTestFakeMotionEvent(dpy, -1, x, y, 0);
    XFlush(dpy);
    /* 给 Qt 一点时间处理 motion（hover 态切换在事件循环里完成）。 */
    usleep(120 * 1000);

    if (do_click == 1) {
        for (int i = 0; i < repeat; ++i) {
            XTestFakeButtonEvent(dpy, 1, True, 0);
            XFlush(dpy);
            usleep(40 * 1000);
            XTestFakeButtonEvent(dpy, 1, False, 0);
            XFlush(dpy);
            if (i + 1 < repeat) {
                usleep(60 * 1000);
            }
        }
    }

    XSync(dpy, False);
    XCloseDisplay(dpy);
    printf("[xclick] %s (%d,%d)%s\n", do_click == 1 ? "click" : "move", x, y,
           do_click == 1 && repeat > 1 ? " ×多次" : "");
    return 0;
}

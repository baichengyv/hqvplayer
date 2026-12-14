/*
 * XDND 拖放注入器（0.5.2 拖放缺陷修复的取证工具，仅用于自测，不参与产品构建/打包）。
 *
 * 背景：本机没有 xdotool / xte，无法用真实鼠标制造拖放。本程序用纯 Xlib
 * 实现 XDND v5 的**拖放源**一侧：
 *   XdndEnter → XdndPosition → (可选截图) → XdndDrop → 处理 SelectionRequest
 *   （以 text/uri-list 交出文件 URI）→ 等待 XdndFinished。
 * 目标窗口按窗口标题里的关键字自动查找（默认 "HQvPlayer"）。
 *
 * 这样就能验证：X11 层面的拖放事件是否真的到达 HQvPlayer 主窗口（而不是只在
 * Qt 进程内 sendEvent），并可在"拖动经过"和"放下之后"各截一张图留证。
 *
 * 编译（X11 头文件/库来自本地依赖前缀）：
 *   gcc -O2 -o /tmp/xdnd-drop-inject tools/xdnd-drop-inject.c \
 *       -I.local-deps/root/usr/include \
 *       -L.local-deps/root/usr/lib/x86_64-linux-gnu -lX11
 *
 * 用法：
 *   xdnd-drop-inject --file /tmp/a.mp4 [--file /tmp/b.dav]
 *                    [--title HQvPlayer] [--hover-shot /tmp/hover.png]
 *                    [--drop-shot /tmp/drop.png] [--settle 8]
 *
 * ⚠ 动作原子（action atom）的字段约定 —— 全协议只有 XdndEnter 用移位，别搞反：
 *   - XdndEnter.data.l[1] : 高字节 = 协议版本，即 (version << 24)；
 *                           低字节 bit0 = 类型多于 3 个，其余位保留。
 *                           **这是整套协议里唯一需要左移 24 位的地方。**
 *   - XdndPosition.data.l[4] : action，**未移位的原子本身**（如 XdndActionCopy）。
 *   - XdndStatus.data.l[4]   : action，**未移位**（目标接受的动作）。
 *   - XdndFinished.data.l[2] : action，**未移位**（目标实际执行的动作；
 *                              注意它在 l[2] 而不是 l[4]，l[3]/l[4] 保留）。
 *   曾经在 XdndPosition.data.l[4] 里误写 (XdndActionCopy << 24)，破坏了动作协商，
 *   会让严格校验的目标回 accept=0；务必直接写原子 id。
 */
#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#define XDND_VERSION 5

static Atom atom_xdnd_aware = 0;
static Atom atom_xdnd_enter = 0;
static Atom atom_xdnd_position = 0;
static Atom atom_xdnd_status = 0;
static Atom atom_xdnd_drop = 0;
static Atom atom_xdnd_finished = 0;
static Atom atom_xdnd_leave = 0;
static Atom atom_xdnd_selection = 0;
static Atom atom_selection_data = 0;
static Atom atom_text_uri_list = 0;
static Atom atom_xdnd_action_copy = 0;
static Atom atom_net_wm_name = 0;

/* 交给目标的数据（text/uri-list） */
static char* g_uri_list = NULL;
static size_t g_uri_list_len = 0;
static Window g_source_window = 0;
static int g_serve_selection = 0;

/* 取一个真实的服务器时间戳（CurrentTime 会让某些实现把事件当成过期而忽略）。 */
static Time server_time(Display* dpy, Window win) {
    Atom prop = XInternAtom(dpy, "HQVPLAYER_DND_TIME", False);
    XEvent event;
    XChangeProperty(dpy, win, prop, XA_STRING, 8, PropModeAppend,
                    (unsigned char*)"", 0);
    XWindowEvent(dpy, win, PropertyChangeMask, &event);
    return event.xproperty.time;
}

static void sleep_ms(int ms) {
    struct timespec ts;
    ts.tv_sec = ms / 1000;
    ts.tv_nsec = (long)(ms % 1000) * 1000000L;
    nanosleep(&ts, NULL);
}

/* 读取窗口标题（_NET_WM_NAME 优先，退回 WM_NAME），用于定位目标窗口。 */
static int window_matches(Display* dpy, Window win, const char* needle) {
    Atom type = None;
    int format = 0;
    unsigned long count = 0, after = 0;
    unsigned char* data = NULL;
    int matched = 0;

    if (XGetWindowProperty(dpy, win, atom_net_wm_name, 0, 256, False,
                           XA_STRING, &type, &format, &count, &after,
                           &data) == Success &&
        data != NULL) {
        if (count > 0 && strstr((char*)data, needle) != NULL) {
            matched = 1;
        }
        XFree(data);
        data = NULL;
        if (matched) {
            return 1;
        }
    }
    if (XFetchName(dpy, win, (char**)&data) && data != NULL) {
        if (strstr((char*)data, needle) != NULL) {
            matched = 1;
        }
        XFree(data);
    }
    return matched;
}

/* 递归查找第一个"标题匹配且声明了 XdndAware"的窗口。 */
static Window find_target(Display* dpy, Window root, const char* needle,
                          int depth) {
    if (depth > 6) {
        return 0;
    }
    Window root_ret = 0, parent_ret = 0, *children = NULL;
    unsigned int child_count = 0;
    if (!XQueryTree(dpy, root, &root_ret, &parent_ret, &children,
                    &child_count)) {
        return 0;
    }
    Window found = 0;
    for (unsigned int i = 0; i < child_count && found == 0; ++i) {
        Atom type = None;
        int format = 0;
        unsigned long count = 0, after = 0;
        unsigned char* data = NULL;
        int aware = 0;
        if (XGetWindowProperty(dpy, children[i], atom_xdnd_aware, 0, 1, False,
                               XA_ATOM, &type, &format, &count, &after,
                               &data) == Success) {
            aware = (data != NULL && count > 0);
            if (data != NULL) {
                XFree(data);
            }
        }
        if (aware && window_matches(dpy, children[i], needle)) {
            found = children[i];
        } else {
            found = find_target(dpy, children[i], needle, depth + 1);
        }
    }
    if (children != NULL) {
        XFree(children);
    }
    return found;
}

static void send_client_message(Display* dpy, Window target, Atom type,
                                long l0, long l1, long l2, long l3, long l4) {
    XEvent event;
    memset(&event, 0, sizeof(event));
    event.xclient.type = ClientMessage;
    event.xclient.display = dpy;
    event.xclient.window = target;
    event.xclient.message_type = type;
    event.xclient.format = 32;
    event.xclient.data.l[0] = l0;
    event.xclient.data.l[1] = l1;
    event.xclient.data.l[2] = l2;
    event.xclient.data.l[3] = l3;
    event.xclient.data.l[4] = l4;
    XSendEvent(dpy, target, False, NoEventMask, &event);
    XFlush(dpy);
}

/* 响应目标发来的 SelectionRequest：把 text/uri-list 写进它指定的属性。 */
static void serve_selection_request(Display* dpy, XSelectionRequestEvent* req) {
    XSelectionEvent notify;
    memset(&notify, 0, sizeof(notify));
    notify.type = SelectionNotify;
    notify.display = req->display;
    notify.requestor = req->requestor;
    notify.selection = req->selection;
    notify.target = req->target;
    notify.property = None;
    notify.time = req->time;

    Atom property = req->property == None ? atom_selection_data : req->property;
    if (req->target == atom_text_uri_list ||
        req->target == XA_STRING) {
        XChangeProperty(dpy, req->requestor, property, req->target, 8,
                        PropModeReplace, (unsigned char*)g_uri_list,
                        (int)g_uri_list_len);
        notify.property = property;
        g_serve_selection = 1;
        printf("[inject] 已交出 text/uri-list（%lu 字节）\n",
               (unsigned long)g_uri_list_len);
    } else if (req->target == XInternAtom(dpy, "TIMESTAMP", False)) {
        long stamp = (long)time(NULL);
        XChangeProperty(dpy, req->requestor, property, XA_INTEGER, 32,
                        PropModeReplace, (unsigned char*)&stamp, 1);
        notify.property = property;
    } else {
        printf("[inject] 拒绝未知 target（atom=%lu）\n", (unsigned long)req->target);
    }
    XSendEvent(dpy, req->requestor, False, NoEventMask, (XEvent*)&notify);
    XFlush(dpy);
}

/* 处理事件直到 predicate 满足或超时，返回 1 表示命中。 */
static int pump_until(Display* dpy, int want_status_accept, int want_finished,
                      int timeout_ms) {
    int elapsed = 0;
    int status_ok = !want_status_accept;
    int finished = !want_finished;
    while (elapsed < timeout_ms) {
        while (XPending(dpy) > 0) {
            XEvent event;
            XNextEvent(dpy, &event);
            if (event.type == SelectionRequest) {
                serve_selection_request(dpy, &event.xselectionrequest);
            } else if (event.type == ClientMessage) {
                if (event.xclient.message_type == atom_xdnd_status) {
                    int accept = (int)((event.xclient.data.l[1] & 1) != 0);
                    /* XdndStatus.data.l[4] = 目标接受的动作，未移位。 */
                    printf("[inject] 收到 XdndStatus accept=%d action=%ld\n",
                           accept, event.xclient.data.l[4]);
                    if (accept) {
                        status_ok = 1;
                    }
                } else if (event.xclient.message_type == atom_xdnd_finished) {
                    /* XdndFinished.data.l[2] = 目标实际执行的动作，未移位；
                     * data.l[1] bit0 = 是否接受，l[3]/l[4] 保留。 */
                    printf("[inject] 收到 XdndFinished（accepted=%d action=%ld）\n",
                           (int)((event.xclient.data.l[1] & 1) != 0),
                           event.xclient.data.l[2]);
                    finished = 1;
                }
            }
        }
        if (status_ok && finished) {
            return 1;
        }
        sleep_ms(20);
        elapsed += 20;
    }
    return 0;
}


/* 该窗口是否声明了 XdndAware。 */
static int has_xdnd_aware(Display* dpy, Window win) {
    Atom type = None;
    int format = 0;
    unsigned long n = 0, after = 0;
    unsigned char* data = NULL;
    int aware = 0;
    if (XGetWindowProperty(dpy, win, atom_xdnd_aware, 0, 1, False, XA_ATOM,
                           &type, &format, &n, &after, &data) == Success) {
        aware = (data != NULL && n > 0);
        if (data != NULL) {
            XFree(data);
        }
    }
    return aware;
}

/* 从 (root_x,root_y) 处向下钻取，返回最深的"可见且声明了 XdndAware"的窗口。
 * 真实拖放源就是这么选目标的：光标下的那个 X 窗口。 */
static Window deepest_aware_at(Display* dpy, Window win, Window root,
                               int root_x, int root_y, Window best) {
    XWindowAttributes attrs;
    if (!XGetWindowAttributes(dpy, win, &attrs)) {
        return best;
    }
    if (attrs.map_state != IsViewable) {
        return best;
    }
    Window child = 0;
    int local_x = 0, local_y = 0;
    if (!XTranslateCoordinates(dpy, root, win, root_x, root_y, &local_x,
                               &local_y, &child)) {
        return best;
    }
    if (local_x < 0 || local_y < 0 || local_x >= attrs.width ||
        local_y >= attrs.height) {
        return best;
    }
    if (has_xdnd_aware(dpy, win)) {
        best = win;
    }
    Window root_ret = 0, parent_ret = 0, *children = NULL;
    unsigned int n = 0;
    if (XQueryTree(dpy, win, &root_ret, &parent_ret, &children, &n)) {
        for (unsigned int i = 0; i < n; ++i) {
            best = deepest_aware_at(dpy, children[i], root, root_x, root_y, best);
        }
        if (children != NULL) {
            XFree(children);
        }
    }
    return best;
}

static int run_cmd(const char* cmd) {
    int rc = system(cmd);
    return rc == 0 ? 0 : -1;
}

/* 调试模式：把 root 下所有声明了 XdndAware 的窗口列出来，并对每个窗口做一次
 * Enter+Position 试探，打印目标返回的 accept 位。用于定位"哪个 X 窗口才是真正
 * 的拖放目标"（Qt 的 native child window 会抢走拖放）。 */
static void scan_targets(Display* dpy, Window root, const char* needle,
                         int depth_label) {
    (void)needle;
    (void)depth_label;
    Window root_ret = 0, parent_ret = 0, *children = NULL;
    unsigned int count = 0;
    if (!XQueryTree(dpy, root, &root_ret, &parent_ret, &children, &count)) {
        return;
    }
    for (unsigned int i = 0; i < count; ++i) {
        Atom type = None;
        int format = 0;
        unsigned long n = 0, after = 0;
        unsigned char* data = NULL;
        int aware = 0;
        if (XGetWindowProperty(dpy, children[i], atom_xdnd_aware, 0, 1, False,
                               XA_ATOM, &type, &format, &n, &after, &data) ==
            Success) {
            aware = (data != NULL && n > 0);
            if (data != NULL) {
                XFree(data);
            }
        }
        XWindowAttributes attrs;
        if (aware && XGetWindowAttributes(dpy, children[i], &attrs)) {
            char* name = NULL;
            XFetchName(dpy, children[i], &name);
            printf("[scan] 0x%lx x=%d y=%d w=%d h=%d map=%d title=%s",
                   (unsigned long)children[i], attrs.x, attrs.y, attrs.width,
                   attrs.height, attrs.map_state, name ? name : "(无)");
            if (name != NULL) {
                XFree(name);
            }
            /* 对该窗口做一次 Enter+Position 试探，看它是否愿意接收拖放。 */
            if (attrs.map_state == IsViewable) {
                int cx = attrs.width / 2, cy = attrs.height / 2;
                int rx = 0, ry = 0;
                Window probe_child = 0;
                XTranslateCoordinates(dpy, children[i], root,
                                      attrs.width / 2, attrs.height / 2, &rx,
                                      &ry, &probe_child);
                (void)cx;
                (void)cy;
                long l1 = (long)(XDND_VERSION << 24);
                long l2 = (long)(((rx & 0xFFFF) << 16) | (ry & 0xFFFF));
                send_client_message(dpy, children[i], atom_xdnd_enter,
                                    (long)g_source_window, l1,
                                    (long)atom_text_uri_list, 0, 0);
                send_client_message(dpy, children[i], atom_xdnd_position,
                                    (long)g_source_window, 0, l2,
                                    (long)server_time(dpy, g_source_window),
                                    /* action 未移位，直接放原子 id */
                                    (long)atom_xdnd_action_copy);
                int accepted = pump_until(dpy, 1, 0, 800);
                printf(" accept=%d\n", accepted);
                send_client_message(dpy, children[i], atom_xdnd_leave,
                                    (long)g_source_window, 0, 0, 0, 0);
            } else {
                printf(" accept=(未映射，跳过)\n");
            }
        }
        scan_targets(dpy, children[i], needle, depth_label + 1);
    }
    if (children != NULL) {
        XFree(children);
    }
}

int main(int argc, char** argv) {
    const char* files[32];
    int file_count = 0;
    const char* title = "HQvPlayer";
    const char* hover_shot = NULL;
    const char* drop_shot = NULL;
    int settle_ms = 8000;
    int scan_only = 0;
    int at_x = -1, at_y = -1;
    Window target_window = 0;

    for (int i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "--file") == 0 && i + 1 < argc) {
            if (file_count < 32) {
                files[file_count++] = argv[++i];
            }
        } else if (strcmp(argv[i], "--title") == 0 && i + 1 < argc) {
            title = argv[++i];
        } else if (strcmp(argv[i], "--hover-shot") == 0 && i + 1 < argc) {
            hover_shot = argv[++i];
        } else if (strcmp(argv[i], "--drop-shot") == 0 && i + 1 < argc) {
            drop_shot = argv[++i];
        } else if (strcmp(argv[i], "--at") == 0 && i + 1 < argc) {
            if (sscanf(argv[++i], "%d,%d", &at_x, &at_y) != 2) {
                fprintf(stderr, "--at 需要 x,y\n");
                return 2;
            }
        } else if (strcmp(argv[i], "--target") == 0 && i + 1 < argc) {
            /* 显式指定 XDND 目标窗口（十六进制，如 0x2400004）。
             * 桌面存在"全屏 + input shape 为空"的浮层时，按光标选目标会选到浮层
             * 上并被它 accept=0 吃掉，此时用本参数固定目标窗口。 */
            target_window = (Window)strtoul(argv[++i], NULL, 0);
            if (target_window == 0) {
                fprintf(stderr, "--target 需要非零窗口 ID\n");
                return 2;
            }
        } else if (strcmp(argv[i], "--scan") == 0) {
            scan_only = 1;
        } else if (strcmp(argv[i], "--settle") == 0 && i + 1 < argc) {
            settle_ms = atoi(argv[++i]) * 1000;
        } else {
            fprintf(stderr, "未知参数：%s\n", argv[i]);
            return 2;
        }
    }
    if (file_count == 0 && !scan_only) {
        fprintf(stderr, "至少需要一个 --file\n");
        return 2;
    }

    /* 组装 text/uri-list：每行一个 file:// URI（以 CRLF 结尾）。 */
    size_t cap = 0;
    for (int i = 0; i < file_count; ++i) {
        cap += strlen(files[i]) + 16;
    }
    if (cap == 0) {
        cap = 16;
    }
    g_uri_list = (char*)calloc(cap, 1);
    if (g_uri_list == NULL) {
        return 2;
    }
    for (int i = 0; i < file_count; ++i) {
        strcat(g_uri_list, "file://");
        strcat(g_uri_list, files[i]);
        strcat(g_uri_list, "\r\n");
    }
    g_uri_list_len = strlen(g_uri_list);

    Display* dpy = XOpenDisplay(NULL);
    if (dpy == NULL) {
        fprintf(stderr, "[inject] 无法连接 X 显示（DISPLAY=%s）\n",
                getenv("DISPLAY") != NULL ? getenv("DISPLAY") : "(空)");
        return 2;
    }
    Window root = DefaultRootWindow(dpy);
    atom_xdnd_aware = XInternAtom(dpy, "XdndAware", False);
    atom_xdnd_enter = XInternAtom(dpy, "XdndEnter", False);
    atom_xdnd_position = XInternAtom(dpy, "XdndPosition", False);
    atom_xdnd_status = XInternAtom(dpy, "XdndStatus", False);
    atom_xdnd_drop = XInternAtom(dpy, "XdndDrop", False);
    atom_xdnd_finished = XInternAtom(dpy, "XdndFinished", False);
    atom_xdnd_leave = XInternAtom(dpy, "XdndLeave", False);
    atom_xdnd_selection = XInternAtom(dpy, "XdndSelection", False);
    atom_selection_data = XInternAtom(dpy, "HQVPLAYER_DND_DATA", False);
    atom_text_uri_list = XInternAtom(dpy, "text/uri-list", False);
    atom_xdnd_action_copy = XInternAtom(dpy, "XdndActionCopy", False);
    atom_net_wm_name = XInternAtom(dpy, "_NET_WM_NAME", False);

    /* 拖放源窗口：XDND 要求源窗口是可见（viewable）的真实窗口 —— 未映射的窗口
     * 会被目标（Qt 的 QXcbDrag）判定为不可用而直接回 accept=0。这里在屏幕外
     * 映射一个 8x8 的小窗口，避免抢走鼠标焦点。
     * 必须在 --scan 之前建好：scan_targets() 也要发 XdndPosition，而其中的
     * 时间戳要靠本窗口的一次属性变更取得（否则 server_time 会拿 window=0 去
     * XChangeProperty，触发 BadWindow 直接退出）。 */
    g_source_window = XCreateSimpleWindow(dpy, root, -32, -32, 8, 8, 0, 0, 0);
    XSelectInput(dpy, g_source_window, PropertyChangeMask);
    XMapWindow(dpy, g_source_window);
    XSetSelectionOwner(dpy, atom_xdnd_selection, g_source_window, CurrentTime);
    XFlush(dpy);
    printf("[inject] 拖放源窗口 0x%lx 持有 XdndSelection\n",
           (unsigned long)g_source_window);

    if (scan_only) {
        printf("[scan] 枚举 root 下所有 XdndAware 窗口：\n");
        scan_targets(dpy, root, title, 0);
        XDestroyWindow(dpy, g_source_window);
        XCloseDisplay(dpy);
        return 0;
    }

    Window title_window = find_target(dpy, root, title, 0);
    if (title_window == 0) {
        fprintf(stderr, "[inject] 未找到标题包含「%s」且支持 XDND 的窗口\n", title);
        XCloseDisplay(dpy);
        return 1;
    }
    XWindowAttributes title_attrs;
    if (!XGetWindowAttributes(dpy, title_window, &title_attrs)) {
        fprintf(stderr, "[inject] 无法读取窗口属性\n");
        XCloseDisplay(dpy);
        return 1;
    }
    int drop_x = title_attrs.x + title_attrs.width / 2;
    int drop_y = title_attrs.y + title_attrs.height / 2;
    if (at_x >= 0 && at_y >= 0) {
        drop_x = at_x;
        drop_y = at_y;
    }
    /* 真实拖放源会把事件发给"光标下的那个 X 窗口"（Qt 平台主题会让每个控件
     * 各自拥有原生窗口）。这里先把指针挪到落点，再按落点选取目标窗口。 */
    XWarpPointer(dpy, None, root, 0, 0, 0, 0, drop_x, drop_y);
    XFlush(dpy);
    sleep_ms(200);
    /* 先取光标下 root 的直接子窗口（= 当前真正在最上面的那个顶层窗口），
     * 再向下钻取。这样即使存在多个同名实例也不会选错（按标题查找可能命中
     * 另一个实例的窗口）。 */
    Window under_pointer = 0;
    Window rr = 0, cr = 0;
    int wx = 0, wy = 0;
    unsigned int mask = 0;
    XQueryPointer(dpy, root, &rr, &cr, &wx, &wy, &wx, &wy, &mask);
    under_pointer = cr;
    Window target = 0;
    if (under_pointer != 0) {
        target = deepest_aware_at(dpy, under_pointer, root, drop_x, drop_y, 0);
    }
    if (target == 0) {
        target = deepest_aware_at(dpy, root, root, drop_x, drop_y, 0);
    }
    /* 0.6.1：桌面上若有覆盖全屏、input shape 为空（点得穿）的合成/浮层窗口，
     * XQueryPointer 会报它、但它对拖放回 accept=0，于是整次注入被它吃掉。
     * 用 --target 显式指定目标窗口即可绕过（仅自测用，不影响默认路径）。 */
    if (target_window != 0) {
        target = target_window;
    }
    if (target == 0) {
        target = title_window;
    }
    printf("[inject] 主窗口 0x%lx（标题关键字：%s），落点 root(%d,%d)，"
           "实际目标窗口 0x%lx\n",
           (unsigned long)title_window, title, drop_x, drop_y,
           (unsigned long)target);

    int root_x = drop_x;
    int root_y = drop_y;

    /* ---- XdndEnter：宣告版本 5 + 直接给出 text/uri-list 类型 ---- */
    /* 高字节是版本号（唯一需要 << 24 的字段），bit0=0 表示类型不超过 3 个。 */
    long enter_l1 = (long)(XDND_VERSION << 24);
    send_client_message(dpy, target, atom_xdnd_enter, (long)g_source_window,
                        enter_l1, (long)atom_text_uri_list, 0, 0);
    printf("[inject] 已发送 XdndEnter（version=%d, type=text/uri-list）\n",
           XDND_VERSION);
    pump_until(dpy, 0, 0, 1500); /* 等目标回 XdndStatus（不强制） */

    /* ---- XdndPosition：指到窗口中心 ---- */
    long pos_l2 = (long)(((root_x & 0xFFFF) << 16) | (root_y & 0xFFFF));
    /* data.l[4] 是 action，按规范放**未移位**的原子 id；
     * （左移 24 位是 XdndEnter.data.l[1] 存版本号的写法，不要套到这里。） */
    long pos_l4 = (long)atom_xdnd_action_copy;
    Time stamp = server_time(dpy, g_source_window);
    send_client_message(dpy, target, atom_xdnd_position, (long)g_source_window,
                        0, pos_l2, (long)stamp, pos_l4);
    printf("[inject] 已发送 XdndPosition（timestamp=%lu）\n",
           (unsigned long)stamp);
    int status_ok = pump_until(dpy, 1, 0, 2000);
    if (!status_ok) {
        /* 有些目标实现要收到第二次位置消息才开始探测落点。 */
        send_client_message(dpy, target, atom_xdnd_position,
                            (long)g_source_window, 0, pos_l2, (long)stamp,
                            pos_l4);
        printf("[inject] 已重发 XdndPosition\n");
        status_ok = pump_until(dpy, 1, 0, 3000);
    }
    printf("[inject] 位置阶段 accept=%d\n", status_ok);

    /* 拖动经过时截图（验证"松开以播放"提示层） */
    if (hover_shot != NULL) {
        char cmd[1024];
        snprintf(cmd, sizeof(cmd), "import -window root '%s' 2>/dev/null",
                 hover_shot);
        printf("[inject] 拖动经过截图 rc=%d → %s\n", run_cmd(cmd), hover_shot);
    }

    /* ---- XdndDrop ---- */
    send_client_message(dpy, target, atom_xdnd_drop, (long)g_source_window, 0,
                        (long)server_time(dpy, g_source_window), 0, 0);
    printf("[inject] 已发送 XdndDrop，等待目标回取数据…\n");
    pump_until(dpy, 0, 1, 5000);
    printf("[inject] 数据交出=%d\n", g_serve_selection);

    /* 等播放器打开文件并出画 */
    sleep_ms(settle_ms);

    if (drop_shot != NULL) {
        char cmd[1024];
        snprintf(cmd, sizeof(cmd), "import -window root '%s' 2>/dev/null",
                 drop_shot);
        printf("[inject] 放下后截图 rc=%d → %s\n", run_cmd(cmd), drop_shot);
    }

    send_client_message(dpy, target, atom_xdnd_leave, (long)g_source_window, 0,
                        0, 0, 0);
    XDestroyWindow(dpy, g_source_window);
    XCloseDisplay(dpy);
    printf("[inject] 完成\n");
    return g_serve_selection ? 0 : 1;
}

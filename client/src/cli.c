/* cli.c — 参数解析、控制台挂接、命令执行
 *
 * -mwindows 子系统下没有控制台。这里的两条规则：
 *   · 只有真的要输出（--help/--version/--status/--install-driver/--uninstall-driver
 *     /--connect --no-gui）才挂控制台；
 *   · 优先 AttachConsole(ATTACH_PARENT_PROCESS)（cmd / PowerShell 里跑就复用
 *     那个窗口，输出直接出现在当前终端），失败才 AllocConsole()。
 *   双击 exe（无任何参数）不调用 cli_ensure_console，因此永不闪黑窗。
 */
#include "cli.h"
#include "drvinst.h"
#include "drvpkg.h"
#include "drvbridge.h"      /* --install-driver / --uninstall-driver 转发给安装器 */
#include "devio.h"
#include "opusdec.h"
#include "singleinst.h"
#include "ui_draw.h"      /* --gain-table 复用产品的增益映射函数 */
#include <shellapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <math.h>

static int g_exit_code = CLI_EXIT_OK;
static int g_has_console;

/* cli_parse 失败时的具体原因（给用户看的，不是「参数错误」四个字） */
static const char *g_parse_err = "未知参数";

int cli_exit_code(void) { return g_exit_code; }

const char *cli_parse_error(void) { return g_parse_err ? g_parse_err : "未知参数"; }

void cli_set_defaults(CliArgs *a)
{
    memset(a, 0, sizeof(*a));
    a->port = 8125;
    a->media_port = 0;      /* 0 = 媒体端口由系统随机分配（默认行为） */
    a->rate = 48000;
    a->rate_idx = 2;
    a->buffer_ms = 120;
    a->gain = 100;
    a->feed_write = 1;      /* 默认 WriteFile（可按 got 背压记账），--feed ioctl 可切回 */
}

/* --------------------------------------------------------------- 帮助文本 */
const char *cli_help_text(void)
{
    return
    "MicLink " APP_VERSION " — 把 Android 手机麦克风变成 Windows 虚拟麦克风\n"
    "\n"
    "用法:\n"
    "  womic.exe [--host <IP|主机名>] [--port <1..65535>] [--media-port <1..65535>]\n"
    "            [--rate 48000|16000|8000] [--buffer 26|60|120] [--gain 0..200]\n"
    "            [--connect] [--no-gui] [--status]\n"
    "            [--install-driver] [--uninstall-driver] [--driver-pack <dir>]\n"
    "            [--theme dark|light] [--help] [--version]\n"
    "  womic.exe <IP> [port]                 # 位置参数简写（兼容旧用法）\n"
    "\n"
    "选项:\n"
    "  --transport wifi|direct|bluetooth|usb\n"
    "      wifi: 同一路由器或手机热点；hotspot 是 wifi 的兼容别名\n"
    "      direct: 无线直连（旧方向）等待手机发起连接，无需 --host\n"
    "  --host <IP>            手机在局域网里的地址；--connect 时必填\n"
    "  --port <n>             TCP 控制端口，默认 8125\n"
    "  --media-port <n>       UDP 媒体端口，默认由本机随机分配。\n"
    "                         跨网段/过防火墙时必须指定：手机端要把音频发到\n"
    "                         「本机 IP : 这个端口」，随机端口无法预先放行。\n"
    "                         取值 1..65535；0 与负数非法（要随机就不写本选项）。\n"
    "                         端口被占用时不回退，直接报错退出（详见退出码 2）\n"
    "  --rate 48000|16000|8000\n"
    "                         向手机请求的采样率，默认 48000。\n"
    "                         无论协商到多少，灌给驱动的一律是 48000（驱动不重采样）\n"
    "  --buffer 26|60|120     缓冲档位（毫秒），默认 120（更抗抖动；26/60 延迟略低）。\n"
    "                         接收端用平滑节奏灌驱动，网络突发先在本机缓冲里吸收，\n"
    "                         避免半帧截断和欠载破音；26 低延迟档驱动环容量按最小安全值\n"
    "                         4096B（约 43ms）设置，60 档 5760B、120 档 11520B\n"
    "  --feed write|ioctl     灌音方式，默认 write（WriteFile 按实际写入字节数背压）；\n"
    "                         ioctl 为兼容旧行为（驱动恒返回未实现，无法感知截断）\n"
    "  --gain 0..200          本地增益百分比，默认 100\n"
    "  --connect              启动后立刻连接（需要 --host）\n"
    "  --no-gui               配合 --connect：不显示窗口，跑完退出（脚本/CI 用）\n"
    "  --status               打印架构、驱动状态、INF 路径、版本、解码器来源后退出\n"
    "  --install-driver       安装/修复虚拟麦克风驱动：转发给同目录的\n"
    "                         womic-drvinst.exe（自动申请一次 UAC 提权）\n"
    "  --uninstall-driver     卸载虚拟麦克风驱动（同样转发给安装器）\n"
    "  --driver-pack <dir>    用指定目录里的驱动三件套代替内置包\n"
    "                         （需要 womic.inf / womic.sys / womic.cat，或 womic_1.* / womic_2.*）\n"
    "  --theme dark|light     界面主题（--dark / --light 同义）\n"
    "  --help                 显示本帮助\n"
    "  --version              显示版本\n"
    "\n"
    "退出码:\n"
    "  0  成功\n"
    "  1  参数错误（含 --media-port 取值非法：非数字 / 0 / 负数 / >65535）\n"
    "  2  连接失败（含 --media-port 指定的端口被占用，错误串里带 WSA 错误码）\n"
    "  3  驱动不可用（--status 检测到驱动未就绪时也返回 3）\n"
    "  4  驱动安装/卸载失败\n"
    "\n"
    "示例:\n"
    "  womic.exe --host 192.168.1.20 --connect\n"
    "  womic.exe --host 192.168.1.20 --rate 16000 --buffer 26 --gain 130 --connect\n"
    "  womic.exe --host 192.168.1.20 --media-port 5004 --connect   # 固定媒体端口\n"
    "  womic.exe --status\n"
    "  womic.exe --install-driver\n"
    "  womic.exe --driver-pack D:\\drivers\\womic2022 --install-driver\n"
    "  womic.exe --host 192.168.1.20 --connect --no-gui        # CI 冒烟\n"
    "\n"
    "驱动安装的分工：\n"
    "  驱动的安装/卸载不在本 exe 里 —— 它们由同目录的 womic-drvinst.exe 负责。\n"
    "  --install-driver / --uninstall-driver 只是转发：找到它、带上同样的参数\n"
    "  拉起来、把它的退出码带回来。找不到就明确提示，不会假装成功。\n"
    "  凡是用官方安装器装过驱动的机器，直接拿本 exe 就能用，不需要那个安装器。\n"
    "  安装器自身也可单独使用：womic-drvinst.exe /install | /uninstall | /status\n"
    "\n"
    "驱动归属:\n"
    "  womic.sys / womic.inf / womic.cat 版权归 " DRV_OWNER " 所有，\n"
    "  版本 " DRV_VERSION "，来源 " DRV_SOURCE_URL "。\n"
    "  客户端使用电脑上已安装的兼容虚拟麦克风驱动。\n"
    "  本应用不内嵌驱动；安装器是否含驱动取决于所使用的驱动包。\n"
    "\n"
    "被杀软误报时的处理:\n"
    "  1. 右键 womic.exe → 属性 → 勾选「解除锁定」（若有）\n"
    "  2. Windows 安全中心 → 病毒和威胁防护 → 管理设置 → 排除项 → 添加本文件\n"
    "  3. 仍被拦截可向微软提交误报申诉:\n"
    "     https://www.microsoft.com/en-us/wdsi/filesubmission\n"
    "  本程序不加壳、不自解压、不运行时下载、不写自启动、不建服务、不注入进程。\n";
}

static void out(const char *s) { fputs(s, stdout); fflush(stdout); }

void cli_print_help(void) { out(cli_help_text()); }

/* --------------------------------------------------------------- 控制台 */
void cli_ensure_console(int force_alloc)
{
    if (g_has_console) return;
    /* 已经有可用的标准输出就别折腾：控制台子系统、或从 cmd 启动时句柄已经继承
     * 过来了。再去 AttachConsole 反而可能把 freopen 弄失败（wine 下实测即如此）。 */
    {
        HANDLE h = GetStdHandle(STD_OUTPUT_HANDLE);
        if (h && h != INVALID_HANDLE_VALUE && GetFileType(h) != FILE_TYPE_UNKNOWN) {
            g_has_console = 1;
            SetConsoleOutputCP(CP_UTF8);
            return;
        }
    }
    if (AttachConsole(ATTACH_PARENT_PROCESS)) {
        g_has_console = 1;
    } else if (force_alloc) {
        if (AllocConsole()) g_has_console = 1;
    } else {
        return;
    }
    freopen("CONOUT$", "w", stdout);
    freopen("CONOUT$", "w", stderr);
    freopen("CONIN$", "r", stdin);
    SetConsoleOutputCP(CP_UTF8);       /* 让 cmd/PowerShell 直接显示 UTF-8 */
}

void cli_release_console(void)
{
    if (!g_has_console) return;
    fflush(stdout);
    FreeConsole();
    g_has_console = 0;
}

/* --------------------------------------------------------------- 解析 */
static int need_value(int argc, wchar_t **argv, int i)
{
    return (i + 1 < argc);
}

static int parse_int(const wchar_t *s, int *v)
{
    wchar_t *end = NULL;
    long n;
    if (!s || !*s) return 0;
    n = wcstol(s, &end, 10);
    if (end && *end) return 0;
    *v = (int)n;
    return 1;
}

/* R-31：--gain 对外仍按百分比（0..200，向后兼容旧脚本），内部一律 0.1 dB。
 * 100% = 0.0 dB，50% ≈ -6.0 dB，200% ≈ +6.0 dB；0% 落到 -60 dB（0.001 倍，
 * 不是静音 —— 静音只由静音开关表达）。 */
static int pct_to_db10(int pct)
{
    double db;
    if (pct <= 0) return -600;
    db = 20.0 * log10((double)pct / 100.0);
    if (db < -60.0) db = -60.0;
    if (db > 6.0) db = 6.0;
    return (int)(db * 10.0 + (db >= 0 ? 0.5 : -0.5));
}

/* 端口取值校验，GUI 与 CLI 共用（D-01）。详见 cli.h 的返回值约定。
 *
 * 为什么不直接 _wtoi：
 *   · _wtoi("abc") == 0、_wtoi("") == 0 —— 两者都拿不到「用户到底填了什么」，
 *     只能靠 cp<=0 猜，于是非法值被静默替换成默认端口；
 *   · _wtoi("8125abc") == 8125 —— 尾随垃圾被吞掉；
 *   · _wtoi("99999999999999999999") 溢出，返回值取决于 CRT 实现。
 * wcstol + endptr 能同时判「有没有吃到数字」「后面还有没有东西」，
 * errno==ERANGE 能把溢出单独抓出来。 */
int cli_parse_port(const wchar_t *s, int *out)
{
    const wchar_t *p = s;
    wchar_t *end = NULL;
    long n;

    if (!s || !out) return -1;
    while (*p == L' ' || *p == L'\t') p++;        /* 粘贴常带前后空白，容忍 */
    if (!*p) return 0;                            /* 空 = 未填，由调用方决定用默认值 */
    errno = 0;
    n = wcstol(p, &end, 10);
    if (end == p) return -1;                      /* 一个十进制数字都没吃到 */
    if (errno == ERANGE) return -1;               /* 溢出（20 位数字走这里） */
    while (*end == L' ' || *end == L'\t') end++;
    if (*end) return -1;                          /* 尾随垃圾：8125abc / 8125.5 / 8 1 2 5 */
    if (n < 1 || n > 65535) return -1;            /* 0 / 负数 / 超 16 位无符号范围 */
    *out = (int)n;
    return 1;
}

int cli_parse(CliArgs *a, int argc, wchar_t **argv)
{
    int i, pos = 0;
    a->argc = argc;
    a->argv = argv;
    for (i = 1; i < argc; i++) {
        const wchar_t *s = argv[i];
        if (s[0] != L'-' && s[0] != L'/') {
            if (pos == 0) {
                a->host_pos = s;
                pos = 1;
                if (!a->transport_set) { a->transport = 0; a->transport_set = 1; }
            }
            else if (pos == 1) {
                /* 位置参数简写 <host> <port>：同样走统一校验，
                 * 不再 parse_int 失败就静默 8125（D-01）。 */
                int v = 0, r = cli_parse_port(s, &v);
                if (r == 0) {
                    g_parse_err = "端口参数为空：请填 1..65535，或省略该参数使用默认 8125";
                    return 0;
                }
                if (r < 0) {
                    g_parse_err = "控制端口须为 1-65535 的整数（默认 8125）";
                    return 0;
                }
                a->port = v;
                pos = 2;
                if (!a->transport_set) { a->transport = 0; a->transport_set = 1; }
            }
            continue;
        }
        s += 1;                             /* 吃掉一个 '-'/'/' */
        if (*s == L'-') s += 1;

        if (!_wcsicmp(s, L"help") || !_wcsicmp(s, L"?")) { a->help = 1; continue; }
        if (!_wcsicmp(s, L"version")) { a->version = 1; continue; }
        if (!_wcsicmp(s, L"status")) { a->status = 1; continue; }
        if (!_wcsicmp(s, L"connect") || !_wcsicmp(s, L"auto")) { a->connect = 1; continue; }
        if (!_wcsicmp(s, L"no-gui") || !_wcsicmp(s, L"nogui")) { a->no_gui = 1; continue; }
        if (!_wcsicmp(s, L"install-driver") || !_wcsicmp(s, L"install")) { a->install = 1; continue; }
        if (!_wcsicmp(s, L"uninstall-driver") || !_wcsicmp(s, L"uninstall")) { a->uninstall = 1; continue; }
        if (!_wcsicmp(s, L"dark")) { a->dark = 1; a->light = 0; a->theme_set = 1; continue; }
        if (!_wcsicmp(s, L"light")) { a->light = 1; a->dark = 0; a->theme_set = 1; continue; }

        if (!_wcsicmp(s, L"transport")) {
            if (!need_value(argc, argv, i)) return 0;
            const wchar_t *t = argv[++i];
            if (!_wcsicmp(t,L"wifi")) a->transport=0;
            else if (!_wcsicmp(t,L"hotspot")) a->transport=0;
            else if (!_wcsicmp(t,L"direct")) a->transport=1;
            else if (!_wcsicmp(t,L"bluetooth")) a->transport=2;
            else if (!_wcsicmp(t,L"usb")) a->transport=3;
            else if (!_wcsicmp(t,L"tcp")) a->transport=4;
            else { g_parse_err="未知传输方式"; return 0; }
            a->transport_set = 1;
            continue;
        }
        if (!_wcsicmp(s, L"host")) {
            if (!need_value(argc, argv, i)) return 0;
            a->host_pos = argv[++i];
            if (!a->transport_set) { a->transport = 0; a->transport_set = 1; }
            continue;
        }
        if (!_wcsicmp(s, L"port")) {
            int v = 0, r;
            if (!need_value(argc, argv, i)) { g_parse_err = "--port 缺少取值"; return 0; }
            ++i;
            r = cli_parse_port(argv[i], &v);
            if (r == 0) { g_parse_err = "--port 取值为空：请填 1..65535（默认 8125）"; return 0; }
            if (r < 0) {
                g_parse_err = "--port 取值须为 1..65535（0/负数/非数字/超过 65535 均非法）";
                return 0;
            }
            a->port = v;
            continue;
        }
        if (!_wcsicmp(s, L"media-port") || !_wcsicmp(s, L"mediaport")) {
            int v;
            if (!need_value(argc, argv, i)) { g_parse_err = "--media-port 缺少取值"; return 0; }
            ++i;
            if (!parse_int(argv[i], &v)) {
                g_parse_err = "--media-port 需要十进制端口号（非数字）";
                return 0;
            }
            if (v < 1 || v > 65535) {
                g_parse_err = "--media-port 取值须在 1..65535（0/负数非法；要随机分配就不写本选项）";
                return 0;
            }
            a->media_port = v;
            continue;
        }
        if (!_wcsicmp(s, L"rate")) {
            int v;
            if (!need_value(argc, argv, i)) return 0;
            if (!parse_int(argv[++i], &v)) return 0;
            if (v == 48000) { a->rate = 48000; a->rate_idx = 2; }
            else if (v == 16000) { a->rate = 16000; a->rate_idx = 1; }
            else if (v == 8000) { a->rate = 8000; a->rate_idx = 0; }
            else return 0;
            continue;
        }
        if (!_wcsicmp(s, L"buffer")) {
            int v;
            if (!need_value(argc, argv, i)) return 0;
            if (!parse_int(argv[++i], &v)) return 0;
            if (v != 26 && v != 60 && v != 120) return 0;
            a->buffer_ms = v;
            continue;
        }
        if (!_wcsicmp(s, L"gain-table")) { a->gain_table = 1; continue; }
        /* R-47：--gain-ext 单独不做事（UI 开关才改变量程），只在 --gain-table
         * 前打开扩展量程，让回归表打印的是扩展轨道（上限 +14 dB / 501%）。 */
        if (!_wcsicmp(s, L"gain-ext"))    { a->gain_ext = 1; continue; }
        if (!_wcsicmp(s, L"gain")) {
            int v;
            if (!need_value(argc, argv, i)) return 0;
            if (!parse_int(argv[++i], &v)) return 0;
            if (v < 0 || v > 200) return 0;
            a->gain = v;
            continue;
        }
        if (!_wcsicmp(s, L"theme")) {
            if (!need_value(argc, argv, i)) return 0;
            ++i;
            if (!_wcsicmp(argv[i], L"dark")) { a->dark = 1; a->light = 0; a->theme_set = 1; }
            else if (!_wcsicmp(argv[i], L"light")) { a->light = 1; a->dark = 0; a->theme_set = 1; }
            else return 0;
            continue;
        }
        if (!_wcsicmp(s, L"driver-pack") || !_wcsicmp(s, L"driverpack")) {
            if (!need_value(argc, argv, i)) return 0;
            a->driver_pack = argv[++i];
            continue;
        }
        if (!_wcsicmp(s, L"feed")) {
            /* 灌音路径：write（默认，返回真实字节数可背压）/ ioctl（兼容，返回码不可信）。
             * 详见 src/devio.c 顶部注释。 */
            if (!need_value(argc, argv, i)) return 0;
            ++i;
            if (!_wcsicmp(argv[i], L"write")) a->feed_write = 1;
            else if (!_wcsicmp(argv[i], L"ioctl")) a->feed_write = 0;
            else return 0;
            continue;
        }
        g_parse_err = "未知参数";
        return 0;                            /* 未知参数 */
    }
    return 1;
}

/* --------------------------------------------------------------- 执行 */
static const char *state_name(DrvState s)
{
    switch (s) {
    case DRV_READY: return "已就绪";
    case DRV_NOT_INSTALLED: return "未安装";
    case DRV_NEED_REBOOT: return "需重启";
    default: return "未知";
    }
}

static int do_status(const CliArgs *a)
{
    DrvStatus st;
    char buf[512], tmp[256];
    int probe = 1;

    cli_ensure_console(1);
    if (a->driver_pack) drv_set_external_pack(a->driver_pack);
    drv_detect(&st, probe);

    out("MicLink " APP_VERSION "\n");
    _snprintf(buf, sizeof(buf), "  架构        : %ls (%ls)\n",
              drvpkg_arch_label(st.arch), drvpkg_arch_dir(st.arch));
    out(buf);
    _snprintf(buf, sizeof(buf), "  驱动状态    : %s\n", state_name(st.state));
    out(buf);
    WideCharToMultiByte(CP_UTF8, 0, st.inf_path, -1, tmp, sizeof(tmp), NULL, NULL);
    _snprintf(buf, sizeof(buf), "  INF 路径    : %s\n", tmp[0] ? tmp : "(无)");
    out(buf);
    WideCharToMultiByte(CP_UTF8, 0, st.version, -1, tmp, sizeof(tmp), NULL, NULL);
    _snprintf(buf, sizeof(buf), "  驱动版本    : %s\n", tmp[0] ? tmp : DRV_VERSION);
    out(buf);
    WideCharToMultiByte(CP_UTF8, 0, st.provider, -1, tmp, sizeof(tmp), NULL, NULL);
    _snprintf(buf, sizeof(buf), "  驱动提供者  : %s\n", tmp[0] ? tmp : "-");
    out(buf);
    _snprintf(buf, sizeof(buf), "  SYS 落盘    : %s\n", st.sys_on_disk ? "是" : "否");
    out(buf);
    _snprintf(buf, sizeof(buf), "  设备句柄    : %s\n", st.handle_ok ? "可打开" : "打不开");
    out(buf);
    _snprintf(buf, sizeof(buf), "  驱动包来源  : %s\n",
              a->driver_pack ? "外部 --driver-pack" : drvpkg_origin());
    out(buf);
    _snprintf(buf, sizeof(buf), "  Opus 解码器 : %s\n", opusdec_source());
    out(buf);
    out("  驱动归属    : " DRV_OWNER " / " DRV_VERSION " / " DRV_SOURCE_URL "\n");
    g_exit_code = (st.state == DRV_READY) ? CLI_EXIT_OK : CLI_EXIT_DEVUNAVA;
    return 1;
}

/* ---------------------------------------------------- 驱动操作：转发给安装器 */
/* 安装逻辑有且只有一份：在 womic-drvinst.exe 里（UI 的「安装/卸载驱动」按钮
 * 走的也是同一条路，见 main.c 的 start_driver_install）。这里只负责找到它、
 * 带上同样的参数拉起、把退出码翻译成帮助里那张退出码表的语义（0 成功 / 4 失败）。
 * 找不到就明确提示，绝不假装成功。 */
static int do_driver_op(const CliArgs *a)
{
    wchar_t inst[MAX_PATH];
    int code = -1;
    DrvOp op = a->install ? DRVOP_INSTALL : DRVOP_UNINSTALL;

    cli_ensure_console(1);

    if (!drvbridge_find(inst, MAX_PATH)) {
        out(a->install ? "无法安装驱动：" : "无法卸载驱动：");
        out(drvbridge_last_error());
        out("\n");
        out("  说明：驱动的安装/卸载已拆到独立的 womic-drvinst.exe（只有它携带第三方驱动包）。\n");
        out("  请把 womic-drvinst.exe 与本 exe 放在同一目录后重试；\n");
        out("  若本机已用官方安装器装过驱动，则无需任何安装操作，直接用本 exe 即可。\n");
        g_exit_code = CLI_EXIT_DEVINST;
        return 1;
    }

    out(a->install ? "正在调用 womic-drvinst.exe 安装驱动…\n"
                   : "正在调用 womic-drvinst.exe 卸载驱动…\n");
    if (!drvbridge_run(op, a->driver_pack, &code)) {
        out(a->install ? "驱动安装失败：" : "驱动卸载失败：");
        out(drvbridge_last_error());
        out("\n");
        g_exit_code = CLI_EXIT_DEVINST;
        return 1;
    }
    if (code == CLI_EXIT_OK) {
        out(a->install ? "驱动安装完成。\n" : "驱动卸载完成。\n");
        g_exit_code = CLI_EXIT_OK;
        return 1;
    }
    {
        char line[160];
        _snprintf(line, sizeof(line),
                  "%s详见上方安装器输出（退出码 %d）\n",
                  a->install ? "驱动安装失败：" : "驱动卸载失败：", code);
        out(line);
    }
    if (code == CLI_EXIT_DEVUNAVA)
        out("  驱动仍未就绪；可重试一次，或右键 womic-drvinst.exe → 以管理员身份运行。\n");
    g_exit_code = CLI_EXIT_DEVINST;
    return 1;
}

/* 返回 1 表示进程应退出（退出码见 cli_exit_code()），0 表示继续进 GUI */
int cli_run(CliArgs *a)
{
    if (a->help) {
        cli_ensure_console(1);
        cli_print_help();
        g_exit_code = CLI_EXIT_OK;
        return 1;
    }
    if (a->version) {
        char buf[128];
        cli_ensure_console(1);
        _snprintf(buf, sizeof(buf), APP_NAME " " APP_VERSION "  (%s)\n",
                  opusdec_source());
        out(buf);
        g_exit_code = CLI_EXIT_OK;
        return 1;
    }
    if (a->gain_table) {
        /* R-31 回归用：pos(0..1000) ↔ dB ↔ 倍率。钉住"单调 + -60 dB 不是 0"。
         * 打印的是**产品同一份**函数（ui_pos_to_db10 / ui_gain_pos / ui_gain_reading）。
         * R-47：--gain-ext 让本表打印**扩展量程**（上限 +14 dB / 501%），与常态
         * 表互为对照 —— 两张表的 pos=1000 分别是 199.5% 与 501.2%。 */
        int pos;
        char line[160];
        cli_ensure_console(1);
        g_ui.gain_ext = a->gain_ext;   /* 映射函数读这个标志，切量程 */
        out(a->gain_ext ? "pos\tdB\t倍率\t读数（扩展量程 0.1–501%）\n"
                        : "pos\tdB\t倍率\t读数（常态量程 0.1–200%）\n");
        for (pos = 0; pos <= 1000; pos += 50) {
            int db10 = ui_pos_to_db10(pos);
            double m = pow(10.0, db10 / 200.0);
            wchar_t rd[64];
            char u8[128];
            ui_gain_reading(rd, 64, db10);
            WideCharToMultiByte(CP_UTF8, 0, rd, -1, u8, sizeof(u8), NULL, NULL);
            _snprintf(line, sizeof(line), "%d\t%.1f\t%.4f\t%s\n",
                      pos, db10 / 10.0, m, u8);
            out(line);
        }
        {   /* 单调性 + 端点断言 */
            int prev = -10000, ok = 1, p2;
            for (p2 = 0; p2 <= 1000; p2++) {
                int d = ui_pos_to_db10(p2);
                if (d < prev) ok = 0;
                prev = d;
            }
            _snprintf(line, sizeof(line),
                      "CHECK monotonic=%s  db(pos=0)=%.1f  mul(pos=0)=%.4f  db(pos=1000)=%.1f\n",
                      ok ? "YES" : "NO", ui_pos_to_db10(0) / 10.0,
                      pow(10.0, ui_pos_to_db10(0) / 200.0),
                      ui_pos_to_db10(1000) / 10.0);
            out(line);
        }
        g_exit_code = CLI_EXIT_OK;
        return 1;
    }
    if (a->status) return do_status(a);
    if (a->install || a->uninstall) return do_driver_op(a);

    if (a->transport == 4 && !(a->connect && a->no_gui)) {
        /* 隐藏的 TCP 诊断传输只服务命令行回放测试，窗口程序绝不把它当 Wi-Fi。 */
        cli_ensure_console(1);
        out("--transport tcp 仅支持命令行诊断模式：请配合 --connect --no-gui 使用\n");
        g_exit_code = CLI_EXIT_PARAM;
        return 1;
    }
    if (a->connect && !a->host_pos && a->transport != 3 && a->transport != 1) {
        cli_ensure_console(1);
        out("--connect 需要 --host <IP>（或位置参数给出地址）\n");
        cli_print_help();
        g_exit_code = CLI_EXIT_PARAM;
        return 1;
    }
    if (a->connect && a->no_gui) {
        /* 无窗口冒烟模式：连上跑 5 秒后退出，便于 CI 判断链路是否通 */
        char host[128];
        EngineStats st;
        int i;
        cli_ensure_console(1);
        if (a->host_pos) WideCharToMultiByte(CP_UTF8, 0, a->host_pos, -1, host, sizeof(host), NULL, NULL);
        else strcpy(host, "auto");
        {
            /* 与窗口程序共用同一份启动单构造与校验；--feed write 也在这里生效。 */
            EngLaunch launch;
            char err[256] = { 0 };
            char line[128];
            if (!eng_launch_init(&launch, a->transport, host, a->port, a->media_port,
                                 a->rate, a->buffer_ms, pct_to_db10(a->gain),
                                 a->feed_write ? DEV_FEED_WRITE : DEV_FEED_IOCTL,
                                 err, sizeof(err))) {
                _snprintf(line, sizeof(line), "启动单构造失败：%s\n",
                          err[0] ? err : "(无)");
                line[sizeof(line) - 1] = 0;
                out(line);
                g_exit_code = CLI_EXIT_PARAM;
                return 1;
            }
            if (a->driver_pack) drv_set_external_pack(a->driver_pack);
            drv_detect(&g_ui.drv, 1);
            if (a->media_port > 0) {
                _snprintf(line, sizeof(line), "媒体端口固定为 UDP %d\n", a->media_port);
                out(line);
            }
            if (!eng_start(&launch, err, sizeof(err))) {
                char fail_line[384];
                _snprintf(fail_line, sizeof(fail_line), "引擎启动失败：%s\n",
                          err[0] ? err : "(无)");
                fail_line[sizeof(fail_line) - 1] = 0;
                out(fail_line);
                g_exit_code = CLI_EXIT_CONNECT;
                return 1;
            }
        }
        for (i = 0; i < 100; i++) {
            Sleep(100);
            eng_snapshot(&st);
            if (st.state == ST_ERROR) break;
            if (i == 20 && st.state != ST_STREAMING) break;   /* 2s 还没进推流就算失败 */
        }
        eng_snapshot(&st);
        if (st.state == ST_STREAMING) {
            char line[256];
            _snprintf(line, sizeof(line),
                      "OK  帧=%llu 字节=%llu 注入=%llu 电平=%.3f dB=%.1f "
                      "抖动=%dms 丢包=%.1f%%(跳号%u/%u) 手机音量=vol%d "
                      "解码=%s 设备=%s 媒体端口=%d(%s)\n",
                      (unsigned long long)st.frames, (unsigned long long)st.bytes,
                      (unsigned long long)st.injected, (double)st.level,
                      (double)st.db, st.jitter_ms,
                      st.expected ? (double)st.lost * 100.0 / (double)st.expected : 0.0,
                      st.lost, st.expected, st.vol,
                      st.opus_src, st.device_ok ? "就绪" : "未就绪",
                      st.media_port, st.media_fixed ? "固定" : "随机");
            out(line);
            g_exit_code = CLI_EXIT_OK;
        } else {
            char line[256];
            _snprintf(line, sizeof(line), "FAIL 状态=%d 错误=%s\n",
                      (int)st.state, st.last_error[0] ? st.last_error : "(无)");
            out(line);
            g_exit_code = CLI_EXIT_CONNECT;
        }
        eng_stop();
        return 1;
    }
    return 0;    /* 其余情况照常进 GUI */
}

void cli_apply_to_ui(const CliArgs *a)
{
    if (a->transport_set) g_ui.transport = a->transport;
    if (a->host_pos) SetWindowTextW(g_ui.edit_host, a->host_pos);
    if (a->transport_set && a->transport == 1) SetWindowTextW(g_ui.edit_host, L"");
    if (a->media_port > 0 && g_ui.edit_media) {
        wchar_t buf[16];
        _snwprintf(buf, 16, L"%d", a->media_port);
        buf[15] = 0;
        SetWindowTextW(g_ui.edit_media, buf);
    }
    if (a->rate_idx != 2 || a->rate != 48000) g_ui.seg_rate = (a->rate_idx == 2 ? 0 : a->rate_idx == 1 ? 1 : 2);
    if (a->buffer_ms == 26) g_ui.buf_idx = 0;
    else if (a->buffer_ms == 120) g_ui.buf_idx = 2;
    else g_ui.buf_idx = 1;
    if (a->gain != 100) g_ui.gain_db10 = pct_to_db10(a->gain);
}

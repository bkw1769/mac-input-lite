// gesturebtn.exe — mac-input-lite 의 Windows 판. Logi Options+ 없이 엄지 제스처 버튼 + 원 그리기 압축.
//
//   [제스처 버튼]  누르고 왼쪽/오른쪽 → 가상 데스크톱 전환 (Ctrl+Win+←/→)
//                 누르고 위로         → 작업 보기 (Win+Tab)
//                 누르고 아래로       → 바탕 화면 보기 (Win+D)
//                 그냥 클릭           → 작업 보기 (Win+Tab)
//   [원 그리기 압축] 탐색기에서 파일을 끌면서 원을 두 바퀴 그리면, 손에 든 파일이 zip 으로 바뀐다.
//
// 제스처 버튼: Logitech HID++ 2.0 의 REPROG_CONTROLS_V4(0x1B04) 로 CID 0x00C3 을 "diverted + rawXY" 로
// 돌려받는다(macOS 판과 같은 방식). Bluetooth 로 직접 연결된 장치의 HID++ 채널(usage page 0xFF43,
// usage 0x0202)을 연다.
//
// 원 그리기 압축: 마우스 저수준 훅으로 끌기 회전량을 잰다. 탐색기/바탕 화면의 파일 항목을 끌 때만
// 동작한다. 원을 인식하면 Esc 로 탐색기 끌기를 취소하고, 선택된 파일을 tar.exe 로 임시 폴더에 zip 으로
// 만든 뒤, 커서 밑 투명한 작은 창이 버튼을 넘겨받아(뗐다 누른 것처럼 보냄, 실제 버튼은 눌린 채) zip 끌기를
// 시작한다. 놓은 곳으로 zip 이 옮겨진다. 원본은 그대로.
//
// 설정 파일 (%LOCALAPPDATA%\GestureBtn\): swap-lr(좌우 반대), circlezip-off(원 그리기 끔), debug(상세 기록)
// 로그: %LOCALAPPDATA%\GestureBtn\GestureBtn.log
#define NOMINMAX
#define _CRT_SECURE_NO_WARNINGS
#define _USE_MATH_DEFINES
#include <windows.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <shlguid.h>
#include <exdisp.h>
#include <shlwapi.h>
#include <uiautomation.h>
#include <setupapi.h>
#include <hidsdi.h>
#include <dbt.h>
#include <wrl/client.h>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <iterator>
#include <string>
#include <vector>

#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "oleaut32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "shlwapi.lib")
#pragma comment(lib, "setupapi.lib")
#pragma comment(lib, "hid.lib")
#pragma comment(lib, "uuid.lib")

using Microsoft::WRL::ComPtr;

#define LOGITECH_VID 0x046d
#define CID_GESTURE 0x00c3
#define FEAT_REPROG_V4 0x1b04
#define SWID 0x0a
#define THRESHOLD 40          // 누르는 중 이 이동량을 넘으면 바로 실행 (센서 count)
#define SETTLE_MS 30.0        // 누른 직후 이 시간 동안 온 이동량은 무시
#define RELEASE_THRESHOLD 25  // 뗄 때 이만큼은 움직였으면 클릭이 아니라 그 방향 제스처
#define RECHECK_MS 60000      // 버튼 돌려받기 설정이 풀렸는지 확인하는 주기
#define SWITCH_GAP_MS 300.0   // 연달아 넘긴 데스크톱 전환 간격
#define MAX_QUEUED 1

#define TURNS 2.0             // 원 그리기: 이만큼 돌면 압축
#define WINDOW_MS 2000.0      // 이 시간 안에 돌아야 함
#define STEP_PX 8.0           // 이만큼 움직일 때마다 방향을 잰다
#define MIN_SIZE_PX 40.0      // 원의 크기가 이보다 작으면 무시

enum { WM_APP_GESTURE = WM_APP + 1, WM_APP_DEVGONE, WM_APP_CIRCLE, WM_APP_ZIPPED };
enum { T_TICK = 1, T_RECHECK, T_SWITCH, T_SCAN, T_OVERLAY };

static HWND g_hwnd, g_overlay;
static std::wstring g_app;
static FILE *g_log;
static CRITICAL_SECTION g_logcs;
static bool g_debug, g_swap_lr;

static double now_ms() { return (double)GetTickCount64(); }
static std::string utf8(const std::wstring &w) {
    if (w.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), NULL, 0, NULL, NULL);
    std::string s(n, 0);
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), &s[0], n, NULL, NULL);
    return s;
}
static void logf_(const char *fmt, ...) {
    if (!g_log) return;
    EnterCriticalSection(&g_logcs);
    SYSTEMTIME t; GetLocalTime(&t);
    fprintf(g_log, "%04d-%02d-%02d %02d:%02d:%02d ", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
    va_list ap; va_start(ap, fmt); vfprintf(g_log, fmt, ap); va_end(ap);
    fputc('\n', g_log); fflush(g_log);
    LeaveCriticalSection(&g_logcs);
}
static bool exists(const std::wstring &p) { return GetFileAttributesW(p.c_str()) != INVALID_FILE_ATTRIBUTES; }

// ---------- 키 보내기 ----------
static DWORD ext(WORD vk) {
    return (vk == VK_LEFT || vk == VK_RIGHT || vk == VK_UP || vk == VK_DOWN || vk == VK_LWIN) ? KEYEVENTF_EXTENDEDKEY : 0;
}
static void send_keys(std::initializer_list<WORD> vks) {
    INPUT in[16] = {}; int k = 0;
    for (WORD v : vks) { in[k].type = INPUT_KEYBOARD; in[k].ki.wVk = v; in[k].ki.dwFlags = ext(v); k++; }
    for (auto it = std::rbegin(vks); it != std::rend(vks); ++it) {
        in[k].type = INPUT_KEYBOARD; in[k].ki.wVk = *it; in[k].ki.dwFlags = ext(*it) | KEYEVENTF_KEYUP; k++;
    }
    SendInput(k, in, sizeof(INPUT));
}

// 연달아 넘긴 전환은 간격을 두고 순서대로 (대기는 MAX_QUEUED 개까지)
static double g_next_switch;
static int g_queued, g_queued_dir;
static void switch_desktop(int right) { send_keys({VK_CONTROL, VK_LWIN, (WORD)(right ? VK_RIGHT : VK_LEFT)}); }
static void post_switch(int right) {
    double now = now_ms();
    if (now >= g_next_switch) { switch_desktop(right); g_next_switch = now + SWITCH_GAP_MS; return; }
    if (g_queued >= MAX_QUEUED) return;
    g_queued++; g_queued_dir = right;
    SetTimer(g_hwnd, T_SWITCH, (UINT)(g_next_switch - now), NULL);
    g_next_switch += SWITCH_GAP_MS;
}
static void gesture(int dir) { // 0 click, 1 left, 2 right, 3 up, 4 down
    switch (dir) {
        case 1: post_switch(g_swap_lr ? 1 : 0); break;
        case 2: post_switch(g_swap_lr ? 0 : 1); break;
        case 4: send_keys({VK_LWIN, 'D'}); break;
        default: send_keys({VK_LWIN, VK_TAB}); break;
    }
}

// ---------- HID++ ----------
struct Dev {
    std::wstring path;
    HANDLE h = INVALID_HANDLE_VALUE, thread = NULL;
    USHORT in_len = 0, out_len = 0;
    char name[128] = "Logitech 장치";
    int idx = -1;              // REPROG_V4 feature index
    bool active = false;       // 제스처 버튼을 돌려받음
    bool pressed = false, fired = false;
    int nxy = 0;
    double t_press = 0, divert_at = 0;
    const char *why = "";
    long ax = 0, ay = 0;
    // 요청/응답
    CRITICAL_SECTION cs;
    HANDLE ev = NULL;
    bool waiting = false;
    uint8_t want = 0, resp[20] = {};
    int kind = 0;              // 1 응답, 2 오류, 3 끊김
};
static std::vector<Dev *> g_devs;
static std::vector<std::wstring> g_rejected;

static void on_report(Dev *d, const uint8_t *rep, DWORD len) {
    if (len < 8 || rep[0] != 0x11) return;
    EnterCriticalSection(&d->cs);
    if (d->waiting) {
        if (rep[2] == d->want && (rep[3] & 0x0f) == SWID) { memcpy(d->resp, rep, 20); d->kind = 1; d->waiting = false; SetEvent(d->ev); }
        else if (rep[2] == 0xff && rep[3] == d->want) { d->kind = 2; d->waiting = false; SetEvent(d->ev); }
    }
    LeaveCriticalSection(&d->cs);
    if (!d->active || rep[2] != d->idx || (rep[3] & 0x0f) != 0) return; // 우리 기능의 알림만
    int fn = rep[3] >> 4;
    if (fn == 0) { // diverted buttons
        bool down = false;
        for (int i = 4; i + 1 < 12; i += 2) if (((rep[i] << 8) | rep[i + 1]) == CID_GESTURE) down = true;
        if (down && !d->pressed) {
            d->pressed = true; d->fired = false; d->ax = d->ay = 0; d->nxy = 0; d->t_press = now_ms();
            if (g_debug) logf_("[debug] 누름");
        } else if (!down && d->pressed) {
            d->pressed = false;
            if (g_debug) logf_("[debug] 뗌 +%.0fms (이동 보고 %d개, x=%ld y=%ld)", now_ms() - d->t_press, d->nxy, d->ax, d->ay);
            if (!d->fired) {
                long adx = labs(d->ax), ady = labs(d->ay);
                int dir = (adx < RELEASE_THRESHOLD && ady < RELEASE_THRESHOLD) ? 0
                        : adx >= ady ? (d->ax < 0 ? 1 : 2) : (d->ay < 0 ? 3 : 4);
                PostMessageW(g_hwnd, WM_APP_GESTURE, dir, 0);
            }
        }
    } else if (fn == 1 && d->pressed && !d->fired) { // 누르는 동안의 이동량
        int16_t dx = (int16_t)((rep[4] << 8) | rep[5]), dy = (int16_t)((rep[6] << 8) | rep[7]);
        if (now_ms() - d->t_press < SETTLE_MS) return; // 누른 직후 밀림·직전 움직임은 버림
        d->nxy++;
        d->ax += dx; d->ay += dy;
        long adx = labs(d->ax), ady = labs(d->ay);
        if (adx >= THRESHOLD || ady >= THRESHOLD) {
            d->fired = true;
            PostMessageW(g_hwnd, WM_APP_GESTURE, adx >= ady ? (d->ax < 0 ? 1 : 2) : (d->ay < 0 ? 3 : 4), 0);
        }
    }
}

static DWORD WINAPI reader(LPVOID p) {
    Dev *d = (Dev *)p;
    OVERLAPPED ov = {}; ov.hEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    std::vector<uint8_t> buf(d->in_len > 20 ? d->in_len : 20);
    for (;;) {
        ResetEvent(ov.hEvent);
        DWORD n = 0;
        if (!ReadFile(d->h, buf.data(), (DWORD)buf.size(), NULL, &ov) && GetLastError() != ERROR_IO_PENDING) break;
        if (!GetOverlappedResult(d->h, &ov, &n, TRUE)) break;
        on_report(d, buf.data(), n);
    }
    CloseHandle(ov.hEvent);
    EnterCriticalSection(&d->cs);
    if (d->waiting) { d->kind = 3; d->waiting = false; SetEvent(d->ev); }
    LeaveCriticalSection(&d->cs);
    PostMessageW(g_hwnd, WM_APP_DEVGONE, 0, (LPARAM)d);
    return 0;
}

static bool write_report(Dev *d, const uint8_t *b) {
    std::vector<uint8_t> o(d->out_len > 20 ? d->out_len : 20, 0);
    memcpy(o.data(), b, 20);
    OVERLAPPED ov = {}; ov.hEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    DWORD n = 0;
    BOOL ok = WriteFile(d->h, o.data(), d->out_len ? d->out_len : 20, NULL, &ov);
    if (!ok && GetLastError() == ERROR_IO_PENDING) {
        if (WaitForSingleObject(ov.hEvent, 1000) == WAIT_OBJECT_0) ok = GetOverlappedResult(d->h, &ov, &n, FALSE);
        else { CancelIoEx(d->h, &ov); GetOverlappedResult(d->h, &ov, &n, TRUE); ok = FALSE; }
    }
    CloseHandle(ov.hEvent);
    return ok != FALSE;
}

static int req(Dev *d, uint8_t feat, uint8_t fn, const uint8_t *p, int n, uint8_t *out) {
    uint8_t b[20] = {0x11, 0xff, feat, (uint8_t)((fn << 4) | SWID)};
    if (n) memcpy(b + 4, p, n);
    for (int a = 0; a < 3; a++) {
        EnterCriticalSection(&d->cs);
        d->want = feat; d->kind = 0; d->waiting = true; ResetEvent(d->ev);
        LeaveCriticalSection(&d->cs);
        if (!write_report(d, b)) { d->waiting = false; return -1; }
        if (WaitForSingleObject(d->ev, 1500) == WAIT_OBJECT_0) {
            EnterCriticalSection(&d->cs);
            int k = d->kind;
            if (k == 1 && out) memcpy(out, d->resp, 20);
            LeaveCriticalSection(&d->cs);
            return k == 1 ? 0 : k == 2 ? -2 : -1;
        }
    }
    d->waiting = false;
    return -3;
}

static void divert(Dev *d, const char *why) {
    uint8_t o[20];
    if (d->idx < 0) {
        uint8_t fid[2] = {FEAT_REPROG_V4 >> 8, FEAT_REPROG_V4 & 0xff};
        if (req(d, 0, 0, fid, 2, o) || o[4] == 0) { logf_("%s: 버튼 재지정 기능 없음, 무시", d->name); return; }
        d->idx = o[4];
    }
    uint8_t p[5] = {CID_GESTURE >> 8, CID_GESTURE & 0xff, 0x33, 0, 0}; // divert|dvalid|rawXY|rvalid
    int r = req(d, (uint8_t)d->idx, 3, p, 5, o);
    if (r == 0) { d->active = true; logf_("%s: 제스처 버튼 돌려받기 성공 (%s)", d->name, why); }
    else if (r == -2) logf_("%s: 제스처 버튼 없음, 무시", d->name);
    else logf_("%s: 제스처 버튼 돌려받기 실패 %d (%s)", d->name, r, why);
}

static void recheck() {
    for (Dev *d : g_devs) {
        if (!d->active) continue;
        uint8_t o[20], p[2] = {CID_GESTURE >> 8, CID_GESTURE & 0xff};
        int r = req(d, (uint8_t)d->idx, 2, p, 2, o);
        if (g_debug) logf_("[debug] %s: 점검 r=%d flags=0x%02x", d->name, r, r == 0 ? o[6] : 0);
        if (r == 0 && (o[6] & 0x11) != 0x11) divert(d, "설정 풀림 감지");
    }
}

static bool known(const std::wstring &path) {
    for (Dev *d : g_devs) if (d->path == path) return true;
    for (auto &r : g_rejected) if (r == path) return true;
    return false;
}

// Logitech HID++ 채널(usage page 0xFF43, usage 0x0202)을 찾아 연다
static void scan() {
    GUID g; HidD_GetHidGuid(&g);
    HDEVINFO di = SetupDiGetClassDevsW(&g, NULL, NULL, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    if (di == INVALID_HANDLE_VALUE) return;
    SP_DEVICE_INTERFACE_DATA ifd = {sizeof ifd};
    for (DWORD i = 0; SetupDiEnumDeviceInterfaces(di, NULL, &g, i, &ifd); i++) {
        DWORD need = 0;
        SetupDiGetDeviceInterfaceDetailW(di, &ifd, NULL, 0, &need, NULL);
        if (!need) continue;
        std::vector<BYTE> buf(need);
        auto det = (SP_DEVICE_INTERFACE_DETAIL_DATA_W *)buf.data();
        det->cbSize = sizeof(*det);
        if (!SetupDiGetDeviceInterfaceDetailW(di, &ifd, det, need, NULL, NULL)) continue;
        std::wstring path = det->DevicePath;
        if (known(path)) continue;

        // 먼저 권한 없이 열어 종류만 확인 (키보드·마우스 본체는 시스템이 독점해서 읽기/쓰기로는 못 엶)
        HANDLE q = CreateFileW(path.c_str(), 0, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
        if (q == INVALID_HANDLE_VALUE) { g_rejected.push_back(path); continue; }
        HIDD_ATTRIBUTES a = {sizeof a};
        PHIDP_PREPARSED_DATA pp = NULL;
        HIDP_CAPS caps = {};
        bool ok = HidD_GetAttributes(q, &a) && a.VendorID == LOGITECH_VID && HidD_GetPreparsedData(q, &pp);
        if (ok) { ok = HidP_GetCaps(pp, &caps) == HIDP_STATUS_SUCCESS && caps.UsagePage == 0xff43 && caps.Usage == 0x0202; HidD_FreePreparsedData(pp); }
        wchar_t wname[128] = L"";
        if (ok) HidD_GetProductString(q, wname, sizeof wname);
        CloseHandle(q);
        if (!ok) { g_rejected.push_back(path); continue; }

        HANDLE h = CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                               OPEN_EXISTING, FILE_FLAG_OVERLAPPED, NULL);
        if (h == INVALID_HANDLE_VALUE) { logf_("Logitech HID++ 채널 열기 실패 (%lu)", GetLastError()); continue; }
        Dev *d = new Dev;
        d->path = path; d->h = h; d->in_len = caps.InputReportByteLength; d->out_len = caps.OutputReportByteLength;
        if (wname[0]) snprintf(d->name, sizeof d->name, "%s", utf8(wname).c_str());
        InitializeCriticalSection(&d->cs);
        d->ev = CreateEventW(NULL, TRUE, FALSE, NULL);
        d->divert_at = now_ms() + 1000; d->why = "연결";
        g_devs.push_back(d);
        d->thread = CreateThread(NULL, 0, reader, d, 0, NULL);
        logf_("%s: 연결됨", d->name);
    }
    SetupDiDestroyDeviceInfoList(di);
}

static void dev_gone(Dev *d) {
    for (size_t i = 0; i < g_devs.size(); i++) if (g_devs[i] == d) {
        logf_("%s: 연결 끊김", d->name);
        g_devs.erase(g_devs.begin() + i);
        CancelIoEx(d->h, NULL);
        WaitForSingleObject(d->thread, 2000);
        CloseHandle(d->thread); CloseHandle(d->h); CloseHandle(d->ev);
        DeleteCriticalSection(&d->cs);
        delete d;
        return;
    }
}

// ---------- 원 그리기 압축 ----------
struct Sample { double t, dth, x, y; };
static Sample g_s[512];
static int g_n;
static bool c_down, c_done, c_have_dir;
static double c_lx, c_ly, c_dir;
static POINT c_downpt;
static IUIAutomation *g_uia;
static bool g_busy, g_wait_down;
static std::wstring g_zip;
static ULONGLONG g_trigger_at;

static int primary_vk() { return GetSystemMetrics(SM_SWAPBUTTON) ? VK_RBUTTON : VK_LBUTTON; }
static bool button_held() { return (GetAsyncKeyState(primary_vk()) & 0x8000) != 0; }

static void c_move(double x, double y) {
    double dx = x - c_lx, dy = y - c_ly;
    if (std::hypot(dx, dy) < STEP_PX) return;
    double dir = std::atan2(dy, dx), dth = 0, t = now_ms();
    if (c_have_dir) { dth = dir - c_dir; while (dth > M_PI) dth -= 2 * M_PI; while (dth < -M_PI) dth += 2 * M_PI; }
    c_dir = dir; c_have_dir = true; c_lx = x; c_ly = y;
    int k = 0; while (k < g_n && t - g_s[k].t > WINDOW_MS) k++;
    if (k) { memmove(g_s, g_s + k, (g_n - k) * sizeof(Sample)); g_n -= k; }
    if (g_n == (int)(sizeof g_s / sizeof g_s[0])) { memmove(g_s, g_s + 1, (g_n - 1) * sizeof(Sample)); g_n--; }
    g_s[g_n++] = {t, dth, x, y};
    double sum = 0, x0 = x, x1 = x, y0 = y, y1 = y;
    for (int i = 0; i < g_n; i++) {
        sum += g_s[i].dth;
        x0 = fmin(x0, g_s[i].x); x1 = fmax(x1, g_s[i].x); y0 = fmin(y0, g_s[i].y); y1 = fmax(y1, g_s[i].y);
    }
    if (fabs(sum) < TURNS * 2 * M_PI || x1 - x0 < MIN_SIZE_PX || y1 - y0 < MIN_SIZE_PX) return;
    c_done = true; // 이번 끌기에서는 한 번만
    PostMessageW(g_hwnd, WM_APP_CIRCLE, (WPARAM)(INT_PTR)c_downpt.x, (LPARAM)(INT_PTR)c_downpt.y);
}

// 훅은 따로 둔 스레드에서 돈다 (압축·끌기 중에도 마우스가 버벅이지 않게)
static LRESULT CALLBACK mouse_ll(int code, WPARAM wp, LPARAM lp) {
    if (code == HC_ACTION) {
        auto m = (MSLLHOOKSTRUCT *)lp;
        if (!(m->flags & LLMHF_INJECTED)) {
            if (wp == WM_LBUTTONDOWN) { c_down = true; c_done = false; g_n = 0; c_have_dir = false; c_lx = m->pt.x; c_ly = m->pt.y; c_downpt = m->pt; }
            else if (wp == WM_LBUTTONUP) c_down = false;
            else if (wp == WM_MOUSEMOVE && c_down && !c_done) c_move(m->pt.x, m->pt.y);
        }
    }
    return CallNextHookEx(NULL, code, wp, lp);
}
static DWORD WINAPI hook_thread(LPVOID) {
    if (!SetWindowsHookExW(WH_MOUSE_LL, mouse_ll, GetModuleHandleW(NULL), 0)) { logf_("원 그리기 압축: 마우스 훅 실패"); return 0; }
    MSG msg;
    while (GetMessageW(&msg, NULL, 0, 0) > 0) {}
    return 0;
}

// 누른 곳이 탐색기의 파일 항목인지 (영역 선택·빈 곳 끌기는 무시)
static bool is_file_item(POINT pt) {
    if (!g_uia) return true;
    ComPtr<IUIAutomationElement> e;
    if (FAILED(g_uia->ElementFromPoint(pt, &e)) || !e) return false;
    ComPtr<IUIAutomationTreeWalker> w;
    g_uia->get_ControlViewWalker(&w);
    for (int i = 0; i < 4 && e && w; i++) {
        CONTROLTYPEID t = 0;
        e->get_CurrentControlType(&t);
        if (t == UIA_ListItemControlTypeId) return true;
        ComPtr<IUIAutomationElement> parent;
        w->GetParentElement(e.Get(), &parent);
        e = parent;
    }
    return false;
}

static ComPtr<IFolderView2> folder_view(IDispatch *disp) {
    ComPtr<IServiceProvider> sp; ComPtr<IShellBrowser> sb; ComPtr<IShellView> sv; ComPtr<IFolderView2> fv;
    if (!disp || FAILED(disp->QueryInterface(IID_PPV_ARGS(&sp)))) return fv;
    if (FAILED(sp->QueryService(SID_STopLevelBrowser, IID_PPV_ARGS(&sb)))) return fv;
    if (FAILED(sb->QueryActiveShellView(&sv))) return fv;
    sv.As(&fv);
    return fv;
}

// 탐색기 창(또는 바탕 화면)에서 지금 선택된 파일들
static std::vector<std::wstring> selection_for(HWND root, bool desktop) {
    std::vector<std::wstring> out;
    ComPtr<IShellWindows> sw;
    if (FAILED(CoCreateInstance(__uuidof(ShellWindows), NULL, CLSCTX_ALL, IID_PPV_ARGS(&sw)))) return out;
    ComPtr<IFolderView2> fv;
    if (desktop) {
        VARIANT loc; VariantInit(&loc); loc.vt = VT_I4; loc.lVal = CSIDL_DESKTOP;
        VARIANT empty; VariantInit(&empty);
        long h = 0; ComPtr<IDispatch> disp;
        if (sw->FindWindowSW(&loc, &empty, SWC_DESKTOP, &h, SWFO_NEEDDISPATCH, &disp) == S_OK) fv = folder_view(disp.Get());
    } else {
        long n = 0; sw->get_Count(&n);
        for (long i = 0; i < n && !fv; i++) {
            VARIANT v; VariantInit(&v); v.vt = VT_I4; v.lVal = i;
            ComPtr<IDispatch> disp;
            if (sw->Item(v, &disp) != S_OK || !disp) continue;
            ComPtr<IWebBrowserApp> wb;
            if (FAILED(disp.As(&wb))) continue;
            SHANDLE_PTR hw = 0;
            if (FAILED(wb->get_HWND(&hw)) || (HWND)hw != root) continue;
            auto cand = folder_view(disp.Get());
            ComPtr<IShellView> view; HWND vw = NULL;
            // Windows 11 탭: 같은 창의 여러 탭 중 보이는 탭
            if (cand && SUCCEEDED(cand.As(&view)) && SUCCEEDED(view->GetWindow(&vw)) && IsWindowVisible(vw)) fv = cand;
        }
    }
    if (!fv) return out;
    ComPtr<IShellItemArray> arr;
    if (FAILED(fv->GetSelection(FALSE, &arr)) || !arr) return out;
    DWORD c = 0; arr->GetCount(&c);
    for (DWORD i = 0; i < c; i++) {
        ComPtr<IShellItem> it; PWSTR p = NULL;
        if (SUCCEEDED(arr->GetItemAt(i, &it)) && SUCCEEDED(it->GetDisplayName(SIGDN_FILESYSPATH, &p))) { out.push_back(p); CoTaskMemFree(p); }
    }
    return out;
}

static std::wstring parent_of(const std::wstring &p) { size_t s = p.find_last_of(L'\\'); return s == std::wstring::npos ? L"" : p.substr(0, s); }
static std::wstring name_of(const std::wstring &p) { size_t s = p.find_last_of(L'\\'); return s == std::wstring::npos ? p : p.substr(s + 1); }

// 탐색기 "압축(zip) 폴더" 와 같은 이름: 파일은 확장자를 뺀 이름, 폴더는 이름 그대로
static std::wstring zip_name(const std::wstring &first) {
    std::wstring n = name_of(first);
    if (!(GetFileAttributesW(first.c_str()) & FILE_ATTRIBUTE_DIRECTORY)) { size_t dot = n.find_last_of(L'.'); if (dot != std::wstring::npos && dot > 0) n.resize(dot); }
    return n + L".zip";
}

// 지난 임시 zip 폴더 정리
static void clean_temp(const std::wstring &base) {
    WIN32_FIND_DATAW f;
    HANDLE h = FindFirstFileW((base + L"\\*").c_str(), &f);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        if (!wcscmp(f.cFileName, L".") || !wcscmp(f.cFileName, L"..")) continue;
        std::wstring dir = base + L"\\" + f.cFileName;
        std::wstring pat = dir + L"\\*";
        WIN32_FIND_DATAW g; HANDLE h2 = FindFirstFileW(pat.c_str(), &g);
        if (h2 != INVALID_HANDLE_VALUE) {
            do { if (g.cFileName[0] != L'.') DeleteFileW((dir + L"\\" + g.cFileName).c_str()); } while (FindNextFileW(h2, &g));
            FindClose(h2);
        }
        RemoveDirectoryW(dir.c_str());
    } while (FindNextFileW(h, &f));
    FindClose(h);
}

struct ZipJob { std::vector<std::wstring> files; std::wstring out; };
static DWORD WINAPI zip_thread(LPVOID p) {
    ZipJob *j = (ZipJob *)p;
    std::wstring dir = parent_of(j->files[0]);
    if (!dir.empty() && dir.back() == L':') dir += L"\\";
    if (!dir.empty() && dir.back() == L'\\') dir += L".";   // "C:\" 뒤의 \ 가 따옴표를 깨지 않게
    wchar_t sys[MAX_PATH]; GetSystemDirectoryW(sys, MAX_PATH);
    std::wstring cmd = L"\"" + std::wstring(sys) + L"\\tar.exe\" -a -c --options hdrcharset=UTF-8 -f \"" + j->out + L"\" -C \"" + dir + L"\"";
    for (auto &f : j->files) cmd += L" \"" + name_of(f) + L"\"";
    STARTUPINFOW si = {sizeof si}; PROCESS_INFORMATION pi = {};
    DWORD code = 1;
    if (CreateProcessW(NULL, &cmd[0], NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, NULL, &si, &pi)) {
        WaitForSingleObject(pi.hProcess, INFINITE);
        GetExitCodeProcess(pi.hProcess, &code);
        CloseHandle(pi.hProcess); CloseHandle(pi.hThread);
    }
    bool ok = code == 0 && exists(j->out);
    // 탐색기가 끌기 취소를 끝낼 시간을 최소한 둔다
    ULONGLONG el = GetTickCount64() - g_trigger_at;
    if (el < 200) Sleep((DWORD)(200 - el));
    PostMessageW(g_hwnd, WM_APP_ZIPPED, ok, 0);
    delete j;
    return 0;
}

static void hide_overlay() { ShowWindow(g_overlay, SW_HIDE); g_wait_down = false; g_busy = false; }
static void place_overlay() {
    POINT c; GetCursorPos(&c);
    SetWindowPos(g_overlay, HWND_TOPMOST, c.x - 12, c.y - 12, 24, 24, SWP_NOACTIVATE | SWP_SHOWWINDOW);
}

static void on_circle(POINT dp) {
    if (g_busy) return;
    HWND root = GetAncestor(WindowFromPoint(dp), GA_ROOT);
    wchar_t cls[64] = L""; GetClassNameW(root, cls, 64);
    bool desktop = !wcscmp(cls, L"Progman") || !wcscmp(cls, L"WorkerW");
    if (!desktop && wcscmp(cls, L"CabinetWClass")) { if (g_debug) logf_("[debug] 원 그리기: 탐색기가 아님 (%s)", utf8(cls).c_str()); return; }
    if (!is_file_item(dp)) { logf_("원 그리기 인식했지만 파일을 끌고 있지 않음, 무시"); return; }
    auto all = selection_for(root, desktop);
    std::vector<std::wstring> files;
    for (auto &f : all) if (parent_of(f) == parent_of(all[0])) files.push_back(f); // 같은 폴더의 것만 함께
    if (files.empty()) { logf_("원 그리기: 선택된 파일을 찾지 못함"); return; }

    g_busy = true; g_trigger_at = GetTickCount64();
    MessageBeep(MB_OK);
    place_overlay();                 // 이 창은 놓기 대상이 아니므로, 혹시 끌기가 여기 떨어져도 아무 일 없음
    send_keys({VK_ESCAPE});          // 탐색기 끌기 취소 (파일이 옮겨지지 않게)

    wchar_t tmp[MAX_PATH]; GetTempPathW(MAX_PATH, tmp);
    std::wstring base = std::wstring(tmp) + L"circlezip";
    CreateDirectoryW(base.c_str(), NULL);
    clean_temp(base);
    std::wstring dir = base + L"\\" + std::to_wstring(GetTickCount64());
    CreateDirectoryW(dir.c_str(), NULL);
    g_zip = dir + L"\\" + zip_name(files[0]);
    logf_("원 그리기 압축: %s%s", utf8(name_of(files[0])).c_str(), files.size() > 1 ? " 등 여러 개" : "");
    ZipJob *j = new ZipJob{files, g_zip};
    HANDLE t = CreateThread(NULL, 0, zip_thread, j, 0, NULL);
    if (t) CloseHandle(t); else { delete j; hide_overlay(); }
}

static void on_zipped(bool ok) {
    if (!ok) { MessageBeep(MB_ICONHAND); logf_("zip 만들기 실패"); hide_overlay(); return; }
    if (!button_held()) { logf_("zip 을 만드는 동안 버튼을 놓아서 취소"); hide_overlay(); return; }
    // 마우스 버튼의 "주인"은 처음 누른 탐색기다. 이 창 위에서 버튼을 새로 누른 것처럼 해서 넘겨받는다.
    place_overlay();
    INPUT in[2] = {};
    in[0].type = in[1].type = INPUT_MOUSE;
    in[0].mi.dwFlags = MOUSEEVENTF_LEFTUP;
    in[1].mi.dwFlags = MOUSEEVENTF_LEFTDOWN;
    g_wait_down = true;
    SendInput(2, in, sizeof(INPUT));
    SetTimer(g_hwnd, T_OVERLAY, 500, NULL);
}

struct DropSource : IDropSource {
    STDMETHODIMP QueryInterface(REFIID r, void **p) override {
        if (r == IID_IUnknown || r == IID_IDropSource) { *p = this; return S_OK; }
        *p = NULL; return E_NOINTERFACE;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return 2; }   // 스택 객체
    STDMETHODIMP_(ULONG) Release() override { return 1; }
    STDMETHODIMP QueryContinueDrag(BOOL esc, DWORD) override {
        if (esc) return DRAGDROP_S_CANCEL;
        return button_held() ? S_OK : DRAGDROP_S_DROP;      // 실제 버튼 상태로 판단
    }
    STDMETHODIMP GiveFeedback(DWORD) override { return DRAGDROP_S_USEDEFAULTCURSORS; }
};

static void start_zip_drag() {
    g_wait_down = false;
    KillTimer(g_hwnd, T_OVERLAY);
    ComPtr<IShellItem> it; ComPtr<IDataObject> dobj;
    if (FAILED(SHCreateItemFromParsingName(g_zip.c_str(), NULL, IID_PPV_ARGS(&it))) ||
        FAILED(it->BindToHandler(NULL, BHID_DataObject, IID_PPV_ARGS(&dobj)))) { logf_("zip 끌기 준비 실패"); hide_overlay(); return; }
    logf_("zip 으로 바꿔 들기: %s", utf8(name_of(g_zip)).c_str());
    DropSource src;
    DWORD eff = 0;
    HRESULT hr = SHDoDragDrop(g_overlay, dobj.Get(), &src, DROPEFFECT_COPY | DROPEFFECT_MOVE, &eff);
    logf_(hr == DRAGDROP_S_DROP ? "zip 놓음" : "zip 끌기 취소");
    hide_overlay();
}

static LRESULT CALLBACK overlay_proc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
    if (m == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
    if (m == WM_LBUTTONDOWN && g_wait_down) { start_zip_drag(); return 0; }
    return DefWindowProcW(h, m, wp, lp);
}

// ---------- 메인 창 (타이머·장치 변경·잠자기) ----------
static LRESULT CALLBACK main_proc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
    switch (m) {
    case WM_APP_GESTURE: gesture((int)wp); return 0;
    case WM_APP_DEVGONE: dev_gone((Dev *)lp); return 0;
    case WM_APP_CIRCLE: { POINT p = {(LONG)(INT_PTR)wp, (LONG)(INT_PTR)lp}; on_circle(p); return 0; }
    case WM_APP_ZIPPED: on_zipped(wp != 0); return 0;
    case WM_TIMER:
        if (wp == T_TICK) {
            double now = now_ms();
            for (size_t i = 0; i < g_devs.size(); i++) {
                Dev *d = g_devs[i];
                if (d->divert_at && now >= d->divert_at) { d->divert_at = 0; divert(d, d->why); }
            }
        } else if (wp == T_RECHECK) recheck();
        else if (wp == T_SWITCH) { KillTimer(h, T_SWITCH); g_queued--; switch_desktop(g_queued_dir); if (g_queued > 0) SetTimer(h, T_SWITCH, (UINT)SWITCH_GAP_MS, NULL); }
        else if (wp == T_SCAN) { KillTimer(h, T_SCAN); scan(); }
        else if (wp == T_OVERLAY) {
            KillTimer(h, T_OVERLAY);
            if (g_wait_down) { logf_("zip 창이 클릭을 못 받음 → 취소"); hide_overlay(); }
        }
        return 0;
    case WM_DEVICECHANGE:
        if (wp == DBT_DEVICEARRIVAL) SetTimer(h, T_SCAN, 1000, NULL);
        return TRUE;
    case WM_POWERBROADCAST:
        if (wp == PBT_APMRESUMEAUTOMATIC) {
            for (Dev *d : g_devs) { d->divert_at = now_ms() + 3000; d->why = "깨우기"; }
            SetTimer(h, T_SCAN, 3000, NULL);
        }
        return TRUE;
    }
    return DefWindowProcW(h, m, wp, lp);
}

int WINAPI wWinMain(HINSTANCE hi, HINSTANCE, PWSTR cmdline, int) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    CreateMutexW(NULL, TRUE, L"Local\\uptive.gesturebtn");
    if (GetLastError() == ERROR_ALREADY_EXISTS) return 0; // 이미 실행 중

    PWSTR la = NULL;
    SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, NULL, &la);
    g_app = std::wstring(la) + L"\\GestureBtn"; CoTaskMemFree(la);
    CreateDirectoryW(g_app.c_str(), NULL);
    std::wstring logp = g_app + L"\\GestureBtn.log";
    WIN32_FILE_ATTRIBUTE_DATA fa;
    bool big = GetFileAttributesExW(logp.c_str(), GetFileExInfoStandard, &fa) && fa.nFileSizeLow > 1024 * 1024;
    InitializeCriticalSection(&g_logcs);
    g_log = _wfopen(logp.c_str(), big ? L"wb" : L"ab");
    g_debug = exists(g_app + L"\\debug");
    g_swap_lr = exists(g_app + L"\\swap-lr") || (cmdline && wcsstr(cmdline, L"--swap-lr"));
    bool circlezip = !exists(g_app + L"\\circlezip-off");

    OleInitialize(NULL);
    WNDCLASSW wc = {}; wc.lpfnWndProc = main_proc; wc.hInstance = hi; wc.lpszClassName = L"GestureBtnMain";
    RegisterClassW(&wc);
    g_hwnd = CreateWindowExW(0, wc.lpszClassName, L"GestureBtn", WS_OVERLAPPED, 0, 0, 0, 0, NULL, NULL, hi, NULL);
    WNDCLASSW oc = {}; oc.lpfnWndProc = overlay_proc; oc.hInstance = hi; oc.lpszClassName = L"CircleZipOverlay";
    oc.hCursor = LoadCursor(NULL, IDC_ARROW); oc.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH);
    RegisterClassW(&oc);
    g_overlay = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, oc.lpszClassName, L"",
                                WS_POPUP, 0, 0, 24, 24, NULL, NULL, hi, NULL);
    SetLayeredWindowAttributes(g_overlay, 0, 1, LWA_ALPHA); // 거의 투명 (완전 투명이면 클릭이 통과함)

    DEV_BROADCAST_DEVICEINTERFACE_W f = {};
    f.dbcc_size = sizeof f; f.dbcc_devicetype = DBT_DEVTYP_DEVICEINTERFACE; HidD_GetHidGuid(&f.dbcc_classguid);
    RegisterDeviceNotificationW(g_hwnd, &f, DEVICE_NOTIFY_WINDOW_HANDLE);

    logf_("시작 (swap-lr=%d)", g_swap_lr ? 1 : 0);
    scan();
    SetTimer(g_hwnd, T_TICK, 250, NULL);
    SetTimer(g_hwnd, T_RECHECK, RECHECK_MS, NULL);
    if (circlezip) {
        CoCreateInstance(__uuidof(CUIAutomation), NULL, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&g_uia));
        HANDLE t = CreateThread(NULL, 0, hook_thread, NULL, 0, NULL);
        if (t) { CloseHandle(t); logf_("원 그리기 압축 켜짐"); }
    }

    MSG msg;
    while (GetMessageW(&msg, NULL, 0, 0) > 0) { TranslateMessage(&msg); DispatchMessageW(&msg); }
    return 0;
}

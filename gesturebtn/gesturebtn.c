// gesturebtn — Logi Options+ 대체: Logitech 마우스 엄지(제스처) 버튼만 처리하는 작은 상주 프로그램.
//
//   누르고 왼쪽/오른쪽 이동 → 데스크톱 전환 (Ctrl+←/→)
//   누르고 위로 이동       → Mission Control
//   누르고 아래로 이동     → 앱 Exposé
//   그냥 클릭              → Mission Control
//   (circlezip.m) 파일을 끌면서 원을 두 바퀴 → 손에 든 파일이 .zip 으로 바뀜
//
// 방식: Logitech HID++ 2.0 의 REPROG_CONTROLS_V4(0x1B04) 로 제스처 버튼(CID 0x00C3)을
// "diverted + rawXY" 로 돌려받는다 (Options+ 와 같은 방법). 버튼을 누르는 동안 커서는 멈추고
// 이동량이 이 프로그램으로 온다. Bluetooth 로 직접 연결된 Logitech 장치 중 제스처 버튼이
// 있는 것(MX Master 2S/3/3S 등)만 사용하고 나머지(키보드 등)는 무시한다.
//
// 필요한 권한: 입력 모니터링(장치 열기), 손쉬운 사용(Ctrl+화살표 키 보내기).
// 사용법: gesturebtn [--swap-lr]
#include <ApplicationServices/ApplicationServices.h>
#include <IOKit/hid/IOHIDManager.h>
#include <IOKit/hidsystem/IOHIDLib.h>
#include <IOKit/pwr_mgt/IOPMLib.h>
#include <IOKit/IOMessage.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

extern void CoreDockSendNotification(CFStringRef notification, void *unknown);

#define LOGITECH_VID 0x046d
#define CID_GESTURE 0x00c3
#define FEAT_REPROG_V4 0x1b04
#define SWID 0x0a
#define THRESHOLD 40       // 누르는 중 이 이동량을 넘으면 바로 실행 (센서 count)
#define SETTLE_MS 30.0       // 누른 직후 이 시간 동안 온 이동량은 무시 (누르기 전 움직임·누를 때 밀림)
#define RELEASE_THRESHOLD 25 // 뗄 때 이만큼은 움직였으면 클릭이 아니라 그 방향 제스처로 봄
#define RECHECK_SEC 60.0   // 버튼 돌려받기 설정이 풀렸는지 확인하는 주기
#define MAX_DEV 6

typedef struct {
    IOHIDDeviceRef dev;
    int idx;               // REPROG_V4 feature index (-1 = 모름)
    int active;            // 제스처 버튼을 돌려받은 장치
    int pressed, fired, nxy;
    double t_press, t_xy;
    long ax, ay;
    char name[64];
    uint8_t inbuf[64];
} Dev;

static Dev g_devs[MAX_DEV];
static uint8_t g_last[20];
static Dev *g_last_from;
static int g_got, g_swap_lr, g_debug;
int circlezip_start(void);
void circlezip_run(void);
static double now_ms(void) { return CFAbsoluteTimeGetCurrent() * 1000.0; }

void logf_(const char *fmt, ...) {
    char ts[32]; time_t t = time(NULL);
    strftime(ts, sizeof ts, "%Y-%m-%d %H:%M:%S", localtime(&t));
    fprintf(stderr, "%s ", ts);
    va_list ap; va_start(ap, fmt); vfprintf(stderr, fmt, ap); va_end(ap);
    fputc('\n', stderr);
}

// ---------- 동작 ----------
static void send_ctrl_arrow(int right) {
    CGKeyCode key = right ? 0x7C : 0x7B; // kVK_RightArrow / kVK_LeftArrow
    CGEventFlags fl = kCGEventFlagMaskControl | kCGEventFlagMaskSecondaryFn | kCGEventFlagMaskNumericPad;
    for (int down = 1; down >= 0; down--) {
        CGEventRef e = CGEventCreateKeyboardEvent(NULL, key, down);
        CGEventSetFlags(e, fl);
        CGEventPost(kCGHIDEventTap, e);
        CFRelease(e);
    }
}

// macOS 는 데스크톱 전환 애니메이션 중에 들어온 Ctrl+화살표를 버린다.
// 그래서 연달아 들어온 전환은 버리지 않고 SWITCH_GAP_MS 간격으로 줄 세워 보낸다.
// 너무 빨리 여러 번 넘기면 손을 멈춘 뒤에도 전환이 계속 이어지므로, 대기는 MAX_QUEUED 개까지만 둔다.
#define SWITCH_GAP_MS 800.0
#define MAX_QUEUED 1
static double g_next_switch_ms;
static int g_queued;
static void queued_switch(CFRunLoopTimerRef t, void *info) { (void)t; g_queued--; send_ctrl_arrow((int)(intptr_t)info); }
static void post_ctrl_arrow(int right) {
    double now = now_ms();
    if (now >= g_next_switch_ms) {
        send_ctrl_arrow(right);
        g_next_switch_ms = now + SWITCH_GAP_MS;
        return;
    }
    if (g_queued >= MAX_QUEUED) { if (g_debug) logf_("[debug] 대기 %d개 꽉 참, 버림", g_queued); return; }
    g_queued++;
    double at = g_next_switch_ms;
    g_next_switch_ms += SWITCH_GAP_MS;
    if (g_debug) logf_("[debug] 전환 대기 %.0fms", at - now);
    CFRunLoopTimerContext ctx = {0, (void *)(intptr_t)right, NULL, NULL, NULL};
    CFRunLoopTimerRef tm = CFRunLoopTimerCreate(NULL, at / 1000.0, 0, 0, 0, queued_switch, &ctx);
    CFRunLoopAddTimer(CFRunLoopGetMain(), tm, kCFRunLoopCommonModes);
    CFRelease(tm);
}
static void mission_control(void) { CoreDockSendNotification(CFSTR("com.apple.expose.awake"), NULL); }
static void app_expose(void)      { CoreDockSendNotification(CFSTR("com.apple.expose.front.awake"), NULL); }

static void gesture(int dir) { // 0 click, 1 left, 2 right, 3 up, 4 down
    switch (dir) {
        case 1: post_ctrl_arrow(g_swap_lr ? 1 : 0); break;
        case 2: post_ctrl_arrow(g_swap_lr ? 0 : 1); break;
        case 3: mission_control(); break;
        case 4: app_expose(); break;
        default: mission_control(); break;
    }
}

// ---------- HID++ ----------
static void on_report(void *ctx, IOReturn r, void *s, IOHIDReportType t, uint32_t id, uint8_t *rep, CFIndex len) {
    (void)r; (void)s; (void)t; (void)id;
    Dev *d = ctx;
    if (len < 8 || rep[0] != 0x11) return;
    memcpy(g_last, rep, 20); g_last_from = d; g_got = 1;
    if (g_debug && d->active && (rep[3] & 0x0f) == 0 && rep[2] != d->idx)
        logf_("[debug] %s: 다른 알림 feat=%d fn=%d %02x %02x %02x %02x", d->name, rep[2], rep[3] >> 4, rep[4], rep[5], rep[6], rep[7]);
    if (!d->active || rep[2] != d->idx || (rep[3] & 0x0f) != 0) return; // 우리 기능의 알림만
    int fn = rep[3] >> 4;
    if (fn == 0) { // diverted buttons: 눌린 CID 목록
        int down = 0;
        for (int i = 4; i + 1 < 12; i += 2) if (((rep[i] << 8) | rep[i + 1]) == CID_GESTURE) down = 1;
        if (down && !d->pressed) { d->pressed = 1; d->fired = 0; d->ax = d->ay = 0; d->nxy = 0; d->t_press = now_ms(); if (g_debug) logf_("[debug] 누름"); }
        else if (!down && d->pressed) {
            d->pressed = 0;
            if (g_debug) logf_("[debug] 뗌 +%.0fms (이동 보고 %d개, x=%ld y=%ld)", now_ms() - d->t_press, d->nxy, d->ax, d->ay);
            if (!d->fired) {
                long adx = labs(d->ax), ady = labs(d->ay);
                if (adx < RELEASE_THRESHOLD && ady < RELEASE_THRESHOLD) gesture(0);
                else if (adx >= ady) gesture(d->ax < 0 ? 1 : 2);
                else gesture(d->ay < 0 ? 3 : 4);
            }
        }
    } else if (fn == 1 && d->pressed && !d->fired) { // 누르는 동안의 이동량
        int16_t dx = (int16_t)((rep[4] << 8) | rep[5]), dy = (int16_t)((rep[6] << 8) | rep[7]);
        // 누른 직후 첫 보고에는 누르기 직전 커서를 움직이던 양과 엄지로 누를 때 밀린 양이 섞여 온다.
        // 이걸로 방향을 정하면 엉뚱한 쪽으로 가므로 SETTLE_MS 동안 들어온 이동량은 버린다.
        if (now_ms() - d->t_press < SETTLE_MS) {
            if (g_debug) logf_("[debug] 누른 직후 이동 버림 x=%d y=%d", dx, dy);
            return;
        }
        if (d->nxy++ == 0) { d->t_xy = now_ms(); if (g_debug) logf_("[debug] 첫 이동 보고 +%.0fms", d->t_xy - d->t_press); }
        d->ax += dx; d->ay += dy;
        long adx = labs(d->ax), ady = labs(d->ay);
        if (adx >= THRESHOLD || ady >= THRESHOLD) {
            d->fired = 1;
            if (g_debug) logf_("[debug] 실행 +%.0fms (보고 %d개, x=%ld y=%ld)", now_ms() - d->t_press, d->nxy, d->ax, d->ay);
            if (adx >= ady) gesture(d->ax < 0 ? 1 : 2);
            else gesture(d->ay < 0 ? 3 : 4);
        }
    }
}

static int req(Dev *d, uint8_t feat, uint8_t fn, const uint8_t *p, int n, uint8_t *out) {
    if (!d->dev) return -1;
    uint8_t b[20] = {0x11, 0xff, feat, (uint8_t)((fn << 4) | SWID)};
    if (n) memcpy(b + 4, p, n);
    for (int a = 0; a < 3; a++) {
        g_got = 0;
        if (IOHIDDeviceSetReport(d->dev, kIOHIDReportTypeOutput, 0x11, b, 20) != kIOReturnSuccess) return -1;
        for (int i = 0; i < 30; i++) {
            CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.05, true);
            if (!d->dev) return -1; // 기다리는 중에 끊김
            if (g_got && g_last_from == d) {
                if (g_last[2] == feat && (g_last[3] & 0x0f) == SWID) { if (out) memcpy(out, g_last, 20); return 0; }
                if (g_last[2] == 0xff && g_last[3] == feat) return -2; // HID++ 오류 응답
            }
            g_got = 0;
        }
    }
    return -3;
}

static void divert(Dev *d, const char *why) {
    uint8_t o[20];
    if (!d->dev) return;
    if (d->idx < 0) {
        uint8_t fid[2] = {FEAT_REPROG_V4 >> 8, FEAT_REPROG_V4 & 0xff};
        if (req(d, 0, 0, fid, 2, o) || o[4] == 0) { logf_("%s: 버튼 재지정 기능 없음, 무시", d->name); return; }
        d->idx = o[4];
    }
    // flags: divert|dvalid|rawXY|rvalid = 0x33
    uint8_t p[5] = {CID_GESTURE >> 8, CID_GESTURE & 0xff, 0x33, 0, 0};
    int r = req(d, (uint8_t)d->idx, 3, p, 5, o);
    if (r == 0) { d->active = 1; logf_("%s: 제스처 버튼 돌려받기 성공 (%s)", d->name, why); }
    else if (r == -2) logf_("%s: 제스처 버튼 없음, 무시", d->name);
    else logf_("%s: 제스처 버튼 돌려받기 실패 %d (%s)", d->name, r, why);
}

static void recheck(CFRunLoopTimerRef t, void *info) {
    (void)t; (void)info;
    for (int i = 0; i < MAX_DEV; i++) {
        Dev *d = &g_devs[i];
        if (!d->dev || !d->active) continue;
        uint8_t o[20], p[2] = {CID_GESTURE >> 8, CID_GESTURE & 0xff};
        int r = req(d, (uint8_t)d->idx, 2, p, 2, o);
        if (g_debug) logf_("[debug] %s: 점검 r=%d flags=0x%02x", d->name, r, r == 0 ? o[6] : 0);
        if (r == 0 && (o[6] & 0x11) != 0x11) divert(d, "설정 풀림 감지");
    }
}

typedef struct { Dev *d; const char *why; } Pending;
static void delayed_divert(CFRunLoopTimerRef t, void *info) {
    (void)t;
    Pending *pd = info;
    if (pd->d) divert(pd->d, pd->why);
    else for (int i = 0; i < MAX_DEV; i++) if (g_devs[i].dev) divert(&g_devs[i], pd->why);
    free(pd);
}
static void schedule_divert(Dev *d, const char *why, double delay) {
    Pending *pd = malloc(sizeof *pd); pd->d = d; pd->why = why;
    CFRunLoopTimerContext ctx = {0, pd, NULL, NULL, NULL};
    CFRunLoopTimerRef t = CFRunLoopTimerCreate(NULL, CFAbsoluteTimeGetCurrent() + delay, 0, 0, 0, delayed_divert, &ctx);
    CFRunLoopAddTimer(CFRunLoopGetMain(), t, kCFRunLoopDefaultMode);
    CFRelease(t);
}

static void on_attach(void *c, IOReturn r, void *s, IOHIDDeviceRef dev) {
    (void)c; (void)r; (void)s;
    Dev *d = NULL;
    for (int i = 0; i < MAX_DEV && !d; i++) if (!g_devs[i].dev) d = &g_devs[i];
    if (!d) return;
    memset(d, 0, sizeof *d);
    d->dev = dev; d->idx = -1;
    CFTypeRef p = IOHIDDeviceGetProperty(dev, CFSTR(kIOHIDProductKey));
    if (!p || CFGetTypeID(p) != CFStringGetTypeID() || !CFStringGetCString(p, d->name, sizeof d->name, kCFStringEncodingUTF8))
        strcpy(d->name, "Logitech 장치");
    IOHIDDeviceRegisterInputReportCallback(dev, d->inbuf, sizeof d->inbuf, on_report, d);
    logf_("%s: 연결됨", d->name);
    schedule_divert(d, "연결", 1.0);
}
static void on_remove(void *c, IOReturn r, void *s, IOHIDDeviceRef dev) {
    (void)c; (void)r; (void)s;
    for (int i = 0; i < MAX_DEV; i++) if (g_devs[i].dev == dev) {
        logf_("%s: 연결 끊김", g_devs[i].name);
        memset(&g_devs[i], 0, sizeof g_devs[i]);
    }
}

// 잠자기에서 깨면 다시 설정
static io_connect_t g_pm;
static void on_power(void *ref, io_service_t s, natural_t type, void *arg) {
    (void)ref; (void)s;
    if (type == kIOMessageCanSystemSleep || type == kIOMessageSystemWillSleep) IOAllowPowerChange(g_pm, (long)arg);
    else if (type == kIOMessageSystemHasPoweredOn) schedule_divert(NULL, "깨우기", 3.0);
}

static CFNumberRef num(int v) { return CFNumberCreate(NULL, kCFNumberIntType, &v); }

int main(int argc, char **argv) {
    for (int i = 1; i < argc; i++) if (!strcmp(argv[i], "--swap-lr")) g_swap_lr = 1;
    { char p[1024]; snprintf(p, sizeof p, "%s/Library/Application Support/GestureBtn/debug", getenv("HOME")); g_debug = access(p, F_OK) == 0; }
    setvbuf(stderr, NULL, _IOLBF, 0);

    if (IOHIDCheckAccess(kIOHIDRequestTypeListenEvent) != kIOHIDAccessTypeGranted) {
        logf_("입력 모니터링 권한 요청");
        IOHIDRequestAccess(kIOHIDRequestTypeListenEvent);
    }
    if (!CGPreflightPostEventAccess()) { logf_("손쉬운 사용 권한 요청"); CGRequestPostEventAccess(); }

    // Logitech 장치의 HID++ 채널 (vendor usage page 0xFF43, usage 0x0202)
    IOHIDManagerRef m = IOHIDManagerCreate(NULL, 0);
    const void *k[] = {CFSTR(kIOHIDVendorIDKey), CFSTR(kIOHIDDeviceUsagePageKey), CFSTR(kIOHIDDeviceUsageKey)};
    const void *v[] = {num(LOGITECH_VID), num(0xff43), num(0x0202)};
    CFDictionaryRef md = CFDictionaryCreate(NULL, k, v, 3, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    IOHIDManagerSetDeviceMatching(m, md);
    IOHIDManagerRegisterDeviceMatchingCallback(m, on_attach, NULL);
    IOHIDManagerRegisterDeviceRemovalCallback(m, on_remove, NULL);
    IOHIDManagerScheduleWithRunLoop(m, CFRunLoopGetMain(), kCFRunLoopDefaultMode);
    IOReturn r = IOHIDManagerOpen(m, kIOHIDOptionsTypeNone);
    if (r != kIOReturnSuccess) {
        logf_("HID 열기 실패 0x%x — 입력 모니터링 권한을 켜면 자동으로 다시 시작됩니다", r);
        return 1; // launchd 가 잠시 뒤 다시 실행
    }

    IONotificationPortRef port; io_object_t notifier;
    g_pm = IORegisterForSystemPower(NULL, &port, on_power, &notifier);
    if (g_pm) CFRunLoopAddSource(CFRunLoopGetMain(), IONotificationPortGetRunLoopSource(port), kCFRunLoopDefaultMode);

    CFRunLoopTimerRef t = CFRunLoopTimerCreate(NULL, CFAbsoluteTimeGetCurrent() + RECHECK_SEC, RECHECK_SEC, 0, 0, recheck, NULL);
    CFRunLoopAddTimer(CFRunLoopGetMain(), t, kCFRunLoopDefaultMode);

    logf_("시작 (swap-lr=%d)", g_swap_lr);
    { char p[1024]; snprintf(p, sizeof p, "%s/Library/Application Support/GestureBtn/circlezip-off", getenv("HOME"));
      if (access(p, F_OK) == 0 || !circlezip_start()) CFRunLoopRun(); else circlezip_run(); }
    return 0;
}

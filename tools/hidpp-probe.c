// HID++ 2.0 probe: find REPROG_CONTROLS_V4 on MX Master 3S (BLE) and list its controls (CIDs).
#include <IOKit/hid/IOHIDManager.h>
#include <stdio.h>
#include <string.h>

static IOHIDDeviceRef dev;
static uint8_t inbuf[64], last[20];
static int got;

static void cb(void *c, IOReturn r, void *s, IOHIDReportType t, uint32_t id, uint8_t *rep, CFIndex len) {
    (void)c; (void)r; (void)s; (void)t; (void)id;
    if (len >= 7 && rep[0] == 0x11) {
        memcpy(last, rep, 20);
        got = 1;
        if ((rep[3] & 0x0f) == 0) {
            printf("notif feat=%d fn=%d:", rep[2], rep[3] >> 4);
            for (int i = 4; i < 12; i++) printf(" %02x", rep[i]);
            printf("\n");
        }
    }
}

static int req(uint8_t feat, uint8_t fn, const uint8_t *p, int n, uint8_t *out) {
    uint8_t b[20] = {0x11, 0xff, feat, (uint8_t)((fn << 4) | 0x0a)};
    if (n) memcpy(b + 4, p, n);
    for (int a = 0; a < 3; a++) {
        got = 0;
        IOReturn r = IOHIDDeviceSetReport(dev, kIOHIDReportTypeOutput, 0x11, b, 20);
        if (r) { printf("setReport err 0x%x\n", r); return -1; }
        for (int i = 0; i < 40; i++) {
            CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.05, true);
            if (got && last[2] == feat && (last[3] & 0x0f) == 0x0a) { memcpy(out, last, 20); return 0; }
            if (got && last[2] == 0xff) { printf("hidpp error %02x\n", last[5]); return -2; }
            got = 0;
        }
    }
    return -3;
}

static CFNumberRef num(int v) { return CFNumberCreate(NULL, kCFNumberIntType, &v); }

int main(void) {
    IOHIDManagerRef m = IOHIDManagerCreate(NULL, 0);
    const void *k[] = {CFSTR(kIOHIDVendorIDKey), CFSTR(kIOHIDProductIDKey), CFSTR(kIOHIDDeviceUsagePageKey), CFSTR(kIOHIDDeviceUsageKey)};
    const void *v[] = {num(0x46d), num(0xb034), num(0xff43), num(0x0202)};
    CFDictionaryRef d = CFDictionaryCreate(NULL, k, v, 4, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    IOHIDManagerSetDeviceMatching(m, d);
    IOHIDManagerScheduleWithRunLoop(m, CFRunLoopGetCurrent(), kCFRunLoopDefaultMode);
    printf("manager open 0x%x\n", IOHIDManagerOpen(m, 0));
    CFSetRef s = IOHIDManagerCopyDevices(m);
    if (!s || !CFSetGetCount(s)) { printf("no device\n"); return 1; }
    CFSetGetValues(s, (const void **)&dev);
    printf("devices %ld\n", CFSetGetCount(s));
    IOHIDDeviceRegisterInputReportCallback(dev, inbuf, sizeof inbuf, cb, NULL);

    uint8_t o[20], fid[2] = {0x1b, 0x04};
    if (req(0, 0, fid, 2, o)) { printf("getFeature failed\n"); return 1; }
    int idx = o[4];
    printf("REPROG_V4 index=%d\n", idx);
    if (req(idx, 0, NULL, 0, o)) return 1;
    int cnt = o[4];
    printf("count=%d\n", cnt);
    for (int i = 0; i < cnt; i++) {
        uint8_t q = (uint8_t)i;
        if (req(idx, 1, &q, 1, o)) continue;
        printf("cid=0x%04x task=0x%04x flags=0x%02x pos=%d group=%d gmask=0x%02x flags2=0x%02x\n",
               (o[4] << 8) | o[5], (o[6] << 8) | o[7], o[8], o[9], o[10], o[11], o[12]);
    }
    return 0;
}

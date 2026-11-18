// keyswap — Karabiner 대체: 키보드 HID 서비스에 UserKeyMapping 을 걸고 바로 종료한다.
//   left_command  -> left_control
//   left_control  -> left_command
//   right_command -> f18
// launchd 가 로그인 시 / 키보드 연결 시 / 잠자기·깨우기 때 잠깐 실행한다(상주하지 않음).
// 사용법: keyswap [apply|clear|status]   (인자 없으면 launchd 모드 = apply 후 몇 초 뒤 종료)
#include <CoreFoundation/CoreFoundation.h>
#include <IOKit/hidsystem/IOHIDEventSystemClient.h>
#include <IOKit/hidsystem/IOHIDServiceClient.h>
#include <dispatch/dispatch.h>
#include <xpc/xpc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define K(u) (0x700000000ULL | (u))
static const unsigned long long MAP[][2] = {
    {K(0xE3), K(0xE0)}, // left_command  -> left_control
    {K(0xE0), K(0xE3)}, // left_control  -> left_command
    {K(0xE7), K(0x6D)}, // right_command -> f18
};

static CFArrayRef make_mapping(int clear) {
    CFMutableArrayRef arr = CFArrayCreateMutable(NULL, 0, &kCFTypeArrayCallBacks);
    if (clear) return arr;
    for (size_t i = 0; i < sizeof MAP / sizeof MAP[0]; i++) {
        CFNumberRef s = CFNumberCreate(NULL, kCFNumberLongLongType, &MAP[i][0]);
        CFNumberRef d = CFNumberCreate(NULL, kCFNumberLongLongType, &MAP[i][1]);
        const void *keys[] = {CFSTR("HIDKeyboardModifierMappingSrc"), CFSTR("HIDKeyboardModifierMappingDst")};
        const void *vals[] = {s, d};
        CFDictionaryRef e = CFDictionaryCreate(NULL, keys, vals, 2, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
        CFArrayAppendValue(arr, e);
        CFRelease(e); CFRelease(s); CFRelease(d);
    }
    return arr;
}

static void product_name(IOHIDServiceClientRef svc, char *buf, size_t n) {
    buf[0] = 0;
    CFTypeRef p = IOHIDServiceClientCopyProperty(svc, CFSTR("Product"));
    if (p && CFGetTypeID(p) == CFStringGetTypeID()) CFStringGetCString(p, buf, n, kCFStringEncodingUTF8);
    if (p) CFRelease(p);
}

// mode: 0 apply, 1 clear, 2 status. 적용한 키보드 수를 돌려준다.
static int run(int mode, int verbose) {
    IOHIDEventSystemClientRef c = IOHIDEventSystemClientCreateSimpleClient(kCFAllocatorDefault);
    if (!c) { fprintf(stderr, "keyswap: HID client 생성 실패\n"); return -1; }
    CFArrayRef svcs = IOHIDEventSystemClientCopyServices(c);
    CFArrayRef mapping = make_mapping(mode == 1);
    int count = 0;
    for (CFIndex i = 0; svcs && i < CFArrayGetCount(svcs); i++) {
        IOHIDServiceClientRef s = (IOHIDServiceClientRef)CFArrayGetValueAtIndex(svcs, i);
        if (!IOHIDServiceClientConformsTo(s, 1, 6)) continue;      // 키보드만
        char name[128]; product_name(s, name, sizeof name);
        if (strstr(name, "Karabiner")) continue;                     // Karabiner 가상 키보드는 건드리지 않음(이중 변환 방지)
        if (mode == 2) {
            CFTypeRef cur = IOHIDServiceClientCopyProperty(s, CFSTR("UserKeyMapping"));
            CFIndex n = (cur && CFGetTypeID(cur) == CFArrayGetTypeID()) ? CFArrayGetCount(cur) : 0;
            printf("%-40s 매핑 %ld개%s\n", name[0] ? name : "(이름 없음)", (long)n, n == 3 ? " ✓" : "");
            if (n == 3) count++;
            if (cur) CFRelease(cur);
            continue;
        }
        if (IOHIDServiceClientSetProperty(s, CFSTR("UserKeyMapping"), mapping)) count++;
        if (verbose) printf("%s: %s\n", mode ? "해제" : "적용", name[0] ? name : "(이름 없음)");
    }
    CFRelease(mapping);
    if (svcs) CFRelease(svcs);
    CFRelease(c);
    return count;
}

int main(int argc, char **argv) {
    const char *cmd = argc > 1 ? argv[1] : "launchd";
    if (!strcmp(cmd, "apply"))  return run(0, 1) < 0;
    if (!strcmp(cmd, "clear"))  return run(1, 1) < 0;
    if (!strcmp(cmd, "status")) return run(2, 0) < 0;
    if (strcmp(cmd, "launchd")) { fprintf(stderr, "usage: keyswap [apply|clear|status]\n"); return 2; }

    // launchd 모드: 이벤트를 받아 줘야 launchd 가 같은 이벤트로 계속 재실행하지 않는다.
    xpc_set_event_stream_handler("com.apple.iokit.matching", dispatch_get_main_queue(), ^(xpc_object_t e) { (void)e; run(0, 0); });
    xpc_set_event_stream_handler("com.apple.notifyd.matching", dispatch_get_main_queue(), ^(xpc_object_t e) { (void)e; run(0, 0); });
    run(0, 0);
    // 새로 연결된 키보드가 HID 이벤트 시스템에 늦게 올라오는 경우를 대비해 1초·3초 뒤 한 번 더.
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 1 * NSEC_PER_SEC), dispatch_get_main_queue(), ^{ run(0, 0); });
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 3 * NSEC_PER_SEC), dispatch_get_main_queue(), ^{ run(0, 0); exit(0); });
    dispatch_main();
}

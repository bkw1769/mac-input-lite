// circlezip — 파일을 끌면서 원을 두 바퀴 그리면, 손에 든 파일이 .zip 으로 바뀐다.
//
// 흐름:
//  1. 마우스 왼쪽 버튼 끌기 이벤트를 엿듣는다(listen-only 이벤트 탭, 입력 모니터링 권한).
//     이동 방향이 최근 WINDOW_MS 안에 TURNS 바퀴 넘게 돌면 원으로 본다.
//  2. 끄는 대상이 파일인지는 "끌기 클립보드"(drag pasteboard)로 확인한다. 이번 끌기 중에 새로 채워졌고
//     파일 주소가 있을 때만 동작하므로 영역 선택·창 이동·글자 끌기는 무시된다.
//  3. Esc 로 Finder 의 끌기를 취소하고, 커서 밑에 투명한 작은 창을 띄운 뒤 그 위에서 버튼을 뗐다 누른
//     것처럼 보낸다(실제 버튼은 눌린 채 → 이후 움직임이 이 창으로 온다).
//  4. 그 사이 임시 폴더에 zip 을 미리 만들어 두고(ditto/zip, Finder 의 "압축" 과 같은 형식), 그 창이 이 zip
//     파일을 들고 새 끌기를 시작한다 → 커서에 zip 이 붙어 따라온다. 진짜 파일을 끄는 것이라 Finder 가
//     바로 받아 준다(약속 파일 방식은 Finder 가 받을 준비를 하기 전에 놓으면 취소됐다).
//  5. 놓은 곳으로 zip 이 옮겨진다. 원본은 그대로. Esc 나 놓을 수 없는 곳이면 아무것도 남지 않는다.
#import <AppKit/AppKit.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>
#include <math.h>
#include <unistd.h>

void logf_(const char *fmt, ...);

#define TURNS 2.0          // 이만큼 돌면 바꿈
#define WINDOW_MS 2000.0   // 이 시간 안에 돌아야 함
#define STEP_PX 6.0        // 이만큼 움직일 때마다 방향을 잰다 (손떨림 무시)
#define MIN_SIZE_PX 30.0   // 원의 크기가 이보다 작으면 무시
#define MAX_FILES 64

typedef struct { double t, dth, x, y; } Sample;
static Sample g_s[512];
static int g_n, g_down, g_done, g_have_dir;
static double g_lx, g_ly, g_dir;
static PasteboardRef g_drag;
static CFMachPortRef g_tap;
static NSWindow *g_win;
static int g_started; // 이번 zip 끌기를 시작했는지

// ---------- 압축 ----------
static NSString *zip_name(NSArray<NSString *> *files) {
    return files.count == 1 ? [files[0].lastPathComponent stringByAppendingString:@".zip"] : @"Archive.zip";
}
static BOOL make_zip(NSArray<NSString *> *files, NSString *out) {
    NSTask *t = [NSTask new];
    if (files.count == 1) {
        t.executableURL = [NSURL fileURLWithPath:@"/usr/bin/ditto"];
        t.arguments = @[@"-c", @"-k", @"--sequesterRsrc", @"--keepParent", files[0], out];
    } else { // 같은 폴더 기준 상대 경로로 묶기 (Finder 의 Archive.zip 과 같게)
        t.executableURL = [NSURL fileURLWithPath:@"/usr/bin/zip"];
        t.currentDirectoryURL = [NSURL fileURLWithPath:files[0].stringByDeletingLastPathComponent];
        NSMutableArray *a = [@[@"-qry", out] mutableCopy];
        for (NSString *f in files) [a addObject:f.lastPathComponent];
        [a addObjectsFromArray:@[@"-x", @"*.DS_Store"]];
        t.arguments = a;
    }
    NSError *e = nil;
    if (![t launchAndReturnError:&e]) return NO;
    [t waitUntilExit];
    return t.terminationStatus == 0;
}

// ---------- 끌기 넘겨받는 창 ----------
static NSString *g_zip;   // 미리 만든 임시 zip

@interface ZipDragView : NSView <NSDraggingSource>
@end
@implementation ZipDragView
- (BOOL)acceptsFirstMouse:(NSEvent *)e { (void)e; return YES; }
- (void)mouseDown:(NSEvent *)e {
    if (!g_zip || g_started) return;
    g_started = 1;
    NSURL *url = [NSURL fileURLWithPath:g_zip];
    NSDraggingItem *item = [[NSDraggingItem alloc] initWithPasteboardWriter:url];
    NSImage *icon = [NSWorkspace.sharedWorkspace iconForFile:g_zip];
    NSPoint at = [self convertPoint:e.locationInWindow fromView:nil];
    [item setDraggingFrame:NSMakeRect(at.x - 32, at.y - 32, 64, 64) contents:icon];
    [self beginDraggingSessionWithItems:@[item] event:e source:self];
    logf_("zip 으로 바꿔 들기: %s", g_zip.lastPathComponent.UTF8String);
}
// 끌기가 시작되면 넘겨받기용 창은 비켜 준다. 그대로 두면 시작한 자리 근처(창 크기 안)의 폴더에
// 놓을 때 이 창이 놓기 대상을 가려서 취소된다.
- (void)draggingSession:(NSDraggingSession *)s willBeginAtPoint:(NSPoint)p {
    (void)s; (void)p;
    g_win.ignoresMouseEvents = YES;
    [g_win setFrame:NSMakeRect(-10000, -10000, 1, 1) display:NO];
}
- (NSDragOperation)draggingSession:(NSDraggingSession *)s sourceOperationMaskForDraggingContext:(NSDraggingContext)c {
    (void)s; (void)c; return NSDragOperationCopy | NSDragOperationMove | NSDragOperationGeneric;
}
- (void)draggingSession:(NSDraggingSession *)s endedAtPoint:(NSPoint)p operation:(NSDragOperation)op {
    (void)s; (void)p;
    logf_(op == NSDragOperationNone ? "zip 끌기 취소" : "zip 놓음");
    if (op == NSDragOperationNone) [[NSFileManager defaultManager] removeItemAtPath:g_zip.stringByDeletingLastPathComponent error:nil];
    else [[NSSound soundNamed:@"Glass"] play];
    g_zip = nil;
    [g_win orderOut:nil];
}
@end

static void post_key(CGKeyCode k) {
    CGEventRef d = CGEventCreateKeyboardEvent(NULL, k, true), u = CGEventCreateKeyboardEvent(NULL, k, false);
    CGEventPost(kCGHIDEventTap, d); CGEventPost(kCGHIDEventTap, u); CFRelease(d); CFRelease(u);
}

static CGPoint cursor_cg(void) { CGEventRef e = CGEventCreate(NULL); CGPoint p = CGEventGetLocation(e); CFRelease(e); return p; }
static void post_mouse(CGEventType type, CGPoint pt) {
    CGEventRef e = CGEventCreateMouseEvent(NULL, type, pt, kCGMouseButtonLeft);
    CGEventSetIntegerValueField(e, kCGMouseEventClickState, 1);
    CGEventPost(kCGHIDEventTap, e); CFRelease(e);
}
static void after_ms(int ms, dispatch_block_t b) { dispatch_after(dispatch_time(DISPATCH_TIME_NOW, ms * NSEC_PER_MSEC), dispatch_get_main_queue(), b); }

// 마우스 버튼의 "주인"은 처음 누른 앱(Finder)이다. 끌기 이벤트가 이 프로그램으로 오게 하려면
// 이 창 위에서 버튼을 새로 누른 것처럼 해야 한다(실제 버튼은 눌린 채 → 이후 움직임이 이 창으로 온다).
static void place_window_at_cursor(void) {
    CGPoint cg = cursor_cg();
    CGFloat h = NSScreen.screens.firstObject.frame.size.height; // CG(왼쪽 위 원점) → AppKit(왼쪽 아래 원점)
    g_win.ignoresMouseEvents = NO;
    [g_win setFrame:NSMakeRect(cg.x - 60, h - cg.y - 60, 120, 120) display:YES];
    [g_win orderFrontRegardless];
}
static int button_held(void) { return CGEventSourceButtonState(kCGEventSourceStateHIDSystemState, kCGMouseButtonLeft); }

// 창을 커서 밑에 두고, 그 위에서 버튼을 새로 누른 것처럼 보낸다. 커서가 계속 움직이고 있거나
// 창이 다른 화면으로 옮겨 가는 중이면 첫 클릭이 창 밖으로 빗나갈 수 있어서, 버튼을 누르고 있는 동안 몇 번 다시 시도한다.
static void try_take_over(int attempt) {
    if (g_started) return;
    if (!button_held() || attempt > 5) {
        logf_(attempt > 5 ? "zip 창이 클릭을 못 받음 → 취소" : "버튼을 놓아서 zip 끌기 취소");
        if (g_zip) [[NSFileManager defaultManager] removeItemAtPath:g_zip.stringByDeletingLastPathComponent error:nil];
        g_zip = nil; [g_win orderOut:nil]; return;
    }
    place_window_at_cursor();
    after_ms(40, ^{
        if (g_started) return;
        place_window_at_cursor(); // 그 사이 움직였으면 다시 맞춤
        CGPoint pt = cursor_cg();
        logf_("zip 끌기 넘겨받기 %d번째: 커서 %.0f,%.0f", attempt, pt.x, pt.y);
        post_mouse(kCGEventLeftMouseUp, pt);
        post_mouse(kCGEventLeftMouseDown, pt);
        after_ms(150, ^{ try_take_over(attempt + 1); });
    });
}

// 마우스 버튼의 "주인"은 처음 누른 앱(Finder)이다. 끌기 이벤트가 이 프로그램으로 오게 하려면
// 이 창 위에서 버튼을 새로 누른 것처럼 해야 한다(실제 버튼은 눌린 채 → 이후 움직임이 이 창으로 온다).
// 임시 zip 자리: 지난 것 중 10분 넘은 것은 정리 (복사로 놓였으면 남아 있음)
static NSString *temp_zip_path(NSArray<NSString *> *files) {
    NSFileManager *fm = NSFileManager.defaultManager;
    NSString *base = [NSHomeDirectory() stringByAppendingPathComponent:@"Library/Caches/com.uptive.gesturebtn/circlezip"];
    for (NSString *d in [fm contentsOfDirectoryAtPath:base error:nil]) {
        NSString *p = [base stringByAppendingPathComponent:d];
        NSDate *m = [fm attributesOfItemAtPath:p error:nil].fileModificationDate;
        if (m && -m.timeIntervalSinceNow > 600) [fm removeItemAtPath:p error:nil];
    }
    NSString *dir = [base stringByAppendingPathComponent:[NSString stringWithFormat:@"%.0f", CFAbsoluteTimeGetCurrent() * 1000]];
    [fm createDirectoryAtPath:dir withIntermediateDirectories:YES attributes:nil error:nil];
    return [dir stringByAppendingPathComponent:zip_name(files)];
}

static void hand_over(NSArray<NSString *> *files) {
    g_started = 0; g_zip = nil;
    [[NSSound soundNamed:@"Tink"] play];
    post_key(53); // Esc: Finder 끌기 취소 (파일이 옮겨지지 않게)
    NSString *out = temp_zip_path(files);
    CFAbsoluteTime t0 = CFAbsoluteTimeGetCurrent();
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INTERACTIVE, 0), ^{
        BOOL ok = make_zip(files, out);
        int wait = (int)(150 - (CFAbsoluteTimeGetCurrent() - t0) * 1000); // Finder 가 취소를 끝낼 시간은 둔다
        after_ms(wait > 0 ? wait : 0, ^{
            if (!ok) { logf_("zip 만들기 실패"); [[NSSound soundNamed:@"Basso"] play]; return; }
            logf_("zip 만듦 (%.0fms): %s", (CFAbsoluteTimeGetCurrent() - t0) * 1000, out.lastPathComponent.UTF8String);
            g_zip = out;
            try_take_over(1);
        });
    });
}

// ---------- 원 인식 ----------
static NSArray<NSString *> *dragged_files(void) {
    if (!(PasteboardSynchronize(g_drag) & kPasteboardModified)) return nil; // 이번 끌기에서 안 바뀜 = 파일 끌기 아님
    NSPasteboard *pb = [NSPasteboard pasteboardWithName:NSPasteboardNameDrag];
    NSArray<NSURL *> *urls = [pb readObjectsForClasses:@[NSURL.class] options:@{NSPasteboardURLReadingFileURLsOnlyKey: @YES}];
    if (!urls.count) return nil;
    NSString *dir = urls[0].path.stringByDeletingLastPathComponent;
    NSMutableArray *out = [NSMutableArray array];
    for (NSURL *u in urls) // 여러 개는 같은 폴더에 있는 것만 함께 묶는다
        if (out.count < MAX_FILES && [u.path.stringByDeletingLastPathComponent isEqualToString:dir]) [out addObject:u.path];
    return out;
}

static void on_move(double x, double y) {
    double dx = x - g_lx, dy = y - g_ly;
    if (hypot(dx, dy) < STEP_PX) return;
    double dir = atan2(dy, dx), dth = 0, t = CFAbsoluteTimeGetCurrent() * 1000.0;
    if (g_have_dir) { dth = dir - g_dir; while (dth > M_PI) dth -= 2 * M_PI; while (dth < -M_PI) dth += 2 * M_PI; }
    g_dir = dir; g_have_dir = 1; g_lx = x; g_ly = y;

    int k = 0; while (k < g_n && t - g_s[k].t > WINDOW_MS) k++;
    if (k) { memmove(g_s, g_s + k, (g_n - k) * sizeof(Sample)); g_n -= k; }
    if (g_n == (int)(sizeof g_s / sizeof g_s[0])) { memmove(g_s, g_s + 1, (g_n - 1) * sizeof(Sample)); g_n--; }
    g_s[g_n++] = (Sample){t, dth, x, y};

    double sum = 0, x0 = x, x1 = x, y0 = y, y1 = y;
    for (int i = 0; i < g_n; i++) {
        sum += g_s[i].dth;
        x0 = fmin(x0, g_s[i].x); x1 = fmax(x1, g_s[i].x); y0 = fmin(y0, g_s[i].y); y1 = fmax(y1, g_s[i].y);
    }
    if (fabs(sum) < TURNS * 2 * M_PI || x1 - x0 < MIN_SIZE_PX || y1 - y0 < MIN_SIZE_PX) return;

    g_done = 1; // 이번 끌기에서는 한 번만
    NSArray *files = dragged_files();
    if (!files.count) { logf_("원 그리기 인식했지만 끌고 있는 파일이 없음, 무시"); return; }
    hand_over(files);
}

static CGEventRef on_event(CGEventTapProxy p, CGEventType type, CGEventRef e, void *info) {
    (void)p; (void)info;
    if (type == kCGEventTapDisabledByTimeout || type == kCGEventTapDisabledByUserInput) { CGEventTapEnable(g_tap, true); return e; }
    if (CGEventGetIntegerValueField(e, kCGEventSourceUnixProcessID) == getpid()) return e; // 내가 보낸 것
    CGPoint pt = CGEventGetLocation(e);
    if (type == kCGEventLeftMouseDown) {
        g_down = 1; g_done = 0; g_n = 0; g_have_dir = 0; g_lx = pt.x; g_ly = pt.y;
        PasteboardSynchronize(g_drag); // 기준점: 이후 바뀌면 이번 끌기에서 채운 것
    } else if (type == kCGEventLeftMouseUp) {
        g_down = 0;
    } else if (type == kCGEventLeftMouseDragged && g_down && !g_done) {
        on_move(pt.x, pt.y);
    }
    return e;
}

int circlezip_start(void) {
    if (PasteboardCreate(CFSTR("Apple CFPasteboard drag"), &g_drag) != noErr) { logf_("끌기 클립보드 열기 실패"); return 0; }
    CGEventMask m = CGEventMaskBit(kCGEventLeftMouseDown) | CGEventMaskBit(kCGEventLeftMouseUp) | CGEventMaskBit(kCGEventLeftMouseDragged);
    g_tap = CGEventTapCreate(kCGSessionEventTap, kCGTailAppendEventTap, kCGEventTapOptionListenOnly, m, on_event, NULL);
    if (!g_tap) { logf_("원 그리기 압축: 이벤트 탭 실패 (입력 모니터링 권한 확인)"); return 0; }
    CFRunLoopAddSource(CFRunLoopGetMain(), CFMachPortCreateRunLoopSource(NULL, g_tap, 0), kCFRunLoopCommonModes);
    CGEventTapEnable(g_tap, true);

    [NSApplication sharedApplication];
    [NSApp setActivationPolicy:NSApplicationActivationPolicyAccessory]; // Dock 아이콘 없음
    g_win = [[NSWindow alloc] initWithContentRect:NSMakeRect(0, 0, 80, 80) styleMask:NSWindowStyleMaskBorderless
                                          backing:NSBackingStoreBuffered defer:NO];
    g_win.opaque = NO;
    g_win.backgroundColor = [NSColor colorWithWhite:0 alpha:0.01]; // 완전 투명이면 클릭이 통과함
    g_win.level = NSPopUpMenuWindowLevel;
    g_win.ignoresMouseEvents = NO;
    g_win.releasedWhenClosed = NO;
    g_win.collectionBehavior = NSWindowCollectionBehaviorCanJoinAllSpaces | NSWindowCollectionBehaviorFullScreenAuxiliary;
    g_win.contentView = [ZipDragView new];
    logf_("원 그리기 압축 켜짐");
    return 1;
}

void circlezip_run(void) { [NSApp run]; }

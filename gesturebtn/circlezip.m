// circlezip — 파일을 끌면서 원을 두 바퀴 그리면, 손에 든 파일이 .zip 으로 바뀐다.
//
// 흐름:
//  1. 마우스 왼쪽 버튼 끌기 이벤트를 엿듣는다(listen-only 이벤트 탭, 입력 모니터링 권한).
//     이동 방향이 최근 WINDOW_MS 안에 TURNS 바퀴 넘게 돌면 원으로 본다.
//  2. 끄는 대상이 파일인지는 "끌기 클립보드"(drag pasteboard)로 확인한다. 이번 끌기 중에 새로 채워졌고
//     파일 주소가 있을 때만 동작하므로 영역 선택·창 이동·글자 끌기는 무시된다.
//  3. Esc 로 Finder 의 끌기를 취소하고, 커서 밑에 투명한 작은 창을 띄운 뒤 그 위에서 버튼을 뗐다 누른
//     것처럼 보낸다(실제 버튼은 눌린 채 → 이후 움직임이 이 창으로 온다). 그 창이 zip "약속 파일"
//     (file promise)을 들고 새 끌기를 시작한다 → 커서에 zip 아이콘이 붙어 따라온다.
//  4. 놓으면 놓은 곳에 zip 을 만든다(ditto/zip, Finder 의 "압축" 과 같은 형식). 원본은 그대로.
//     Esc 나 놓을 수 없는 곳에 놓으면 아무것도 만들지 않는다.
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
static NSArray<NSString *> *g_files;   // 지금 zip 으로 들고 있는 원본들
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
@interface ZipDragView : NSView <NSDraggingSource, NSFilePromiseProviderDelegate>
@end
@implementation ZipDragView
- (BOOL)acceptsFirstMouse:(NSEvent *)e { (void)e; return YES; }
- (void)mouseDown:(NSEvent *)e {
    if (!g_files.count || g_started) return;
    g_started = 1;
    NSFilePromiseProvider *p = [[NSFilePromiseProvider alloc] initWithFileType:@"public.zip-archive" delegate:self];
    NSDraggingItem *item = [[NSDraggingItem alloc] initWithPasteboardWriter:p];
    NSImage *icon = [NSWorkspace.sharedWorkspace iconForContentType:[UTType typeWithIdentifier:@"public.zip-archive"]];
    NSPoint at = [self convertPoint:e.locationInWindow fromView:nil];
    [item setDraggingFrame:NSMakeRect(at.x - 32, at.y - 32, 64, 64) contents:icon];
    [self beginDraggingSessionWithItems:@[item] event:e source:self];
    logf_("zip 으로 바꿔 들기: %s%s", g_files[0].lastPathComponent.UTF8String, g_files.count > 1 ? " 등 여러 개" : "");
}
- (NSDragOperation)draggingSession:(NSDraggingSession *)s sourceOperationMaskForDraggingContext:(NSDraggingContext)c {
    (void)s; (void)c; return NSDragOperationCopy;
}
- (void)draggingSession:(NSDraggingSession *)s endedAtPoint:(NSPoint)p operation:(NSDragOperation)op {
    (void)s; (void)p;
    if (op == NSDragOperationNone) logf_("zip 끌기 취소");
    [g_win orderOut:nil];
}
- (NSString *)filePromiseProvider:(NSFilePromiseProvider *)p fileNameForType:(NSString *)type {
    (void)p; (void)type; return zip_name(g_files);
}
- (void)filePromiseProvider:(NSFilePromiseProvider *)p writePromiseToURL:(NSURL *)url completionHandler:(void (^)(NSError *))done {
    (void)p;
    NSArray *files = g_files;
    [[NSFileManager defaultManager] removeItemAtURL:url error:nil]; // 받는 쪽이 이름을 정해 준 자리
    BOOL ok = make_zip(files, url.path);
    logf_("zip %s: %s", ok ? "만듦" : "실패", url.path.UTF8String);
    [[NSSound soundNamed:ok ? @"Glass" : @"Basso"] play];
    done(ok ? nil : [NSError errorWithDomain:NSCocoaErrorDomain code:NSFileWriteUnknownError userInfo:nil]);
}
- (NSOperationQueue *)operationQueueForFilePromiseProvider:(NSFilePromiseProvider *)p {
    (void)p; static NSOperationQueue *q; if (!q) q = [NSOperationQueue new]; return q;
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
static void hand_over(NSArray<NSString *> *files) {
    g_files = files; g_started = 0;
    [[NSSound soundNamed:@"Tink"] play];
    post_key(53); // Esc: Finder 끌기 취소 (파일이 옮겨지지 않게)
    after_ms(150, ^{ // Finder 가 취소를 끝낼 시간
        CGPoint cg = cursor_cg();
        CGFloat h = NSScreen.screens.firstObject.frame.size.height; // CG(왼쪽 위 원점) → AppKit(왼쪽 아래 원점)
        [g_win setFrame:NSMakeRect(cg.x - 40, h - cg.y - 40, 80, 80) display:YES];
        [g_win orderFrontRegardless];
        after_ms(50, ^{
            CGPoint pt = cursor_cg();
            logf_("zip 끌기 넘겨받기: 창 %d, 커서 %.0f,%.0f", (int)g_win.windowNumber, pt.x, pt.y);
            post_mouse(kCGEventLeftMouseUp, pt);
            post_mouse(kCGEventLeftMouseDown, pt);
            after_ms(300, ^{
                if (g_started) return;
                logf_("zip 창이 클릭을 못 받음 → 창 숨김");
                [g_win orderOut:nil];
            });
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
                                          backing:NSBackingStoreBuffered defer:YES];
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

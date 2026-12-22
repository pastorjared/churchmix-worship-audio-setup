// The ChurchMix window: asks for microphone access, starts the audio engine, shows the mixer.
// The engine is a separate process, so closing or crashing this window never interrupts the stream.
#import <Cocoa/Cocoa.h>
#import <WebKit/WebKit.h>
#import <AVFoundation/AVFoundation.h>

static NSString *const kURL = @"http://127.0.0.1:8032/";

@interface Delegate : NSObject <NSApplicationDelegate, NSWindowDelegate, WKNavigationDelegate, WKUIDelegate>
@property(strong) NSWindow *window;
@property(strong) WKWebView *web;
@property(strong) NSTask *engine;
@property(assign) int tries;
@end

@implementation Delegate
- (void)startEngine {
  NSString *path = [[[NSBundle mainBundle] bundlePath] stringByAppendingPathComponent:@"Contents/MacOS/churchmix"];
  NSTask *task = [[NSTask alloc] init];
  NSMutableDictionary *env = [[[NSProcessInfo processInfo] environment] mutableCopy];
  env[@"CHURCHMIX_WINDOW"] = @"1";
  task.environment = env;
  task.launchPath = path;
  self.engine = task;
  self.tries = 0;
  @try { [task launch]; } @catch (NSException *e) { NSLog(@"ChurchMix engine did not start: %@", e); }
  [self performSelector:@selector(load) withObject:nil afterDelay:0.7];
}
- (void)load { [self.web loadRequest:[NSURLRequest requestWithURL:[NSURL URLWithString:kURL]]]; }
- (void)retry {
  if (++self.tries < 20) { [self performSelector:@selector(load) withObject:nil afterDelay:0.5]; return; }
  [self openBrowser:nil];
}
- (void)webView:(WKWebView *)w didFailProvisionalNavigation:(WKNavigation *)n withError:(NSError *)e { [self retry]; }
- (void)webView:(WKWebView *)w didFinishNavigation:(WKNavigation *)n { self.tries = 0; }
- (void)webViewWebContentProcessDidTerminate:(WKWebView *)w { [self load]; }
- (void)webView:(WKWebView *)w runJavaScriptConfirmPanelWithMessage:(NSString *)m initiatedByFrame:(WKFrameInfo *)f completionHandler:(void (^)(BOOL))done {
  NSAlert *a = [[NSAlert alloc] init];
  a.messageText = m;
  [a addButtonWithTitle:@"OK"];
  [a addButtonWithTitle:@"Cancel"];
  done([a runModal] == NSAlertFirstButtonReturn);
}
- (void)openBrowser:(id)sender { [[NSWorkspace sharedWorkspace] openURL:[NSURL URLWithString:kURL]]; }
- (void)showMixer:(id)sender { [self.window makeKeyAndOrderFront:nil]; [NSApp activateIgnoringOtherApps:YES]; }

- (void)applicationDidFinishLaunching:(NSNotification *)note {
  NSMenu *bar = [[NSMenu alloc] init], *app = [[NSMenu alloc] init], *edit = [[NSMenu alloc] init];
  NSMenuItem *i1 = [[NSMenuItem alloc] init], *i2 = [[NSMenuItem alloc] init];
  [bar addItem:i1]; [bar addItem:i2];
  [app addItemWithTitle:@"Show Mixer" action:@selector(showMixer:) keyEquivalent:@"1"];
  [app addItemWithTitle:@"Open in Browser" action:@selector(openBrowser:) keyEquivalent:@""];
  [app addItem:[NSMenuItem separatorItem]];
  [app addItemWithTitle:@"Quit ChurchMix" action:@selector(terminate:) keyEquivalent:@"q"];
  [i1 setSubmenu:app];
  edit.title = @"Edit";
  [edit addItemWithTitle:@"Cut" action:@selector(cut:) keyEquivalent:@"x"];
  [edit addItemWithTitle:@"Copy" action:@selector(copy:) keyEquivalent:@"c"];
  [edit addItemWithTitle:@"Paste" action:@selector(paste:) keyEquivalent:@"v"];
  [edit addItemWithTitle:@"Select All" action:@selector(selectAll:) keyEquivalent:@"a"];
  [i2 setSubmenu:edit];
  [NSApp setMainMenu:bar];

  NSRect screen = [[NSScreen mainScreen] visibleFrame];
  self.window = [[NSWindow alloc] initWithContentRect:NSInsetRect(screen, 20, 20)
    styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable | NSWindowStyleMaskMiniaturizable | NSWindowStyleMaskResizable
    backing:NSBackingStoreBuffered defer:NO];
  self.window.title = @"ChurchMix";
  self.window.releasedWhenClosed = NO;
  self.window.minSize = NSMakeSize(1000, 640);
  self.window.appearance = [NSAppearance appearanceNamed:NSAppearanceNameDarkAqua];
  self.window.backgroundColor = [NSColor colorWithCalibratedWhite:0.08 alpha:1];
  self.web = [[WKWebView alloc] initWithFrame:[self.window.contentView bounds] configuration:[[WKWebViewConfiguration alloc] init]];
  self.web.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
  self.web.navigationDelegate = self;
  self.web.UIDelegate = self;
  [self.window.contentView addSubview:self.web];
  [self showMixer:nil];

  [AVCaptureDevice requestAccessForMediaType:AVMediaTypeAudio completionHandler:^(BOOL ok) {
    dispatch_async(dispatch_get_main_queue(), ^{ [self startEngine]; });
  }];
}
- (BOOL)applicationShouldHandleReopen:(NSApplication *)a hasVisibleWindows:(BOOL)v {
  [self showMixer:nil];
  if (self.engine && ![self.engine isRunning]) [self startEngine];  // it was quit from the Setup page
  return YES;
}
- (NSApplicationTerminateReply)applicationShouldTerminate:(NSApplication *)a {
  NSAlert *q = [[NSAlert alloc] init];
  q.messageText = @"Quit ChurchMix?";
  q.informativeText = @"The stream audio will stop. To keep mixing, just close the window instead.";
  [q addButtonWithTitle:@"Cancel"];
  [q addButtonWithTitle:@"Quit"];
  if ([q runModal] == NSAlertFirstButtonReturn) return NSTerminateCancel;
  NSMutableURLRequest *r = [NSMutableURLRequest requestWithURL:[NSURL URLWithString:[kURL stringByAppendingString:@"quit"]]];
  r.HTTPMethod = @"POST";
  r.timeoutInterval = 2;
  [r setValue:@"1" forHTTPHeaderField:@"X-ChurchMix"];
  [[[NSURLSession sharedSession] dataTaskWithRequest:r completionHandler:^(NSData *d, NSURLResponse *s, NSError *e) {
    dispatch_async(dispatch_get_main_queue(), ^{ [NSApp replyToApplicationShouldTerminate:YES]; });
  }] resume];
  return NSTerminateLater;
}
@end

int main(void) {
  @autoreleasepool {
    NSApplication *app = [NSApplication sharedApplication];
    static Delegate *d;
    d = [[Delegate alloc] init];
    app.delegate = d;
    [app setActivationPolicy:NSApplicationActivationPolicyRegular];
    [app run];
  }
  return 0;
}

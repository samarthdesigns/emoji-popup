// macOS: Carbon hot keys for the two shortcuts, CGEvent keystrokes for select-all/copy/paste
// (needs Accessibility permission), a borderless overlay above full-screen apps,
// and a LaunchAgent for start at login. Runs as a menu-bar-less background app (LSUIElement).
#import <AppKit/AppKit.h>
#import <ApplicationServices/ApplicationServices.h>
#import <Carbon/Carbon.h>
#include <QCoreApplication>
#include <QCursor>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QKeySequence>
#include <QQuickWindow>
#include <QScreen>
#include <QStandardPaths>
#include <QTimer>
#include <cstdio>
#include "platform.h"
#include "../common/instance.h"
#include "../common/clipcopy.h"

class MacPlatform;
static MacPlatform *g_self = nullptr;

// Opening the app again from Finder or Launchpad while it runs: show Settings.
@interface EPReopenHandler : NSObject
@property (nonatomic, assign) MacPlatform *platform;
- (void)handleReopen:(NSAppleEventDescriptor *)event withReply:(NSAppleEventDescriptor *)reply;
@end

namespace {

// Qt key -> Carbon virtual key code (ANSI layout positions).
UInt32 toKeyCode(Qt::Key k) {
    static const UInt32 letters[26] = {0x00, 0x0B, 0x08, 0x02, 0x0E, 0x03, 0x05, 0x04, 0x22, 0x26, 0x28, 0x25, 0x2E,
                                       0x2D, 0x1F, 0x23, 0x0C, 0x0F, 0x01, 0x11, 0x20, 0x09, 0x0D, 0x07, 0x10, 0x06};
    static const UInt32 digits[10] = {0x1D, 0x12, 0x13, 0x14, 0x15, 0x17, 0x16, 0x1A, 0x1C, 0x19};
    static const UInt32 fkeys[20] = {0x7A, 0x78, 0x63, 0x76, 0x60, 0x61, 0x62, 0x64, 0x65, 0x6D,
                                     0x67, 0x6F, 0x69, 0x6B, 0x71, 0x6A, 0x40, 0x4F, 0x50, 0x5A};
    if (k >= Qt::Key_A && k <= Qt::Key_Z) return letters[k - Qt::Key_A];
    if (k >= Qt::Key_0 && k <= Qt::Key_9) return digits[k - Qt::Key_0];
    if (k >= Qt::Key_F1 && k <= Qt::Key_F20) return fkeys[k - Qt::Key_F1];
    switch (k) {
    case Qt::Key_Space: return 0x31;
    case Qt::Key_Semicolon: return 0x29;
    case Qt::Key_Apostrophe: return 0x27;
    case Qt::Key_Comma: return 0x2B;
    case Qt::Key_Period: return 0x2F;
    case Qt::Key_Slash: return 0x2C;
    case Qt::Key_Backslash: return 0x2A;
    case Qt::Key_BracketLeft: return 0x21;
    case Qt::Key_BracketRight: return 0x1E;
    case Qt::Key_Minus: return 0x1B;
    case Qt::Key_Equal: return 0x18;
    case Qt::Key_QuoteLeft: return 0x32;
    default: return UINT32_MAX;
    }
}

// On macOS Qt's Control modifier is ⌘ Command and Meta is ⌃ Control.
bool parse(const QString &portable, UInt32 *mods, UInt32 *code) {
    const QKeySequence seq = QKeySequence::fromString(portable, QKeySequence::PortableText);
    if (seq.isEmpty()) return false;
    const QKeyCombination c = seq[0];
    *code = toKeyCode(c.key());
    *mods = 0;
    const auto m = c.keyboardModifiers();
    if (m & Qt::ControlModifier) *mods |= cmdKey;
    if (m & Qt::MetaModifier) *mods |= controlKey;
    if (m & Qt::AltModifier) *mods |= optionKey;
    if (m & Qt::ShiftModifier) *mods |= shiftKey;
    return *code != UINT32_MAX;
}

void press(CGKeyCode key, CGEventFlags flags) {
    CGEventSourceRef src = CGEventSourceCreate(kCGEventSourceStateCombinedSessionState);
    CGEventRef down = CGEventCreateKeyboardEvent(src, key, true);
    CGEventRef up = CGEventCreateKeyboardEvent(src, key, false);
    CGEventSetFlags(down, flags);
    CGEventSetFlags(up, flags);
    CGEventPost(kCGHIDEventTap, down);
    CGEventPost(kCGHIDEventTap, up);
    CFRelease(down); CFRelease(up);
    if (src) CFRelease(src);
}

const CGKeyCode kA = 0x00, kC = 0x08, kV = 0x09, kDown = 0x7D;

QString shown(const QString &portable) {
    return QKeySequence::fromString(portable, QKeySequence::PortableText).toString(QKeySequence::NativeText);
}

}  // namespace

class MacPlatform : public Platform {
public:
    explicit MacPlatform(QObject *parent) : Platform(parent) { g_self = this; }
    ~MacPlatform() override { unregisterAll(); g_self = nullptr; }

    bool claimSingleInstance(const QStringList &args) override {
        return m_instance.claim(args, [this](const QString &m) {
            if (m == "popup") emit popupRequested(); else emit settingsRequested();
        });
    }

    void start(const QString &ai, const QString &local) override {
        EventTypeSpec spec{kEventClassKeyboard, kEventHotKeyPressed};
        InstallApplicationEventHandler(&MacPlatform::onHotKey, 1, &spec, nullptr, nullptr);
        m_reopen = [EPReopenHandler new];
        m_reopen.platform = this;
        [[NSAppleEventManager sharedAppleEventManager] setEventHandler:m_reopen
                                                           andSelector:@selector(handleReopen:withReply:)
                                                         forEventClass:kCoreEventClass
                                                            andEventID:kAEReopenApplication];
        m_ai = ai; m_local = local;
        const QString err = registerAll();
        if (!err.isEmpty()) std::fprintf(stderr, "hotkey: %s\n", qPrintable(err));
    }

    // F-keys are media keys on most Macs, so ⌃⌥J / ⌃⌥P.
    QStringList defaultShortcuts() override { return {"Meta+Alt+J", "Meta+Alt+P"}; }
    QStringList shortcuts() override { return {m_ai, m_local}; }

    QString setShortcuts(const QString &ai, const QString &local) override {
        const QString oldAi = m_ai, oldLocal = m_local;
        unregisterAll();
        m_ai = ai; m_local = local;
        const QString err = registerAll();
        if (!err.isEmpty()) { unregisterAll(); m_ai = oldAi; m_local = oldLocal; registerAll(); }
        return err;
    }

    void pauseShortcuts(bool paused) override {
        if (paused == m_paused) return;
        m_paused = paused;
        if (paused) unregisterAll(); else registerAll();
    }

    void prepareOverlay(QQuickWindow *w) override {
        m_win = w;
        w->setFlags(Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint);   // not Tool: panels hide when we're inactive
        QObject::connect(w, &QWindow::visibleChanged, this, [this](bool v) { if (!v) pauseShortcuts(false); });
    }

    void showOverlay(QQuickWindow *w, bool take) override {
        QScreen *s = QGuiApplication::screenAt(QCursor::pos());
        if (!s) s = QGuiApplication::primaryScreen();
        Qt::WindowFlags f = Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint;
        if (!take) f |= Qt::WindowDoesNotAcceptFocus;   // the app underneath keeps the keyboard for our copy
        w->setFlags(f);
        w->setScreen(s);
        w->setGeometry(s->geometry());
        w->show();
        raiseAboveEverything(w);
        if (take) takeKeyboard(w);
    }

    // Above full-screen apps and on every Space, like Spotlight.
    static void raiseAboveEverything(QQuickWindow *w) {
        NSView *v = (__bridge NSView *)reinterpret_cast<void *>(w->winId());
        NSWindow *nw = v.window;
        if (!nw) return;
        nw.level = NSPopUpMenuWindowLevel;
        nw.collectionBehavior = NSWindowCollectionBehaviorCanJoinAllSpaces | NSWindowCollectionBehaviorFullScreenAuxiliary
                                | NSWindowCollectionBehaviorTransient;
        nw.hasShadow = NO;
        [nw orderFrontRegardless];
    }

    void takeKeyboard(QQuickWindow *w) override {
        if (w->flags() & Qt::WindowDoesNotAcceptFocus) w->setFlags(w->flags() & ~Qt::WindowDoesNotAcceptFocus);
        [NSApp activateIgnoringOtherApps:YES];
        raiseAboveEverything(w);
        w->requestActivate();
        if (NSWindow *nw = ((__bridge NSView *)reinterpret_cast<void *>(w->winId())).window) [nw makeKeyAndOrderFront:nil];
    }

    void beginCapture(bool *have, QString *text) override {
        *have = false; text->clear();
        NSRunningApplication *front = [[NSWorkspace sharedWorkspace] frontmostApplication];
        if (front.processIdentifier == [[NSProcessInfo processInfo] processIdentifier]) front = nil;
        m_target = front;
        const QString id = QString::fromNSString(front.bundleIdentifier ?: @"");
        static const QStringList terminals{"com.apple.Terminal", "com.googlecode.iterm2", "dev.warp.Warp-Stable",
                                           "net.kovidgoyal.kitty", "org.alacritty", "io.alacritty",
                                           "com.github.wez.wezterm", "com.mitchellh.ghostty"};
        m_terminal = terminals.contains(id);
        std::fprintf(stderr, "popup: app=%s terminal=%d\n", qPrintable(id), m_terminal);
    }
    bool targetIsTerminal() override { return m_terminal; }
    bool canSendKeys() override { return AXIsProcessTrusted() && m_target != nil; }

    int keysHeld() override {
        const CGEventFlags mods = CGEventSourceFlagsState(kCGEventSourceStateHIDSystemState);
        if (mods & (kCGEventFlagMaskCommand | kCGEventFlagMaskControl | kCGEventFlagMaskAlternate | kCGEventFlagMaskShift))
            return 1;
        for (CGKeyCode k = 0; k < 128; ++k)
            if (CGEventSourceKeyState(kCGEventSourceStateHIDSystemState, k)) return 1;
        return 0;
    }

    void captureText(std::function<void(QString)> done) override {
        clipcopy::capture(this,
            [] { press(kA, kCGEventFlagMaskCommand); press(kC, kCGEventFlagMaskCommand); },
            [] { press(kDown, kCGEventFlagMaskCommand); },
            std::move(done));
    }

    // Adds the emoji at the end of the text box and leaves it on the clipboard.
    void insertEmoji(const QString &e) override {
        QGuiApplication::clipboard()->setText(e);
        if (!m_target || !AXIsProcessTrusted()) return;   // still on the clipboard to paste by hand
        [m_target activateWithOptions:0];
        const bool terminal = m_terminal;
        QTimer::singleShot(150, this, [terminal] {
            if (!terminal) press(kDown, kCGEventFlagMaskCommand);
            press(kV, kCGEventFlagMaskCommand);
        });
    }

    void setAutostart(bool on) override {
        const QString dir = QDir::homePath() + "/Library/LaunchAgents";
        const QString path = dir + "/dev.emojipopup.app.plist";
        if (!on) { QFile::remove(path); return; }
        QDir().mkpath(dir);
        QFile f(path);
        if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) return;
        f.write(QStringLiteral(
            "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
            "<!DOCTYPE plist PUBLIC \"-//Apple//DTD PLIST 1.0//EN\" \"http://www.apple.com/DTDs/PropertyList-1.0.dtd\">\n"
            "<plist version=\"1.0\"><dict>\n"
            "  <key>Label</key><string>dev.emojipopup.app</string>\n"
            "  <key>ProgramArguments</key><array><string>%1</string></array>\n"
            "  <key>RunAtLoad</key><true/>\n"
            "  <key>ProcessType</key><string>Interactive</string>\n"
            "</dict></plist>\n").arg(QCoreApplication::applicationFilePath().toHtmlEscaped()).toUtf8());
    }

    bool needsPermission() override { return !AXIsProcessTrusted(); }
    void requestPermission() override {
        NSDictionary *opts = @{(__bridge NSString *)kAXTrustedCheckOptionPrompt: @YES};
        AXIsProcessTrustedWithOptions((__bridge CFDictionaryRef)opts);
        [[NSWorkspace sharedWorkspace] openURL:[NSURL URLWithString:
            @"x-apple.systempreferences:com.apple.preference.security?Privacy_Accessibility"]];
    }

    QString name() override { return QStringLiteral("macos"); }

    void reopened() { emit settingsRequested(); }

private:
    static OSStatus onHotKey(EventHandlerCallRef, EventRef event, void *) {
        EventHotKeyID hk{};
        GetEventParameter(event, kEventParamDirectObject, typeEventHotKeyID, nullptr, sizeof(hk), nullptr, &hk);
        if (g_self && (hk.id == 1 || hk.id == 2)) {
            MacPlatform *self = g_self;
            const bool local = hk.id == 2;
            QMetaObject::invokeMethod(self, [self, local] { emit self->activated(local); }, Qt::QueuedConnection);
        }
        return noErr;
    }

    QString registerAll() {
        const QList<QPair<UInt32, QString>> keys{{1, m_ai}, {2, m_local}};
        for (const auto &[id, seq] : keys) {
            if (seq.isEmpty()) continue;
            UInt32 mods = 0, code = 0;
            if (!parse(seq, &mods, &code)) return shown(seq) + " can't be used as a shortcut on this Mac";
            EventHotKeyRef ref = nullptr;
            const EventHotKeyID hid{'EmPp', id};
            if (RegisterEventHotKey(code, mods, hid, GetApplicationEventTarget(), 0, &ref) != noErr || !ref)
                return shown(seq) + " is already used by another app";
            m_refs << ref;
        }
        return {};
    }
    void unregisterAll() {
        for (EventHotKeyRef r : std::as_const(m_refs)) UnregisterEventHotKey(r);
        m_refs.clear();
    }

    SingleInstance m_instance;
    EPReopenHandler *m_reopen = nil;
    NSRunningApplication *m_target = nil;
    bool m_terminal = false;
    bool m_paused = false;
    QString m_ai, m_local;
    QList<EventHotKeyRef> m_refs;
    QQuickWindow *m_win = nullptr;
};

@implementation EPReopenHandler
- (void)handleReopen:(NSAppleEventDescriptor *)event withReply:(NSAppleEventDescriptor *)reply {
    (void)event; (void)reply;
    if (self.platform) self.platform->reopened();
}
@end

Platform *Platform::create(QObject *parent) { return new MacPlatform(parent); }

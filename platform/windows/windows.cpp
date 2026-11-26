// Windows: RegisterHotKey for the two shortcuts, SendInput for select-all/copy/paste,
// a topmost frameless overlay on the screen with the mouse, HKCU\...\Run for start at login.
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <QCoreApplication>
#include <QCursor>
#include <QDir>
#include <QGuiApplication>
#include <QKeySequence>
#include <QQuickWindow>
#include <QScreen>
#include <QSettings>
#include <QTimer>
#include <cstdio>
#include <vector>
#include "platform.h"
#include "../common/instance.h"
#include "../common/clipcopy.h"

namespace {

// Qt key -> Windows virtual key. Letters, digits and F keys cover nearly every shortcut people pick.
UINT toVk(Qt::Key k) {
    if (k >= Qt::Key_A && k <= Qt::Key_Z) return 'A' + (k - Qt::Key_A);
    if (k >= Qt::Key_0 && k <= Qt::Key_9) return '0' + (k - Qt::Key_0);
    if (k >= Qt::Key_F1 && k <= Qt::Key_F24) return VK_F1 + (k - Qt::Key_F1);
    switch (k) {
    case Qt::Key_Space: return VK_SPACE;
    case Qt::Key_Insert: return VK_INSERT;
    case Qt::Key_Pause: return VK_PAUSE;
    case Qt::Key_ScrollLock: return VK_SCROLL;
    case Qt::Key_Semicolon: return VK_OEM_1;
    case Qt::Key_Slash: return VK_OEM_2;
    case Qt::Key_QuoteLeft: return VK_OEM_3;
    case Qt::Key_BracketLeft: return VK_OEM_4;
    case Qt::Key_Backslash: return VK_OEM_5;
    case Qt::Key_BracketRight: return VK_OEM_6;
    case Qt::Key_Apostrophe: return VK_OEM_7;
    case Qt::Key_Comma: return VK_OEM_COMMA;
    case Qt::Key_Period: return VK_OEM_PERIOD;
    case Qt::Key_Minus: return VK_OEM_MINUS;
    case Qt::Key_Equal: return VK_OEM_PLUS;
    case Qt::Key_Home: return VK_HOME;
    case Qt::Key_End: return VK_END;
    case Qt::Key_PageUp: return VK_PRIOR;
    case Qt::Key_PageDown: return VK_NEXT;
    default: return 0;
    }
}

bool parse(const QString &portable, UINT *mods, UINT *vk) {
    const QKeySequence seq = QKeySequence::fromString(portable, QKeySequence::PortableText);
    if (seq.isEmpty()) return false;
    const QKeyCombination c = seq[0];
    *vk = toVk(c.key());
    *mods = MOD_NOREPEAT;
    const auto m = c.keyboardModifiers();
    if (m & Qt::ControlModifier) *mods |= MOD_CONTROL;
    if (m & Qt::AltModifier) *mods |= MOD_ALT;
    if (m & Qt::ShiftModifier) *mods |= MOD_SHIFT;
    if (m & Qt::MetaModifier) *mods |= MOD_WIN;
    return *vk != 0;
}

void sendKeys(std::initializer_list<std::pair<WORD, bool>> keys) {
    std::vector<INPUT> in;
    for (auto [vk, down] : keys) {
        INPUT i{};
        i.type = INPUT_KEYBOARD;
        i.ki.wVk = vk;
        i.ki.dwFlags = down ? 0 : KEYEVENTF_KEYUP;
        if (vk == VK_END || vk == VK_HOME) i.ki.dwFlags |= KEYEVENTF_EXTENDEDKEY;
        in.push_back(i);
    }
    SendInput(UINT(in.size()), in.data(), sizeof(INPUT));
}

// Windows only lets the app that owns the foreground hand it over; borrow that right briefly.
void bringToFront(HWND h) {
    if (!h || GetForegroundWindow() == h) return;
    const DWORD fg = GetWindowThreadProcessId(GetForegroundWindow(), nullptr);
    const DWORD me = GetCurrentThreadId();
    if (fg && fg != me) AttachThreadInput(fg, me, TRUE);
    SetForegroundWindow(h);
    BringWindowToTop(h);
    SetFocus(h);
    if (fg && fg != me) AttachThreadInput(fg, me, FALSE);
}

const wchar_t *kRunKey = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";

}  // namespace

class WindowsPlatform : public Platform {
public:
    explicit WindowsPlatform(QObject *parent) : Platform(parent) {}
    ~WindowsPlatform() override { unregisterAll(); if (m_msgWnd) DestroyWindow(m_msgWnd); }

    bool claimSingleInstance(const QStringList &args) override {
        return m_instance.claim(args, [this](const QString &m) {
            if (m == "popup") emit popupRequested(); else emit settingsRequested();
        });
    }

    void start(const QString &ai, const QString &local) override {
        // A message-only window receives WM_HOTKEY.
        WNDCLASSW wc{};
        wc.lpfnWndProc = &WindowsPlatform::wndProc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.lpszClassName = L"EmojiPopupHotkeys";
        RegisterClassW(&wc);
        m_msgWnd = CreateWindowExW(0, wc.lpszClassName, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, wc.hInstance, nullptr);
        SetWindowLongPtrW(m_msgWnd, GWLP_USERDATA, LONG_PTR(this));
        m_ai = ai; m_local = local;
        const QString err = registerAll();
        if (!err.isEmpty()) std::fprintf(stderr, "hotkey: %s\n", qPrintable(err));
    }

    QStringList defaultShortcuts() override { return {"F7", "F6"}; }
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
        w->setFlags(Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::Tool);
        QObject::connect(w, &QWindow::visibleChanged, this, [this](bool v) { if (!v) pauseShortcuts(false); });
    }

    void showOverlay(QQuickWindow *w, bool take) override {
        QScreen *s = QGuiApplication::screenAt(QCursor::pos());
        if (!s) s = QGuiApplication::primaryScreen();
        Qt::WindowFlags f = Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::Tool;
        if (!take) f |= Qt::WindowDoesNotAcceptFocus;   // the app underneath keeps the keyboard for our copy
        w->setFlags(f);
        w->setScreen(s);
        w->setGeometry(s->geometry());
        w->show();
        if (take) takeKeyboard(w);
    }

    void takeKeyboard(QQuickWindow *w) override {
        if (w->flags() & Qt::WindowDoesNotAcceptFocus) w->setFlags(w->flags() & ~Qt::WindowDoesNotAcceptFocus);
        const HWND h = HWND(w->winId());
        const LONG_PTR ex = GetWindowLongPtrW(h, GWL_EXSTYLE);
        if (ex & WS_EX_NOACTIVATE) SetWindowLongPtrW(h, GWL_EXSTYLE, ex & ~WS_EX_NOACTIVATE);
        w->raise();
        bringToFront(h);
        w->requestActivate();
    }

    void beginCapture(bool *have, QString *text) override {
        *have = false; text->clear();
        m_target = GetForegroundWindow();
        wchar_t cls[128] = {};
        GetClassNameW(m_target, cls, 128);
        const QString c = QString::fromWCharArray(cls);
        m_terminal = c == "ConsoleWindowClass" || c == "CASCADIA_HOSTING_WINDOW_CLASS" || c == "mintty"
                     || c == "VirtualConsoleClass" || c == "PuTTY";
        std::fprintf(stderr, "popup: window class=%s terminal=%d\n", qPrintable(c), m_terminal);
    }
    bool targetIsTerminal() override { return m_terminal; }
    bool canSendKeys() override { return m_target != nullptr; }

    int keysHeld() override {
        for (int vk = 0x08; vk <= 0xFE; ++vk) {
            if (vk == VK_CAPITAL || vk == VK_NUMLOCK || vk == VK_SCROLL) continue;   // lock states, not presses
            if (GetAsyncKeyState(vk) & 0x8000) return 1;
        }
        return 0;
    }

    void captureText(std::function<void(QString)> done) override {
        clipcopy::capture(this,
            [] { sendKeys({{VK_CONTROL, true}, {'A', true}, {'A', false}, {'C', true}, {'C', false}, {VK_CONTROL, false}}); },
            [] { sendKeys({{VK_CONTROL, true}, {VK_END, true}, {VK_END, false}, {VK_CONTROL, false}}); },
            std::move(done));
    }

    // Adds the emoji at the end of the text box and leaves it on the clipboard.
    void insertEmoji(const QString &e) override {
        QGuiApplication::clipboard()->setText(e);
        const HWND target = m_target;
        const bool terminal = m_terminal;
        bringToFront(target);
        QTimer::singleShot(120, this, [target, terminal] {
            if (GetForegroundWindow() != target) bringToFront(target);
            if (!terminal) sendKeys({{VK_CONTROL, true}, {VK_END, true}, {VK_END, false}, {VK_CONTROL, false}});
            sendKeys({{VK_CONTROL, true}, {'V', true}, {'V', false}, {VK_CONTROL, false}});
        });
    }

    void setAutostart(bool on) override {
        HKEY key;
        if (RegCreateKeyExW(HKEY_CURRENT_USER, kRunKey, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &key, nullptr) != ERROR_SUCCESS) return;
        if (on) {
            const std::wstring cmd = L"\"" + QDir::toNativeSeparators(QCoreApplication::applicationFilePath()).toStdWString() + L"\"";
            RegSetValueExW(key, L"EmojiPopup", 0, REG_SZ, reinterpret_cast<const BYTE *>(cmd.c_str()),
                           DWORD((cmd.size() + 1) * sizeof(wchar_t)));
        } else {
            RegDeleteValueW(key, L"EmojiPopup");
        }
        RegCloseKey(key);
    }

    QString name() override { return QStringLiteral("windows"); }

private:
    static LRESULT CALLBACK wndProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
        if (msg == WM_HOTKEY) {
            auto *self = reinterpret_cast<WindowsPlatform *>(GetWindowLongPtrW(h, GWLP_USERDATA));
            if (self && (wp == 1 || wp == 2)) {
                const bool local = wp == 2;
                QMetaObject::invokeMethod(self, [self, local] { emit self->activated(local); }, Qt::QueuedConnection);
            }
            return 0;
        }
        return DefWindowProcW(h, msg, wp, lp);
    }

    QString registerAll() {
        if (!m_msgWnd) return {};
        const QList<QPair<int, QString>> keys{{1, m_ai}, {2, m_local}};
        for (const auto &[id, seq] : keys) {
            if (seq.isEmpty()) continue;
            UINT mods = 0, vk = 0;
            const QString shown = QKeySequence::fromString(seq, QKeySequence::PortableText)
                                      .toString(QKeySequence::NativeText).replace("Meta", "Win");
            if (!parse(seq, &mods, &vk)) return shown + " can't be used as a shortcut on Windows";
            if (!RegisterHotKey(m_msgWnd, id, mods, vk)) return shown + " is already used by another app";
            m_registered << id;
        }
        return {};
    }
    void unregisterAll() {
        for (int id : std::as_const(m_registered)) UnregisterHotKey(m_msgWnd, id);
        m_registered.clear();
    }

    SingleInstance m_instance;
    HWND m_msgWnd = nullptr;
    HWND m_target = nullptr;
    bool m_terminal = false;
    bool m_paused = false;
    QString m_ai, m_local;
    QList<int> m_registered;
    QQuickWindow *m_win = nullptr;
};

Platform *Platform::create(QObject *parent) { return new WindowsPlatform(parent); }

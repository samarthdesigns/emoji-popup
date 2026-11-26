// Linux (KDE Plasma 6, Wayland): layer-shell overlay with KWin blur, shortcuts through the
// GlobalShortcuts portal (keys changed through KDE's kglobalaccel), text read via accessibility
// or select-all + copy through the RemoteDesktop portal's virtual keyboard.
#include "../../app/platform.h"
#include "focus.h"
#include "hotkey.h"
#include "paster.h"
#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusInterface>
#include <QDBusVariant>
#include <QDir>
#include <QFile>
#include <QKeySequence>
#include <QPainterPath>
#include <QProcess>
#include <QQuickWindow>
#include <QRegion>
#include <QRegularExpression>
#include <QStandardPaths>
#include <KWindowEffects>
#include <LayerShellQt/Window>
#include <cstdio>
#include <fcntl.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include <linux/input.h>

namespace {

const char *kComponent = "emoji-popup";
const char *kAiId = "open-popup";
const char *kLocalId = "open-popup-local";

// D-Bus face of the running copy, so the launcher (a second launch) can reach it.
class AppService : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "dev.emojipopup.App")
public:
    explicit AppService(Platform *p) : m_p(p) {}
    QString activeClass, activeCaption;   // app in front, reported by a small KWin script
public slots:
    Q_SCRIPTABLE void SetActiveWindow(const QString &cls, const QString &caption) {
        if (cls == "emoji-popup") return;   // ignore our own popup
        activeClass = cls.toLower(); activeCaption = caption;
    }
    Q_SCRIPTABLE QString ActiveWindow() { return activeClass + " | " + activeCaption; }   // for testing
    Q_SCRIPTABLE QString State() { return m_p->stateProbe ? m_p->stateProbe() : QString(); }   // for testing
    Q_SCRIPTABLE void ShowSettings() { emit m_p->settingsRequested(); }
    Q_SCRIPTABLE void ShowPopup() { emit m_p->popupRequested(); }
    Q_SCRIPTABLE void ClosePopup() { emit m_p->closeRequested(); }
    Q_SCRIPTABLE void Pick(int i) { emit m_p->pickRequested(i); }   // testing: choose emoji 1-3
private:
    Platform *m_p;
};

// KDE: a tiny KWin script tells us which app is in front, so terminals are never sent Ctrl+C.
void trackActiveWindow() {
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    QDir().mkpath(dir);
    const QString path = dir + "/active-window.js";
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) return;
    f.write(R"(function report(w) {
    if (!w) return;
    callDBus("dev.emojipopup.App", "/", "dev.emojipopup.App", "SetActiveWindow", String(w.resourceClass || ""), String(w.caption || ""));
}
workspace.windowActivated.connect(report);
workspace.windowActivated.connect(function (w) { if (w) w.captionChanged.connect(function () { if (workspace.activeWindow === w) report(w); }); });
report(workspace.activeWindow);
)");
    f.close();
    QDBusInterface kwin("org.kde.KWin", "/Scripting", "org.kde.kwin.Scripting", QDBusConnection::sessionBus());
    if (!kwin.isValid()) return;
    kwin.call("unloadScript", QStringLiteral("emoji-popup-active"));
    kwin.call("loadScript", path, QStringLiteral("emoji-popup-active"));
    kwin.call("start");
}

// Physical keyboard check (needs read access to /dev/input, i.e. the "input" group).
int physicalKeysHeld() {
    int readable = 0;
    const QStringList devs = QDir("/dev/input").entryList({"event*"}, QDir::System);
    for (const QString &d : devs) {
        const int fd = ::open(("/dev/input/" + d).toLocal8Bit().constData(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (fd < 0) continue;
        unsigned char caps[KEY_MAX / 8 + 1] = {}, state[KEY_MAX / 8 + 1] = {};
        const bool keyboard = ioctl(fd, EVIOCGBIT(EV_KEY, sizeof caps), caps) >= 0 && (caps[KEY_A / 8] & (1 << (KEY_A % 8)));
        const bool ok = keyboard && ioctl(fd, EVIOCGKEY(sizeof state), state) >= 0;
        ::close(fd);
        if (!ok) continue;
        ++readable;
        for (int k = KEY_ESC; k <= KEY_MICMUTE; ++k)   // any key: modifiers, F7, J…
            if (state[k / 8] & (1 << (k % 8))) return 1;
    }
    return readable ? 0 : -1;
}

bool isTerminal(const QString &cls) {
    static const QStringList t{"konsole", "org.kde.konsole", "yakuake", "alacritty", "kitty", "foot", "footclient",
        "org.wezfurlong.wezterm", "wezterm", "gnome-terminal-server", "org.gnome.terminal", "org.gnome.ptyxis",
        "com.mitchellh.ghostty", "ghostty", "xterm", "uxterm", "tilix", "terminator", "st", "urxvt", "rio",
        "dev.warp.warp", "org.codeberg.dnkl.foot", "io.elementary.terminal", "xfce4-terminal", "mate-terminal"};
    return t.contains(cls);
}

// kglobalaccel over busctl: its a(ai) arguments are awkward to marshal with QtDBus.
QString busctl(const QStringList &args) {
    QProcess p;
    p.start("busctl", QStringList{"--user", "call", "org.kde.kglobalaccel", "/kglobalaccel", "org.kde.KGlobalAccel"} + args);
    if (!p.waitForFinished(2000) || p.exitCode() != 0) return {};
    return QString::fromUtf8(p.readAllStandardOutput()).trimmed();
}
QStringList actionArgs(const char *id) {
    return {"4", kComponent, id, "Emoji Popup",
            QString(id) == kAiId ? "Suggest emojis for the current text" : "Suggest emojis on this computer only (no AI)"};
}
int keyCode(const QString &portable) {
    const QKeySequence s = QKeySequence::fromString(portable, QKeySequence::PortableText);
    return s.isEmpty() ? 0 : s[0].toCombined();
}
// "F7" -> "F7", "Meta+Shift+J" -> "LOGO+SHIFT+j" (the portal's preferred_trigger format)
QString portalTrigger(const QString &portable) {
    if (portable.isEmpty()) return {};
    QStringList parts = portable.split('+');
    QString key = parts.takeLast();
    QStringList out;
    for (const QString &m : parts)
        out << (m == "Meta" ? "LOGO" : m == "Ctrl" ? "CTRL" : m.toUpper());
    out << (key.size() == 1 ? key.toLower() : key);
    return out.join('+');
}

class LinuxPlatform : public Platform {
public:
    explicit LinuxPlatform(QObject *parent) : Platform(parent), m_service(this), m_hotkey("emoji-popup") {
        QObject::connect(&m_hotkey, &PortalHotkey::activated, this, &Platform::activated);
        QObject::connect(&m_hotkey, &PortalHotkey::ready, [](const QString &t) {
            std::fprintf(stderr, "hotkey ready: %s\n", qPrintable(t.isEmpty() ? QStringLiteral("(not set yet)") : t)); });
        QObject::connect(&m_hotkey, &PortalHotkey::failed, [](const QString &w) { std::fprintf(stderr, "hotkey failed: %s\n", qPrintable(w)); });
        QObject::connect(&m_paster, &Paster::failed, [](const QString &w) { std::fprintf(stderr, "paste: %s\n", qPrintable(w)); });
    }
    QString name() override { return "linux"; }

    bool claimSingleInstance(const QStringList &args) override {
        auto bus = QDBusConnection::sessionBus();
        if (!bus.registerService("dev.emojipopup.App")) {
            QDBusInterface other("dev.emojipopup.App", "/", "dev.emojipopup.App", bus);
            other.call(args.contains("--popup") ? "ShowPopup" : "ShowSettings");
            return false;
        }
        bus.registerObject("/", &m_service, QDBusConnection::ExportScriptableSlots);
        return true;
    }

    void start(const QString &ai, const QString &local) override {
        auto bus = QDBusConnection::sessionBus();
        // Let apps expose their text fields on the accessibility bus.
        QDBusInterface a11y("org.a11y.Bus", "/org/a11y/bus", "org.freedesktop.DBus.Properties", bus);
        a11y.call("Set", "org.a11y.Status", "IsEnabled", QVariant::fromValue(QDBusVariant(true)));
        Focus::start();
        trackActiveWindow();
        m_hotkey.start(portalTrigger(ai), portalTrigger(local));
        m_paster.start();
    }

    QStringList defaultShortcuts() override { return {"F7", "F6"}; }

    QStringList shortcuts() override {
        QStringList out;
        for (const char *id : {kAiId, kLocalId}) {
            const QString r = busctl(QStringList{"shortcutKeys", "as"} + actionArgs(id));
            // "a(ai) 1 4 16777270 0 0 0" -> first key of the first sequence
            const QStringList f = r.split(' ', Qt::SkipEmptyParts);
            const int code = f.size() >= 4 && f[1] != "0" ? f[3].toInt() : 0;
            out << (code ? QKeySequence(QKeyCombination::fromCombined(code)).toString(QKeySequence::PortableText) : QString());
        }
        return out;
    }

    QString setShortcuts(const QString &ai, const QString &local) override {
        const QList<QPair<const char *, QString>> wanted{{kAiId, ai}, {kLocalId, local}};
        for (const auto &[id, seq] : wanted) {           // check first, change nothing on a clash
            const int code = keyCode(seq);
            if (!code) continue;
            const QString free = busctl({"isGlobalShortcutAvailable", "is", QString::number(code), kComponent});
            if (free.endsWith("false")) {
                const QString who = busctl({"getGlobalShortcutsByKey", "i", QString::number(code)});
                const QStringList q = [&] { QStringList l; auto it = QRegularExpression("\"([^\"]*)\"").globalMatch(who);
                                           while (it.hasNext()) l << it.next().captured(1); return l; }();
                // Six strings per owner: action id, action name, component id, component name, context id, context name.
                QString owner;
                for (int i = 0; i + 3 < q.size(); i += 6)
                    if (q[i + 2] != kComponent) { owner = q[i + 3]; break; }
                if (owner.isEmpty() && q.size() >= 4) continue;   // only this app has it: fine to reuse or swap
                if (owner.isEmpty()) owner = QStringLiteral("another shortcut");
                return QKeySequence(code).toString(QKeySequence::NativeText) + " is already used by " + owner;
            }
        }
        for (const auto &[id, seq] : wanted) {
            const int code = keyCode(seq);
            QStringList a = QStringList{"setForeignShortcutKeys", "asa(ai)"} + actionArgs(id);
            if (code) a << "1" << "4" << QString::number(code) << "0" << "0" << "0";
            else a << "0";
            busctl(a);
        }
        return {};
    }

    void pauseShortcuts(bool paused) override {   // what KDE's own key recorder does
        if (paused == m_paused) return;
        m_paused = paused;
        busctl({"blockGlobalShortcuts", "b", paused ? "true" : "false"});
    }

    void prepareOverlay(QQuickWindow *w) override {
        m_win = w;
        if (auto *ls = LayerShellQt::Window::get(w)) {
            ls->setScope("emoji-popup");
            ls->setLayer(LayerShellQt::Window::LayerOverlay);
            ls->setAnchors({LayerShellQt::Window::AnchorTop | LayerShellQt::Window::AnchorBottom |
                            LayerShellQt::Window::AnchorLeft | LayerShellQt::Window::AnchorRight});
            ls->setExclusiveZone(-1);
            ls->setKeyboardInteractivity(LayerShellQt::Window::KeyboardInteractivityExclusive);
            ls->setWantsToBeOnActiveScreen(true);   // the screen with the mouse
        }
        QObject::connect(w, &QWindow::visibleChanged, this, [this](bool v) { if (!v) pauseShortcuts(false); });
    }
    void setKeyboard(QQuickWindow *w, bool take) {
        if (auto *ls = LayerShellQt::Window::get(w)) {
            ls->setKeyboardInteractivity(take ? LayerShellQt::Window::KeyboardInteractivityExclusive
                                              : LayerShellQt::Window::KeyboardInteractivityNone);
            w->requestUpdate();   // applied with the next surface commit
        }
    }
    void showOverlay(QQuickWindow *w, bool take) override {
        m_lastRegion = QRegion();
        setKeyboard(w, take);
        w->showFullScreen();
    }
    void takeKeyboard(QQuickWindow *w) override { setKeyboard(w, true); }
    bool systemBlur() override { return true; }
    bool closesOnDeactivate() override { return false; }   // clicks outside land on the overlay itself

    // Keep KWin's blur region glued to the card while it scales in and out.
    void overlayFrame(QQuickWindow *w) override {
        const QRectF r = w->property("glassRect").toRectF();
        const qreal radius = w->property("glassRadius").toReal();
        const bool on = w->property("glassOpacity").toReal() > 0.05 && r.isValid();
        QRegion region;
        if (on) { QPainterPath p; p.addRoundedRect(r, radius, radius); region = QRegion(p.toFillPolygon().toPolygon()); }
        if (region == m_lastRegion) return;
        m_lastRegion = region;
        KWindowEffects::enableBlurBehind(w, on, region);
        w->requestUpdate();
    }

    void beginCapture(bool *have, QString *text) override {
        m_field = Focus::current();
        if (isTerminal(m_service.activeClass)) m_field.terminal = true;
        std::fprintf(stderr, "popup: app=%s field=%d password=%d terminal=%d\n", qPrintable(m_service.activeClass),
                     m_field.found, m_field.password, m_field.terminal);
        *have = m_field.found;
        *text = m_field.password ? QString() : m_field.text;
        if (*have) m_paster.rememberClipboard();
    }
    bool targetIsTerminal() override { return m_field.terminal; }
    bool canSendKeys() override { return m_paster.ready(); }
    int keysHeld() override { return physicalKeysHeld(); }
    void captureText(std::function<void(QString)> done) override { m_paster.captureByCopy(std::move(done)); }
    void insertEmoji(const QString &e) override { m_paster.paste(e, m_field.terminal); }

    void setAutostart(bool on) override {
        const QString dir = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + "/autostart";
        const QString path = dir + "/emoji-popup.desktop";
        if (!on) { QFile::remove(path); return; }
        QDir().mkpath(dir);
        QFile f(path);
        if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) return;
        f.write(QStringLiteral("[Desktop Entry]\nType=Application\nName=Emoji Popup\nExec=%1\nIcon=emoji-popup\n"
                               "X-KDE-autostart-phase=2\nNoDisplay=true\n")
                    .arg(QCoreApplication::applicationFilePath()).toUtf8());
    }

private:
    AppService m_service;
    PortalHotkey m_hotkey;
    Paster m_paster;
    FocusedField m_field;
    QQuickWindow *m_win = nullptr;
    QRegion m_lastRegion;
    bool m_paused = false;
};

} // namespace

Platform *Platform::create(QObject *parent) { return new LinuxPlatform(parent); }
#include "linux.moc"

#include <QRandomGenerator>
#include <QThread>
#include <QElapsedTimer>
#include <cstdio>
#include <memory>
#include "paster.h"
#include <QDBusConnection>
#include <QDBusInterface>
#include <QDBusReply>
#include <QDir>
#include <QFile>
#include <QProcess>
#include <QStandardPaths>
#include <QTimer>
#include <cstdio>

static const char *kSvc = "org.freedesktop.portal.Desktop";
static const char *kPath = "/org/freedesktop/portal/desktop";
static const char *kIface = "org.freedesktop.portal.RemoteDesktop";
enum { KEY_LEFTCTRL = 29, KEY_LEFTSHIFT = 42, KEY_RIGHTSHIFT = 54, KEY_C = 46, KEY_V = 47, KEY_HOME = 102, KEY_RIGHT = 106, KEY_SEMICOLON = 39, KEY_APOSTROPHE = 40, KEY_A = 30, KEY_END = 107, KEY_J = 36, KEY_LEFTMETA = 125 };

static QString tokenFile() {
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + "/emoji-popup/keyboard-token";
}

Paster::Paster(QObject *parent) : QObject(parent) {}

void Paster::request(const QString &method, const QVariantList &args, const char *slot) {
    QDBusInterface rd(kSvc, kPath, kIface, QDBusConnection::sessionBus());
    QDBusReply<QDBusObjectPath> r = rd.callWithArgumentList(QDBus::Block, method, args);
    if (!r.isValid()) { emit failed(r.error().message()); return; }
    QDBusConnection::sessionBus().connect(kSvc, r.value().path(), "org.freedesktop.portal.Request", "Response", this, slot);
}

void Paster::start() {
    request("CreateSession", {QVariantMap{{"handle_token", QString("emoji_rd%1").arg(++m_token)},
                                          {"session_handle_token", QString("emoji_rd_session")}}},
            SLOT(onCreate(uint, QVariantMap)));
}

void Paster::onCreate(uint code, const QVariantMap &r) {
    if (code != 0) { emit failed("keyboard session refused"); return; }
    m_session = QDBusObjectPath(r.value("session_handle").toString());
    QVariantMap opts{{"handle_token", QString("emoji_rd%1").arg(++m_token)},
                     {"types", uint(1)},            // keyboard only
                     {"persist_mode", uint(2)}};    // remember until revoked
    QFile f(tokenFile());
    if (f.open(QIODevice::ReadOnly)) opts["restore_token"] = QString::fromUtf8(f.readAll()).trimmed();
    request("SelectDevices", {QVariant::fromValue(m_session), opts}, SLOT(onSelect(uint, QVariantMap)));
}

void Paster::onSelect(uint code, const QVariantMap &) {
    if (code != 0) { emit failed("keyboard access refused"); return; }
    request("Start", {QVariant::fromValue(m_session), QString(),
                      QVariantMap{{"handle_token", QString("emoji_rd%1").arg(++m_token)}}},
            SLOT(onStart(uint, QVariantMap)));
}

void Paster::onStart(uint code, const QVariantMap &r) {
    if (code != 0) { emit failed("keyboard access not allowed"); return; }
    m_started = true;
    const QString tok = r.value("restore_token").toString();
    if (!tok.isEmpty()) {
        QDir().mkpath(QFileInfo(tokenFile()).path());
        QFile f(tokenFile());
        if (f.open(QIODevice::WriteOnly)) { f.write(tok.toUtf8()); f.setPermissions(QFile::ReadOwner | QFile::WriteOwner); }
    }
    std::fprintf(stderr, "keyboard ready\n");
}

void Paster::key(int code, bool down) {
    QDBusInterface rd(kSvc, kPath, kIface, QDBusConnection::sessionBus());
    rd.call(QDBus::NoBlock, "NotifyKeyboardKeycode", QVariant::fromValue(m_session), QVariantMap{}, code, uint(down ? 1 : 0));
}

QByteArray Paster::readClipboard(bool *ok) {
    QProcess p;
    p.start("wl-paste", {"--no-newline", "--type", "text"});
    *ok = p.waitForFinished(300) && p.exitCode() == 0;
    if (!*ok) { p.kill(); return {}; }
    return p.readAllStandardOutput();
}

void Paster::writeClipboard(const QByteArray &data) {
    auto *p = new QProcess(this);
    connect(p, &QProcess::finished, p, &QObject::deleteLater);
    p->start("wl-copy", {"--type", "text/plain;charset=utf-8"});
    p->write(data); p->closeWriteChannel();
}

void Paster::rememberClipboard() { m_savedClip = readClipboard(&m_hasSavedClip); }

// Presses keys one by one with a short gap; Chromium/Electron apps drop keys sent in one burst.
void Paster::pressSequence(const QList<QPair<int, bool>> &seq, std::function<void()> then, int gapMs) {
    auto i = std::make_shared<int>(0);
    auto *t = new QTimer(this);
    connect(t, &QTimer::timeout, this, [this, t, i, seq, then] {
        if (*i < seq.size()) { key(seq[*i].first, seq[*i].second); ++*i; return; }
        t->stop(); t->deleteLater(); then();
    });
    t->start(gapMs);
}

void Paster::captureByCopy(std::function<void(QString)> done) {
    if (!ready()) { done({}); return; }
    bool had = false;
    const QByteArray before = readClipboard(&had);
    m_savedClip = before; m_hasSavedClip = had;           // what to restore after pasting
    attemptCopy(1, [this, had, before, done](const QString &text) {
        if (had) writeClipboard(before);
        done(text);
    });
}

void Paster::attemptCopy(int attempt, std::function<void(QString)> done) {
    // Put a one-off marker on the clipboard (emptying it doesn't work: KDE's clipboard history
    // puts the last text straight back). Any text other than the marker is from this copy.
    const QByteArray marker = "\xE2\x81\xA3emoji-popup-" + QByteArray::number(QRandomGenerator::global()->generate64(), 16);
    { QProcess w; w.start("wl-copy", {"--type", "text/plain;charset=utf-8"}); w.write(marker); w.closeWriteChannel(); w.waitForFinished(500); }
    for (int i = 0; i < 20; ++i) {                     // wait until the marker is really there
        bool ok = false; if (readClipboard(&ok) == marker) break;
        QThread::msleep(10);
    }
    const QList<QPair<int, bool>> seq{
        {KEY_LEFTSHIFT, false}, {KEY_RIGHTSHIFT, false}, {KEY_LEFTCTRL, false}, {KEY_LEFTMETA, false},   // hotkey leftovers
        {KEY_LEFTCTRL, true}, {KEY_A, true}, {KEY_A, false},            // select all text in the box
        {KEY_C, true}, {KEY_C, false}, {KEY_LEFTCTRL, false}};
    pressSequence(seq, [this, attempt, done, marker] {
        // Apps fill the clipboard within ~50 ms; check every 40 ms, briefly.
        auto *t = new QTimer(this);
        auto tries = std::make_shared<int>(0);
        auto clock = std::make_shared<QElapsedTimer>(); clock->start();
        connect(t, &QTimer::timeout, this, [this, t, tries, clock, attempt, done, marker] {
            bool ok = false;
            const QByteArray after = readClipboard(&ok);
            const bool got = ok && after != marker && !after.trimmed().isEmpty();
            if (!got && ++*tries < (attempt == 1 ? 8 : 10)) return;   // ~0.3 s, then ~0.4 s: an empty box must not stall the popup
            t->stop(); t->deleteLater();
            std::fprintf(stderr, "copy: attempt %d %s after %lld ms\n", attempt, got ? "got text" : "empty",
                         (long long)clock->elapsed());
            if (!got && attempt < 2) {                 // try once more, slower
                QTimer::singleShot(80, this, [this, done] { attemptCopy(2, done); });
                return;
            }
            // drop the selection and park the caret at the very end of the text
            const QString text = got ? QString::fromUtf8(after).right(500) : QString();
            pressSequence({{KEY_LEFTCTRL, true}, {KEY_END, true}, {KEY_END, false}, {KEY_LEFTCTRL, false}},
                          [done, text] { done(text); });
        });
        t->start(40);
    }, attempt == 1 ? 8 : 25);
}

// Adds the emoji at the end of the text box and leaves it on the clipboard.
void Paster::paste(const QString &emoji, bool terminal) {
    { QProcess w; w.start("wl-copy", {"--type", "text/plain;charset=utf-8"}); w.write(emoji.toUtf8()); w.closeWriteChannel(); w.waitForFinished(500); }
    m_hasSavedClip = false;                               // the emoji stays on the clipboard
    if (!ready()) { emit failed("no keyboard access; emoji left on the clipboard"); return; }
    QList<QPair<int, bool>> seq;
    if (!terminal) seq << qMakePair(int(KEY_LEFTCTRL), true) << qMakePair(int(KEY_END), true)
                       << qMakePair(int(KEY_END), false) << qMakePair(int(KEY_LEFTCTRL), false);
    seq << qMakePair(int(KEY_LEFTCTRL), true);
    if (terminal) seq << qMakePair(int(KEY_LEFTSHIFT), true);
    seq << qMakePair(int(KEY_V), true) << qMakePair(int(KEY_V), false);
    if (terminal) seq << qMakePair(int(KEY_LEFTSHIFT), false);
    seq << qMakePair(int(KEY_LEFTCTRL), false);
    // give focus a moment to return to the app before typing
    QTimer::singleShot(160, this, [this, seq] { pressSequence(seq, [] { std::fprintf(stderr, "paste: done\n"); }); });
}

void Paster::selfTestHotkey(bool) {   // dev only: hold Meta+Shift+J for 400 ms
    key(KEY_LEFTMETA, true); key(KEY_LEFTSHIFT, true); key(KEY_J, true);
    QTimer::singleShot(400, this, [this] { key(KEY_J, false); key(KEY_LEFTSHIFT, false); key(KEY_LEFTMETA, false); });
}

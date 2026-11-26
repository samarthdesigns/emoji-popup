// Emoji Popup: background app with two global shortcuts. The shortcut shows the popup at once,
// reads the text box underneath (select all + copy), fills the popup with it and asks the AI
// (or the built-in word list) for three emojis. Picking one adds it at the end of the text box
// and leaves it on the clipboard. First launch opens a setup card in the same popup.
// AI, keys and history live in the shared Rust core; OS specifics in platform/<os>/.
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickWindow>
#include <QQuickItem>
#include <QTimer>
#include <QElapsedTimer>
#include <QJsonDocument>
#include <QJsonObject>
#include <QThreadPool>
#include <QPointer>
#include <QKeySequence>
#include <QDesktopServices>
#include <QUrl>
#include <QIcon>
#include <memory>
#include <cstdio>
#include "core.h"
#include "platform.h"

static QJsonObject callCore(char *raw) {
    QJsonObject o = QJsonDocument::fromJson(QByteArray(raw)).object();
    ec_free(raw);
    return o;
}

// Runs a blocking core call off the UI thread and hands the JSON back on it.
template <typename Fn, typename Done>
static void async(QObject *ctx, Fn fn, Done done) {
    QPointer<QObject> guard(ctx);
    QThreadPool::globalInstance()->start([guard, fn, done] {
        QJsonObject r = callCore(fn());
        QMetaObject::invokeMethod(guard.data(), [guard, done, r] { if (guard) done(r); }, Qt::QueuedConnection);
    });
}

class Brain : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString platform READ platformName CONSTANT)
public:
    explicit Brain(Platform *p) : m_p(p) {}
    QString context;
    bool localOnly = false;   // opened with the local-only shortcut
    int requestId = 0;
    std::function<void()> onSetupFinished, onShowSetup;
    QString platformName() const { return m_p->name(); }

    // ---- popup ----
    Q_INVOKABLE void suggest(const QString &vibe) {
        const int id = ++requestId;
        const QByteArray c = context.toUtf8(), v = vibe.toUtf8();
        const bool l = localOnly;
        async(this, [c, v, l] { return ec_suggest(c.constData(), v.constData(), l); }, [this, id](const QJsonObject &r) {
            if (id != requestId) return;   // a newer request replaced this one
            if (r.contains("error")) {
                emit problem(r["error"].toString());
                emit suggestions(topList());
            } else {
                if (r.contains("note")) emit problem(r["note"].toString());
                emit suggestions(r["emojis"].toVariant().toStringList());
            }
        });
    }
    Q_INVOKABLE QStringList topList() { return callCore(ec_top())["emojis"].toVariant().toStringList(); }
    Q_INVOKABLE bool aiReady() { return ec_ready(); }

    // ---- settings ----
    Q_INVOKABLE QVariantMap settings() { return callCore(ec_settings_get()).toVariantMap(); }
    Q_INVOKABLE void save(const QVariantMap &s) {
        const QByteArray j = QJsonDocument(QJsonObject::fromVariantMap(s)).toJson(QJsonDocument::Compact);
        const QJsonObject r = callCore(ec_settings_set(j.constData()));
        if (s.contains("autostart")) m_p->setAutostart(s.value("autostart").toBool());
        emit settingsChanged();
        if (r.contains("error")) { emit tested(r.toVariantMap()); return; }
        if (s.contains("key") || s.contains("provider") || s.contains("ollama_url")) test();
    }
    Q_INVOKABLE void test() {
        async(this, [] { return ec_test(); }, [this](const QJsonObject &r) { emit tested(r.toVariantMap()); });
    }
    Q_INVOKABLE void openUrl(const QString &u) { QDesktopServices::openUrl(QUrl(u)); }
    Q_INVOKABLE void quit() { QGuiApplication::quit(); }

    // ---- shortcuts ----
    Q_INVOKABLE QStringList shortcuts() {
        QStringList s = m_p->shortcuts();
        while (s.size() < 2) s << QString();
        return s;
    }
    Q_INVOKABLE QStringList defaultShortcuts() { return m_p->defaultShortcuts(); }
    // Human text for a portable shortcut: "F7", "Meta+Shift+J", "⌘⇧J" on a Mac.
    Q_INVOKABLE QString shortcutText(const QString &portable) {
        if (portable.isEmpty()) return QStringLiteral("Not set");
        QString t = QKeySequence::fromString(portable, QKeySequence::PortableText).toString(QKeySequence::NativeText);
        if (m_p->name() == "windows") t.replace("Meta", "Win");
        return t.replace("+", " + ");
    }
    // A key press while recording: {"seq": portable} when usable, {"error": why}, or {} to keep waiting.
    Q_INVOKABLE QVariantMap recordKey(int key, int modifiers) {
        static const QList<int> modKeys{Qt::Key_Shift, Qt::Key_Control, Qt::Key_Meta, Qt::Key_Alt, Qt::Key_AltGr,
                                        Qt::Key_Super_L, Qt::Key_Super_R, Qt::Key_CapsLock, Qt::Key_NumLock, 0,
                                        Qt::Key_unknown, Qt::Key_Hyper_L, Qt::Key_Hyper_R};
        if (modKeys.contains(key)) return {};
        const auto mods = Qt::KeyboardModifiers(modifiers) & (Qt::ShiftModifier | Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier);
        const bool fkey = key >= Qt::Key_F1 && key <= Qt::Key_F35;
        const bool solo = fkey || key == Qt::Key_Pause || key == Qt::Key_ScrollLock || key == Qt::Key_Insert;
        if (!solo && !(mods & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier)))
            return {{"error", m_p->name() == "macos" ? "Add ⌘, ⌥ or ⌃ — or use an F key"
                                                     : "Add Ctrl, Alt or Meta — or use an F key"}};
        const QString seq = QKeySequence(QKeyCombination(mods, Qt::Key(key))).toString(QKeySequence::PortableText);
        if (seq.isEmpty()) return {{"error", "That key can't be used"}};
        return {{"seq", seq}};
    }
    Q_INVOKABLE void pauseShortcuts(bool p) { m_p->pauseShortcuts(p); }
    Q_INVOKABLE QString saveShortcuts(const QString &ai, const QString &local) {
        if (!ai.isEmpty() && ai == local) return QStringLiteral("The two shortcuts need different keys");
        const QString err = m_p->setShortcuts(ai, local);
        if (err.isEmpty()) save({{"shortcut_ai", ai}, {"shortcut_local", local}});
        return err;
    }

    // ---- first run ----
    Q_INVOKABLE bool needsPermission() { return m_p->needsPermission(); }
    Q_INVOKABLE void requestPermission() { m_p->requestPermission(); }
    Q_INVOKABLE void finishSetup() {
        save({{"onboarded", true}, {"autostart", settings().value("autostart", true).toBool()}});
        if (onSetupFinished) onSetupFinished();
    }
    Q_INVOKABLE void runSetup() { if (onShowSetup) onShowSetup(); }

signals:
    void suggestions(const QStringList &list);
    void problem(const QString &why);
    void tested(const QVariantMap &result);
    void settingsChanged();
private:
    Platform *m_p;
};

int main(int argc, char **argv) {
    if (qEnvironmentVariableIsEmpty("QT_QUICK_CONTROLS_STYLE")) {
#if defined(Q_OS_WIN)
        qputenv("QT_QUICK_CONTROLS_STYLE", "FluentWinUI3");
#elif defined(Q_OS_MACOS)
        qputenv("QT_QUICK_CONTROLS_STYLE", "macOS");
#else
        qputenv("QT_QUICK_CONTROLS_STYLE", "org.kde.desktop");
#endif
    }
#ifndef Q_OS_LINUX
    QQuickWindow::setDefaultAlphaBuffer(true);   // the overlay is see-through around the card
#endif
    QGuiApplication app(argc, argv);
    app.setApplicationName("emoji-popup");
    app.setOrganizationName("emoji-popup");
    app.setApplicationDisplayName("Emoji Popup");
    app.setDesktopFileName("emoji-popup");
    app.setWindowIcon(QIcon(":/packaging/emoji-popup.png"));
    app.setQuitOnLastWindowClosed(false);
    const QStringList args = app.arguments();

    Platform *platform = Platform::create(&app);
    if (!platform->claimSingleInstance(args)) return 0;   // the running copy took over

    Brain brain(platform);
    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty("brain", &brain);
    engine.rootContext()->setContextProperty("platformBlur", platform->systemBlur());
#if defined(Q_OS_WIN)
    engine.rootContext()->setContextProperty("emojiFamily", QStringLiteral("Segoe UI Emoji"));
#elif defined(Q_OS_MACOS)
    engine.rootContext()->setContextProperty("emojiFamily", QStringLiteral("Apple Color Emoji"));
#else
    engine.rootContext()->setContextProperty("emojiFamily", QStringLiteral("Noto Color Emoji"));
#endif
    engine.load(QUrl("qrc:/app/qml/Host.qml"));
    if (engine.rootObjects().isEmpty()) return 1;
    auto *win = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
    if (qEnvironmentVariableIsSet("EMOJI_DEBUG_FOCUS")) {
        QObject::connect(win, &QQuickWindow::activeFocusItemChanged, win, [win] { auto *i = win->activeFocusItem(); qInfo() << "focus ->" << i << (i ? i->objectName() : QString()); });
        QObject::connect(win, &QWindow::activeChanged, win, [win] { qInfo() << "window active" << win->isActive(); });
    }
    platform->prepareOverlay(win);
    QObject::connect(win, &QQuickWindow::frameSwapped, win, [=] { platform->overlayFrame(win); }, Qt::QueuedConnection);

    bool earlyShown = false, opening = false;
    platform->stateProbe = [win] {
        if (!win->isVisible()) return QStringLiteral("hidden");
        if (!win->property("setupMode").toBool()) return QStringLiteral("popup");
        QObject *setup = win->findChild<QObject *>("setup");
        return "setup:" + (setup ? setup->property("step").toString() : QString());
    };
    auto theme = [&] { win->setProperty("themeMode", brain.settings().value("theme").toString()); };

    // Shown the instant the shortcut fires, without the keyboard, so the app underneath still
    // gets our select-all + copy. present() hands the popup the keyboard afterwards.
    auto showEarly = [&] {
        theme();
        platform->showOverlay(win, false);
        QMetaObject::invokeMethod(win, "openPopup", Q_ARG(QVariant, QVariant(QStringList())), Q_ARG(QVariant, QString()));
        earlyShown = true;
    };
    // Text in the box: suggestions from it (AI or the built-in word list). Empty box: usual emojis.
    // The box's text goes into the popup's own field, so what's searched is always visible and editable.
    auto present = [&] {
        const QString text = brain.context.simplified();   // one line: line breaks become spaces
        brain.context.clear();
        const bool hasText = !text.isEmpty();
        const QVariant initial = hasText ? QVariant(QStringList()) : QVariant(brain.topList());
        if (earlyShown) {
            earlyShown = false;
            if (!win->isVisible()) return;                  // closed while we were reading
            platform->takeKeyboard(win);
            QMetaObject::invokeMethod(win, "fillPopup", Q_ARG(QVariant, initial), Q_ARG(QVariant, text));
        } else {
            theme();
            platform->showOverlay(win, true);
            QMetaObject::invokeMethod(win, "openPopup", Q_ARG(QVariant, initial), Q_ARG(QVariant, text));
        }
        if (hasText) brain.suggest(text);
    };
    auto showSetup = [&] {
        if (opening) return;
        theme();
        platform->showOverlay(win, true);
        QMetaObject::invokeMethod(win, "openSetup");
    };
    brain.onShowSetup = showSetup;

    auto showPopup = [&](bool localOnly) {
        if (win->isVisible() || opening) return;
        if (!brain.settings().value("onboarded").toBool()) { showSetup(); return; }
        brain.localOnly = localOnly;
        brain.requestId++;
        std::fprintf(stderr, "popup: mode=%s\n", localOnly ? "local" : "ai");
        bool have = false;
        QString text;
        platform->beginCapture(&have, &text);
        brain.context = text;
        // Can't read the box directly: copy it. Never in a terminal (Ctrl+C would stop the program).
        if (have || platform->targetIsTerminal() || !platform->canSendKeys()) { present(); return; }
        opening = true;
        showEarly();
        // Copy only once the shortcut's keys are up, or held keys mix into our select-all + copy.
        auto *poll = new QTimer(&app);
        auto started = std::make_shared<QElapsedTimer>(); started->start();
        const qint64 delayMs = brain.settings().value("popup_delay_ms").toLongLong();   // Settings → Popup delay
        QObject::connect(poll, &QTimer::timeout, &app, [&, poll, started, delayMs] {
            const int held = platform->keysHeld();
            const qint64 ms = started->elapsed();
            const bool waiting = held == 1 || (held == -1 && ms < 350);
            if ((waiting && ms < 4000) || ms < delayMs) return;
            poll->stop(); poll->deleteLater();
            std::fprintf(stderr, "popup: keys up after %lld ms (keyboard check %s)\n", (long long)ms,
                         held == -1 ? "unavailable" : "ok");
            QTimer::singleShot(50, &app, [&, started] {
                platform->captureText([&, started](const QString &t) {
                    opening = false;
                    brain.context = t;
                    std::fprintf(stderr, "popup: copied chars=%lld, popup opens %lld ms after shortcut\n",
                                 (long long)t.size(), (long long)started->elapsed());
                    present();
                });
            });
        });
        poll->start(10);
    };

    QObject::connect(win, SIGNAL(finished()), win, SLOT(hide()));
    QObject::connect(&brain, &Brain::problem, [](const QString &w) { std::fprintf(stderr, "ai: %s\n", qPrintable(w)); });
    // Windows / macOS: clicking another app closes the popup (setup stays open: it sends you to links).
    QObject::connect(win, &QQuickWindow::activeChanged, win, [&] {
        if (!win->isActive() && win->isVisible() && !earlyShown && !opening && platform->closesOnDeactivate()
            && !win->property("setupMode").toBool())
            QMetaObject::invokeMethod(win, "closePopup");
    });

    // emoji chosen -> overlay hides -> paste into the app that had focus
    QObject::connect(win, &QQuickWindow::visibleChanged, [&](bool visible) {
        if (visible) return;
        const QString e = win->property("pendingEmoji").toString();
        if (e.isEmpty()) return;
        win->setProperty("pendingEmoji", QString());
        ec_record(e.toUtf8().constData());
        platform->insertEmoji(e);
    });

    // Settings window, created on first use
    QPointer<QQuickWindow> settingsWin;
    auto showSettings = [&] {
        if (!brain.settings().value("onboarded").toBool()) { showSetup(); return; }
        if (!settingsWin) {
            engine.load(QUrl("qrc:/app/qml/Settings.qml"));
            settingsWin = qobject_cast<QQuickWindow *>(engine.rootObjects().last());
        }
        if (!settingsWin) return;
        settingsWin->show();
        settingsWin->raise();
        settingsWin->requestActivate();
    };
    brain.onSetupFinished = [&] { if (settingsWin && settingsWin->isVisible()) settingsWin->raise(); };

    QObject::connect(platform, &Platform::activated, win, showPopup);
    QObject::connect(platform, &Platform::settingsRequested, &app, showSettings);
    QObject::connect(platform, &Platform::popupRequested, &app, [&] { showPopup(false); });
    QObject::connect(platform, &Platform::closeRequested, &app, [&] { QMetaObject::invokeMethod(win, "closePopup"); });
    QObject::connect(platform, &Platform::pickRequested, &app,
                     [&](int i) { QMetaObject::invokeMethod(win, "pickEmoji", Q_ARG(QVariant, i - 1)); });

    const QVariantMap s = brain.settings();
    const QStringList d = platform->defaultShortcuts();
    platform->start(s.value("shortcut_ai").toString().isEmpty() ? d.value(0) : s.value("shortcut_ai").toString(),
                    s.value("shortcut_local").toString().isEmpty() ? d.value(1) : s.value("shortcut_local").toString());

    if (!s.value("onboarded").toBool()) QTimer::singleShot(600, &app, showSetup);   // first launch
    else if (args.contains("--settings")) showSettings();
    else if (args.contains("--popup")) showPopup(false);
    return app.exec();
}
#include "main.moc"

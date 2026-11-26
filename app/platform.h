// What each operating system has to provide. The shared app (main.cpp) drives the popup flow;
// platform/<os>/ implements shortcuts, the overlay window, reading the text box and typing the emoji.
// Shortcuts are passed as portable QKeySequence text: "F7", "Meta+Shift+J", "Ctrl+Alt+E"
// (on macOS Qt's "Ctrl" is ⌘ Command and "Meta" is ⌃ Control).
#pragma once
#include <QObject>
#include <QString>
#include <QStringList>
#include <functional>

class QQuickWindow;

class Platform : public QObject {
    Q_OBJECT
public:
    using QObject::QObject;
    static Platform *create(QObject *parent);

    // false when another copy is already running; it has been told to show settings (or the popup).
    virtual bool claimSingleInstance(const QStringList &args) = 0;
    virtual void start(const QString &aiKeys, const QString &localKeys) = 0;
    virtual QStringList defaultShortcuts() = 0;                       // {ai, local}
    // Applies new shortcuts. Returns "" or a short reason they couldn't be used.
    virtual QString setShortcuts(const QString &ai, const QString &local) = 0;
    virtual QStringList shortcuts() = 0;                              // what is bound right now
    virtual void pauseShortcuts(bool paused) = 0;                     // while recording new keys

    virtual void prepareOverlay(QQuickWindow *w) = 0;
    virtual void showOverlay(QQuickWindow *w, bool takeKeyboard) = 0;  // full screen, screen with the mouse
    virtual void takeKeyboard(QQuickWindow *w) = 0;                    // after an early show without focus
    virtual void overlayFrame(QQuickWindow *) {}                       // every frame (Linux: KWin blur)
    virtual bool systemBlur() { return false; }
    virtual bool closesOnDeactivate() { return true; }

    // The app the person was typing in, captured when the shortcut fires.
    // Fills text when it can be read directly (Linux accessibility); otherwise captureText copies it.
    virtual void beginCapture(bool *haveText, QString *text) = 0;
    virtual bool targetIsTerminal() = 0;
    virtual bool canSendKeys() = 0;
    virtual int keysHeld() = 0;                                        // 1 held, 0 all up, -1 can't tell
    virtual void captureText(std::function<void(QString)> done) = 0;   // select all + copy, caret to end
    virtual void insertEmoji(const QString &emoji) = 0;               // clipboard + paste at the end

    virtual void setAutostart(bool on) = 0;
    virtual bool needsPermission() { return false; }                   // macOS: Accessibility
    virtual void requestPermission() {}
    virtual QString name() = 0;                                        // linux | windows | macos
    std::function<QString()> stateProbe;                               // testing: "hidden" | "popup" | "setup:<step>"

signals:
    void activated(bool localOnly);
    void settingsRequested();
    void popupRequested();
    void closeRequested();     // testing hooks (Linux D-Bus)
    void pickRequested(int index);
};

// Puts the chosen emoji into the app the person was typing in:
// clipboard -> simulated Ctrl+V through the desktop's RemoteDesktop portal -> clipboard restored.
#pragma once
#include <QObject>
#include <QDBusObjectPath>
#include <QVariantMap>
#include <functional>

class Paster : public QObject {
    Q_OBJECT
public:
    explicit Paster(QObject *parent = nullptr);
    void start();                                    // asks once for keyboard permission, then remembered
    void rememberClipboard();                        // call when the popup opens
    void paste(const QString &emoji, bool terminal); // call right after the popup hides
    // Fallback text read for apps without accessibility: select to start, copy, put the caret back.
    void captureByCopy(std::function<void(QString)> done);
    void selfTestHotkey(bool local);
    bool ready() const { return !m_session.path().isEmpty() && m_started; }
signals:
    void failed(const QString &why);
private slots:
    void onCreate(uint code, const QVariantMap &r);
    void onSelect(uint code, const QVariantMap &r);
    void onStart(uint code, const QVariantMap &r);
private:
    void key(int code, bool down);
    void pressSequence(const QList<QPair<int, bool>> &seq, std::function<void()> then, int gapMs = 8);
    void attemptCopy(int attempt, std::function<void(QString)> done);
    static QByteArray readClipboard(bool *ok);
    void writeClipboard(const QByteArray &data);
    void request(const QString &method, const QVariantList &args, const char *slot);
    QDBusObjectPath m_session;
    bool m_started = false;
    int m_token = 0;
    QByteArray m_savedClip;
    bool m_hasSavedClip = false;
};

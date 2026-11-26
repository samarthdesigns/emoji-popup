// Global hotkey through the desktop portal (works on Wayland; KDE shows a one-time confirm dialog).
#pragma once
#include <QObject>
#include <QDBusObjectPath>
#include <QVariantMap>

class PortalHotkey : public QObject {
    Q_OBJECT
public:
    explicit PortalHotkey(QString appId, QObject *parent = nullptr);
    void start(const QString &aiTrigger, const QString &localTrigger);
    bool held = false;                    // shortcut keys still down
signals:
    void activated(bool localOnly);
    void released();
    void ready(const QString &trigger);   // trigger the user actually has bound
    void failed(const QString &why);
private slots:
    void onCreateResponse(uint code, const QVariantMap &results);
    void onBindResponse(uint code, const QVariantMap &results);
    void onActivated(const QDBusObjectPath &session, const QString &id, qulonglong ts, const QVariantMap &opts);
    void onDeactivated(const QDBusObjectPath &session, const QString &id, qulonglong ts, const QVariantMap &opts);
private:
    QString waitOnRequest(const QDBusObjectPath &req, const char *slot);
    QString m_appId, m_trigger, m_localTrigger;
    QDBusObjectPath m_session;
    int m_token = 0;
};

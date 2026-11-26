#include "hotkey.h"
#include <QDBusConnection>
#include <QDBusInterface>
#include <QDBusMetaType>
#include <QDBusReply>
#include <QDBusArgument>

static const char *kSvc = "org.freedesktop.portal.Desktop";
static const char *kPath = "/org/freedesktop/portal/desktop";
static const char *kIface = "org.freedesktop.portal.GlobalShortcuts";
static const char *kShortcutId = "open-popup";
static const char *kLocalId = "open-popup-local";

struct Shortcut { QString id; QVariantMap opts; };
Q_DECLARE_METATYPE(Shortcut)
QDBusArgument &operator<<(QDBusArgument &a, const Shortcut &s) { a.beginStructure(); a << s.id << s.opts; a.endStructure(); return a; }
const QDBusArgument &operator>>(const QDBusArgument &a, Shortcut &s) { a.beginStructure(); a >> s.id >> s.opts; a.endStructure(); return a; }

PortalHotkey::PortalHotkey(QString appId, QObject *parent) : QObject(parent), m_appId(std::move(appId)) {
    qDBusRegisterMetaType<Shortcut>();
    qDBusRegisterMetaType<QList<Shortcut>>();
}

QString PortalHotkey::waitOnRequest(const QDBusObjectPath &req, const char *slot) {
    QDBusConnection::sessionBus().connect(kSvc, req.path(), "org.freedesktop.portal.Request", "Response", this, slot);
    return req.path();
}

void PortalHotkey::start(const QString &aiTrigger, const QString &localTrigger) {
    m_trigger = aiTrigger; m_localTrigger = localTrigger;
    auto bus = QDBusConnection::sessionBus();
    // Host (non-sandboxed) apps tell the portal who they are first.
    QDBusInterface reg(kSvc, kPath, "org.freedesktop.host.portal.Registry", bus);
    reg.call("Register", m_appId, QVariantMap{});

    QDBusInterface gs(kSvc, kPath, kIface, bus);
    QDBusReply<QDBusObjectPath> r = gs.call("CreateSession", QVariantMap{
        {"handle_token", QString("emoji_req%1").arg(++m_token)},
        {"session_handle_token", QString("emoji_session")}});
    if (!r.isValid()) { emit failed(r.error().message()); return; }
    waitOnRequest(r.value(), SLOT(onCreateResponse(uint, QVariantMap)));
    bus.connect(kSvc, kPath, kIface, "Activated", this,
                SLOT(onActivated(QDBusObjectPath, QString, qulonglong, QVariantMap)));
    bus.connect(kSvc, kPath, kIface, "Deactivated", this,
                SLOT(onDeactivated(QDBusObjectPath, QString, qulonglong, QVariantMap)));
}

void PortalHotkey::onCreateResponse(uint code, const QVariantMap &results) {
    if (code != 0) { emit failed("session refused"); return; }
    m_session = QDBusObjectPath(results.value("session_handle").toString());
    QList<Shortcut> list{{kShortcutId, {{"description", QString("Suggest emojis for the current text")},
                                        {"preferred_trigger", m_trigger}}},
                         {kLocalId, {{"description", QString("Suggest emojis on this computer only (no AI)")}}}};
    if (!m_localTrigger.isEmpty()) list[1].opts["preferred_trigger"] = m_localTrigger;
    QDBusInterface gs(kSvc, kPath, kIface, QDBusConnection::sessionBus());
    QDBusReply<QDBusObjectPath> r = gs.call("BindShortcuts", QVariant::fromValue(m_session),
                                            QVariant::fromValue(list), QString(),
                                            QVariantMap{{"handle_token", QString("emoji_req%1").arg(++m_token)}});
    if (!r.isValid()) { emit failed(r.error().message()); return; }
    waitOnRequest(r.value(), SLOT(onBindResponse(uint, QVariantMap)));
}

void PortalHotkey::onBindResponse(uint code, const QVariantMap &results) {
    if (code != 0) { emit failed("shortcut not approved"); return; }
    QString bound;
    const auto arg = results.value("shortcuts").value<QDBusArgument>();
    QList<Shortcut> got; arg >> got;
    for (const auto &s : got) {
        if (s.id == kShortcutId) bound = "AI: " + s.opts.value("trigger_description").toString() + bound;
        if (s.id == kLocalId) bound += " | local: " + s.opts.value("trigger_description").toString();
    }
    emit ready(bound);
}

void PortalHotkey::onActivated(const QDBusObjectPath &session, const QString &id, qulonglong, const QVariantMap &) {
    if (session.path() == m_session.path() && (id == kShortcutId || id == kLocalId)) { held = true; emit activated(id == kLocalId); }
}

void PortalHotkey::onDeactivated(const QDBusObjectPath &session, const QString &id, qulonglong, const QVariantMap &) {
    if (session.path() == m_session.path() && (id == kShortcutId || id == kLocalId)) { held = false; emit released(); }
}

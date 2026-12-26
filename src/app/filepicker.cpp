#include "filepicker.h"
#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QFile>
#include <QUrl>

static const QString kService = QStringLiteral("org.freedesktop.portal.Desktop");
static const QString kRequest = QStringLiteral("org.freedesktop.portal.Request");

FilePicker::FilePicker(QObject *parent) : QObject(parent) {}

void FilePicker::listen(const QString &path)
{
    if (path == m_request) return;
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!m_request.isEmpty()) bus.disconnect(kService, m_request, kRequest, QStringLiteral("Response"), this, SLOT(onResponse(uint, QVariantMap)));
    m_request = path;
    if (!path.isEmpty()) bus.connect(kService, path, kRequest, QStringLiteral("Response"), this, SLOT(onResponse(uint, QVariantMap)));
}

void FilePicker::finish()
{
    m_kind.clear();
    listen(QString());
}

void FilePicker::open(const QString &kind, const QString &title, const QString &folder, const QString &name)
{
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!m_kind.isEmpty()) {
        bus.asyncCall(QDBusMessage::createMethodCall(kService, m_request, kRequest, QStringLiteral("Close")));
        finish();
    }
    if (!bus.isConnected()) { emit unavailable(kind); return; }

    // The answer comes as a signal on a path both sides can work out beforehand, so listening
    // can start before asking.
    const int serial = ++m_serial;
    const QString token = QStringLiteral("editori%1_%2").arg(QCoreApplication::applicationPid()).arg(serial);
    QString sender = bus.baseService().mid(1);
    sender.replace(QLatin1Char('.'), QLatin1Char('_'));
    m_kind = kind;
    listen(QStringLiteral("/org/freedesktop/portal/desktop/request/%1/%2").arg(sender, token));

    QVariantMap options{{QStringLiteral("handle_token"), token}, {QStringLiteral("modal"), true}};
    if (kind == QLatin1String("folder") || kind == QLatin1String("clone")) options.insert(QStringLiteral("directory"), true);
    if (!folder.isEmpty()) options.insert(QStringLiteral("current_folder"), QFile::encodeName(folder) + '\0');
    if (kind == QLatin1String("save") && !name.isEmpty()) options.insert(QStringLiteral("current_name"), name);
    QDBusMessage call = QDBusMessage::createMethodCall(kService, QStringLiteral("/org/freedesktop/portal/desktop"),
                                                       QStringLiteral("org.freedesktop.portal.FileChooser"),
                                                       kind == QLatin1String("save") ? QStringLiteral("SaveFile") : QStringLiteral("OpenFile"));
    call << QString() << title << options;
    auto *w = new QDBusPendingCallWatcher(bus.asyncCall(call), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, w, serial, kind] {
        w->deleteLater();
        if (serial != m_serial || m_kind.isEmpty()) return;   // replaced or already answered
        const QDBusPendingReply<QDBusObjectPath> reply = *w;
        if (reply.isError()) {   // no portal, or none that picks files
            finish();
            emit unavailable(kind);
            return;
        }
        listen(reply.value().path());   // old portals choose their own path
    });
}

void FilePicker::onResponse(uint code, const QVariantMap &results)
{
    if (m_kind.isEmpty()) return;
    const QString kind = m_kind;
    finish();
    if (code == 1) { emit cancelled(kind); return; }
    const QUrl url(results.value(QStringLiteral("uris")).toStringList().value(0));
    if (code == 0 && url.isLocalFile()) emit picked(kind, url.toLocalFile());
    else if (code == 0) emit cancelled(kind);   // somewhere that isn't a local file
    else emit unavailable(kind);                // the picker broke down
}

#include "moc_filepicker.cpp"

#pragma once
#include <QObject>
#include <QString>
#include <QVariantMap>

// The desktop's own file picker, through xdg-desktop-portal, so whichever picker the user has
// set up there (Kansio, for one) is used. If there is no portal, unavailable() asks the UI to
// show Qt's dialog instead.
class FilePicker : public QObject {
    Q_OBJECT
public:
    explicit FilePicker(QObject *parent = nullptr);

    // kind: "folder", "clone" (a folder to clone into), "file" or "save". A new request replaces one still open.
    Q_INVOKABLE void open(const QString &kind, const QString &title, const QString &folder, const QString &name = {});

signals:
    void picked(const QString &kind, const QString &path);
    void cancelled(const QString &kind);
    void unavailable(const QString &kind);

private slots:
    void onResponse(uint code, const QVariantMap &results);

private:
    void listen(const QString &path);
    void finish();

    QString m_kind;      // of the open request; empty when there's none
    QString m_request;   // its object path
    int m_serial = 0;
};

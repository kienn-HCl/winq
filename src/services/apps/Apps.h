#pragma once

#include <QObject>
#include <QVariant>
#include <QtQml/qqmlregistration.h>

namespace winq {

// Installed applications (Win32 and Store) as listed in the Start menu's "All apps"
// (the AppsFolder shell folder), with launching (FR-8 `Apps`).
//   Apps.apps          [{ id, name, icon }]   id: AppsFolder parsing name (AUMID for Store apps)
//   Apps.launch(id)
//   Image { source: app.icon; sourceSize: Qt.size(32, 32); asynchronous: true }
class Apps : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(QVariantList apps READ apps NOTIFY appsChanged)
    Q_PROPERTY(bool loading READ loading NOTIFY loadingChanged)

public:
    explicit Apps(QObject *parent = nullptr);

    QVariantList apps() const { return m_apps; }
    bool loading() const { return m_loading; }

    // Re-read the list in the background (cheap to call when a launcher opens).
    Q_INVOKABLE void refresh();
    Q_INVOKABLE bool launch(const QString &id);

    void applyResult(quint64 generation, const QVariantList &apps);

signals:
    void appsChanged();
    void loadingChanged();
    void launched(const QString &id);

private:
    QVariantList m_apps;
    quint64 m_generation = 0;
    bool m_loading = false;
};

}  // namespace winq

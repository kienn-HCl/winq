#pragma once

#include <QObject>
#include <QQmlParserStatus>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

namespace winq {

// Keeps the values of the properties declared on it across hot reloads (FR-2.3).
//   PersistentProperties {
//       id: ui
//       reloadableId: "ui"
//       property bool menuOpen: false
//       property string query: ""
//   }
// Values are taken from the previous generation's instance with the same reloadableId.
// Object references are not carried over (they belong to the old generation).
class PersistentProperties : public QObject, public QQmlParserStatus
{
    Q_OBJECT
    QML_ELEMENT
    Q_INTERFACES(QQmlParserStatus)
    Q_PROPERTY(QString reloadableId READ reloadableId WRITE setReloadableId NOTIFY reloadableIdChanged)

public:
    explicit PersistentProperties(QObject *parent = nullptr);
    ~PersistentProperties() override;

    QString reloadableId() const { return m_id; }
    void setReloadableId(const QString &id);

    void classBegin() override {}
    void componentComplete() override;

signals:
    void reloadableIdChanged();
    // Values from the previous generation were applied.
    void loaded();

private:
    QVariantMap snapshot() const;
    void apply(const QVariantMap &values);

    QString m_id;
};

}  // namespace winq

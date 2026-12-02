#pragma once

#include <QList>
#include <QObject>
#include <QPointer>
#include <QRect>
#include <QScreen>
#include <QtQml/qqmlregistration.h>

namespace winq {

// One monitor, as seen from QML. Geometry is in logical (device-independent) pixels.
class ShellScreen : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("ShellScreen is provided by Screens")
    Q_PROPERTY(QString name READ name CONSTANT)
    Q_PROPERTY(QString model READ model CONSTANT)
    Q_PROPERTY(QRect geometry READ geometry NOTIFY geometryChanged)
    Q_PROPERTY(QRect workArea READ workArea NOTIFY workAreaChanged)
    Q_PROPERTY(int x READ x NOTIFY geometryChanged)
    Q_PROPERTY(int y READ y NOTIFY geometryChanged)
    Q_PROPERTY(int width READ width NOTIFY geometryChanged)
    Q_PROPERTY(int height READ height NOTIFY geometryChanged)
    Q_PROPERTY(qreal devicePixelRatio READ devicePixelRatio NOTIFY devicePixelRatioChanged)
    Q_PROPERTY(bool primary READ isPrimary NOTIFY primaryChanged)

public:
    ShellScreen(QScreen *screen, QObject *parent);

    QScreen *screen() const { return m_screen; }
    QString name() const;
    QString model() const;
    QRect geometry() const;
    QRect workArea() const;
    int x() const { return geometry().x(); }
    int y() const { return geometry().y(); }
    int width() const { return geometry().width(); }
    int height() const { return geometry().height(); }
    qreal devicePixelRatio() const;
    bool isPrimary() const;

signals:
    void geometryChanged();
    void workAreaChanged();
    void devicePixelRatioChanged();
    void primaryChanged();

private:
    QPointer<QScreen> m_screen;
};

// Singleton list of monitors. Follows monitors being plugged and unplugged.
class Screens : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(QList<ShellScreen *> all READ all NOTIFY allChanged)
    Q_PROPERTY(ShellScreen *primary READ primary NOTIFY primaryChanged)

public:
    explicit Screens(QObject *parent = nullptr);

    QList<ShellScreen *> all() const { return m_screens; }
    ShellScreen *primary() const;

signals:
    void allChanged();
    void primaryChanged();

private:
    void addScreen(QScreen *screen);
    void removeScreen(QScreen *screen);

    QList<ShellScreen *> m_screens;
};

}  // namespace winq

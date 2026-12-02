#pragma once

#include <QColor>
#include <QObject>
#include <QUrl>
#include <QtQml/qqmlregistration.h>

#include <memory>

namespace winq {

class HiddenWindow;

// Windows personalization: accent colors, light/dark, transparency effects, wallpaper.
// Refreshed on WM_SETTINGCHANGE (ImmersiveColorSet, wallpaper changes).
class SystemTheme : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(QColor accent READ accent NOTIFY changed)
    Q_PROPERTY(QColor accentLight1 READ accentLight1 NOTIFY changed)
    Q_PROPERTY(QColor accentLight2 READ accentLight2 NOTIFY changed)
    Q_PROPERTY(QColor accentLight3 READ accentLight3 NOTIFY changed)
    Q_PROPERTY(QColor accentDark1 READ accentDark1 NOTIFY changed)
    Q_PROPERTY(QColor accentDark2 READ accentDark2 NOTIFY changed)
    Q_PROPERTY(QColor accentDark3 READ accentDark3 NOTIFY changed)
    Q_PROPERTY(bool darkMode READ darkMode NOTIFY changed)
    Q_PROPERTY(bool systemDarkMode READ systemDarkMode NOTIFY changed)
    Q_PROPERTY(bool transparencyEffects READ transparencyEffects NOTIFY changed)
    Q_PROPERTY(QString wallpaper READ wallpaper NOTIFY changed)
    Q_PROPERTY(QUrl wallpaperUrl READ wallpaperUrl NOTIFY changed)

public:
    explicit SystemTheme(QObject *parent = nullptr);
    ~SystemTheme() override;

    QColor accent() const { return m_accent[0]; }
    QColor accentLight1() const { return m_accent[1]; }
    QColor accentLight2() const { return m_accent[2]; }
    QColor accentLight3() const { return m_accent[3]; }
    QColor accentDark1() const { return m_accent[4]; }
    QColor accentDark2() const { return m_accent[5]; }
    QColor accentDark3() const { return m_accent[6]; }
    bool darkMode() const { return m_darkMode; }  // apps
    bool systemDarkMode() const { return m_systemDarkMode; }  // taskbar / Start
    bool transparencyEffects() const { return m_transparency; }
    QString wallpaper() const { return m_wallpaper; }
    QUrl wallpaperUrl() const { return m_wallpaper.isEmpty() ? QUrl() : QUrl::fromLocalFile(m_wallpaper); }

signals:
    void changed();

private:
    void refresh();

    std::unique_ptr<HiddenWindow> m_window;
    QColor m_accent[7];
    bool m_darkMode = false;
    bool m_systemDarkMode = false;
    bool m_transparency = true;
    QString m_wallpaper;
};

}  // namespace winq

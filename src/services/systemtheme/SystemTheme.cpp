// WinRT headers first: Qt's keyword macros (signals/slots/emit) must not leak into them.
#include <unknwn.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.UI.ViewManagement.h>

#include "SystemTheme.h"

#include "HiddenWindow.h"

#include <QSettings>
#include <QDebug>

namespace winq {

namespace {

namespace vm = winrt::Windows::UI::ViewManagement;

QColor toQColor(winrt::Windows::UI::Color c)
{
    return QColor(c.R, c.G, c.B, c.A);
}

}  // namespace

SystemTheme::SystemTheme(QObject *parent)
    : QObject(parent)
{
    m_window = std::make_unique<HiddenWindow>([this](UINT message, WPARAM, LPARAM) {
        if (message == WM_SETTINGCHANGE || message == WM_DWMCOLORIZATIONCOLORCHANGED)
            refresh();
    });
    refresh();
}

SystemTheme::~SystemTheme() = default;

void SystemTheme::refresh()
{
    try {
        const vm::UISettings settings;
        const vm::UIColorType types[] = {vm::UIColorType::Accent,      vm::UIColorType::AccentLight1,
                                         vm::UIColorType::AccentLight2, vm::UIColorType::AccentLight3,
                                         vm::UIColorType::AccentDark1,  vm::UIColorType::AccentDark2,
                                         vm::UIColorType::AccentDark3};
        for (int i = 0; i < 7; ++i)
            m_accent[i] = toQColor(settings.GetColorValue(types[i]));
        m_transparency = settings.AdvancedEffectsEnabled();
    } catch (const winrt::hresult_error &e) {
        qWarning().noquote() << "SystemTheme: UISettings failed:" << QString::fromWCharArray(e.message().c_str());
    }

    const QSettings personalize(
        QStringLiteral("HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize"),
        QSettings::NativeFormat);
    m_darkMode = personalize.value(QStringLiteral("AppsUseLightTheme"), 1).toInt() == 0;
    m_systemDarkMode = personalize.value(QStringLiteral("SystemUsesLightTheme"), 1).toInt() == 0;

    wchar_t path[MAX_PATH * 2] = {};
    m_wallpaper = SystemParametersInfoW(SPI_GETDESKWALLPAPER, UINT(std::size(path)), path, 0)
                      ? QString::fromWCharArray(path)
                      : QString();
    emit changed();
}

}  // namespace winq

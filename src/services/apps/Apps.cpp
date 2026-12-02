#include "Apps.h"

#include "Threading.h"

#include <QDebug>
#include <QPointer>
#include <QRegularExpression>
#include <QUrl>

#include <thread>

#include <windows.h>
#include <objbase.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>

namespace winq {

namespace {

QString displayName(IShellItem *item, SIGDN form)
{
    LPWSTR name = nullptr;
    if (FAILED(item->GetDisplayName(form, &name)))
        return {};
    QString result = QString::fromWCharArray(name);
    CoTaskMemFree(name);
    return result;
}

// Start menu entries that are documents or uninstallers rather than apps.
bool isNoise(const QString &id, const QString &name)
{
    static const QRegularExpression docs(QStringLiteral("\\.(txt|chm|pdf|html?|url|rtf|ini|log)$"),
                                         QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression uninstall(QStringLiteral("uninstall|アンインストール"),
                                              QRegularExpression::CaseInsensitiveOption);
    return docs.match(id).hasMatch() || uninstall.match(name).hasMatch();
}

// Runs on a worker thread with its own COM apartment.
QVariantList enumerateApps()
{
    QVariantList out;
    IShellItem *folder = nullptr;
    if (FAILED(SHGetKnownFolderItem(FOLDERID_AppsFolder, KF_FLAG_DEFAULT, nullptr, IID_PPV_ARGS(&folder))))
        return out;
    IEnumShellItems *items = nullptr;
    if (SUCCEEDED(folder->BindToHandler(nullptr, BHID_EnumItems, IID_PPV_ARGS(&items)))) {
        IShellItem *item = nullptr;
        while (items->Next(1, &item, nullptr) == S_OK) {
            const QString name = displayName(item, SIGDN_NORMALDISPLAY);
            const QString id = displayName(item, SIGDN_PARENTRELATIVEPARSING);
            item->Release();
            if (id.isEmpty() || name.isEmpty() || isNoise(id, name))
                continue;
            const QString icon = QStringLiteral("image://icon/app/")
                                 + QString::fromLatin1(QUrl::toPercentEncoding(id));
            out.append(QVariantMap{{QStringLiteral("id"), id},
                                   {QStringLiteral("name"), name},
                                   {QStringLiteral("icon"), icon}});
        }
        items->Release();
    }
    folder->Release();
    std::sort(out.begin(), out.end(), [](const QVariant &a, const QVariant &b) {
        return a.toMap().value(QStringLiteral("name")).toString().localeAwareCompare(
                   b.toMap().value(QStringLiteral("name")).toString()) < 0;
    });
    return out;
}

}  // namespace

Apps::Apps(QObject *parent)
    : QObject(parent)
{
    refresh();
}

void Apps::refresh()
{
    const quint64 generation = ++m_generation;
    if (!m_loading) {
        m_loading = true;
        emit loadingChanged();
    }
    QPointer<Apps> self(this);
    std::thread([self, generation] {
        const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        QVariantList apps = enumerateApps();
        if (SUCCEEDED(com))
            CoUninitialize();
        postToGui(self, [generation, apps = std::move(apps)](Apps *a) { a->applyResult(generation, apps); });
    }).detach();
}

void Apps::applyResult(quint64 generation, const QVariantList &apps)
{
    if (generation != m_generation)
        return;  // a newer refresh is running
    m_loading = false;
    emit loadingChanged();
    // Usually nothing changed; don't make views rebuild (and lose their selection) for nothing.
    if (apps == m_apps)
        return;
    m_apps = apps;
    emit appsChanged();
}

bool Apps::launch(const QString &id)
{
    // The AppsFolder path launches Win32 shortcuts and Store apps alike.
    const QString target = QStringLiteral("shell:AppsFolder\\") + id;
    const auto result = reinterpret_cast<INT_PTR>(ShellExecuteW(nullptr, L"open", reinterpret_cast<LPCWSTR>(target.utf16()),
                                                                nullptr, nullptr, SW_SHOWNORMAL));
    if (result <= 32) {
        qWarning().noquote() << "Apps: failed to launch" << id << "error" << result;
        return false;
    }
    emit launched(id);
    return true;
}

}  // namespace winq

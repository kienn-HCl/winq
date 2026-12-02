#include "IconProvider.h"

#include <QCache>
#include <QMutex>
#include <QUrl>

#include <windows.h>
#include <objbase.h>
#include <shlobj.h>
#include <shobjidl.h>

namespace winq {

namespace {

QMutex g_cacheMutex;
QCache<QString, QImage> g_cache(512);

QImage shellItemIcon(const QString &parsingName, int size)
{
    IShellItemImageFactory *factory = nullptr;
    if (FAILED(SHCreateItemFromParsingName(reinterpret_cast<LPCWSTR>(parsingName.utf16()), nullptr,
                                           IID_PPV_ARGS(&factory))))
        return {};
    QImage image;
    HBITMAP bitmap = nullptr;
    if (SUCCEEDED(factory->GetImage(SIZE{size, size}, SIIGBF_ICONONLY | SIIGBF_BIGGERSIZEOK, &bitmap))) {
        image = QImage::fromHBITMAP(bitmap);
        DeleteObject(bitmap);
    }
    factory->Release();
    return image;
}

QImage windowIcon(const QString &hex)
{
    bool ok = false;
    const auto value = hex.startsWith(QLatin1String("0x")) ? hex.mid(2).toULongLong(&ok, 16) : hex.toULongLong(&ok);
    if (!ok)
        return {};
    const HWND hwnd = reinterpret_cast<HWND>(quintptr(value));
    DWORD_PTR icon = 0;
    if (!SendMessageTimeoutW(hwnd, WM_GETICON, ICON_BIG, 0, SMTO_ABORTIFHUNG, 200, &icon) || !icon)
        icon = GetClassLongPtrW(hwnd, GCLP_HICON);
    if (!icon)
        SendMessageTimeoutW(hwnd, WM_GETICON, ICON_SMALL2, 0, SMTO_ABORTIFHUNG, 200, &icon);
    return icon ? QImage::fromHICON(reinterpret_cast<HICON>(icon)) : QImage();
}

}  // namespace

IconProvider::IconProvider()
    : QQuickImageProvider(QQuickImageProvider::Image, QQuickImageProvider::ForceAsynchronousImageLoading)
{
}

QImage IconProvider::requestImage(const QString &id, QSize *size, const QSize &requestedSize)
{
    const int px = requestedSize.width() > 0 ? requestedSize.width() : 32;
    const QString key = id + QLatin1Char('@') + QString::number(px);
    {
        QMutexLocker lock(&g_cacheMutex);
        if (const QImage *cached = g_cache.object(key)) {
            *size = cached->size();
            return *cached;
        }
    }

    const qsizetype slash = id.indexOf(QLatin1Char('/'));
    const QString kind = id.left(slash);
    const QString arg = QUrl::fromPercentEncoding(id.mid(slash + 1).toUtf8());

    // Image provider threads come from a pool; give each request its own COM apartment.
    const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    QImage image;
    if (kind == QLatin1String("app"))
        image = shellItemIcon(QStringLiteral("shell:AppsFolder\\") + arg, px);
    else if (kind == QLatin1String("file"))
        image = shellItemIcon(QString(arg).replace(QLatin1Char('/'), QLatin1Char('\\')), px);
    else if (kind == QLatin1String("hwnd"))
        image = windowIcon(arg);
    if (SUCCEEDED(com))
        CoUninitialize();

    if (!image.isNull() && image.width() != px)
        image = image.scaled(px, px, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    if (!image.isNull()) {
        QMutexLocker lock(&g_cacheMutex);
        g_cache.insert(key, new QImage(image));
    }
    *size = image.size();
    return image;
}

}  // namespace winq

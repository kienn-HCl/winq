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

// The shell hands out 32-bit DIB sections whose rows run top-down for some icons and bottom-up
// for others; read the orientation from the section itself (QImage::fromHBITMAP flips some of
// them, e.g. Firefox).
QImage imageFromShellBitmap(HBITMAP bitmap)
{
    DIBSECTION ds{};
    if (GetObjectW(bitmap, sizeof(ds), &ds) != sizeof(ds) || ds.dsBm.bmBitsPixel != 32 || !ds.dsBm.bmBits)
        return QImage::fromHBITMAP(bitmap);
    const int w = ds.dsBm.bmWidth;
    const int h = qAbs(ds.dsBm.bmHeight);
    const bool bottomUp = ds.dsBmih.biHeight > 0;
    QImage image(w, h, QImage::Format_ARGB32_Premultiplied);
    const auto *bits = static_cast<const uchar *>(ds.dsBm.bmBits);
    bool anyAlpha = false;
    for (int y = 0; y < h; ++y) {
        const uchar *src = bits + qsizetype(bottomUp ? h - 1 - y : y) * ds.dsBm.bmWidthBytes;
        memcpy(image.scanLine(y), src, size_t(w) * 4);
        for (int x = 0; x < w && !anyAlpha; ++x)
            anyAlpha = src[x * 4 + 3] != 0;
    }
    // Icons without an alpha channel come with alpha 0 everywhere: treat them as opaque.
    if (!anyAlpha) {
        for (int y = 0; y < h; ++y) {
            auto *line = reinterpret_cast<QRgb *>(image.scanLine(y));
            for (int x = 0; x < w; ++x)
                line[x] |= 0xff000000u;
        }
    }
    return image;
}

QImage shellItemIcon(const QString &parsingName, int size)
{
    IShellItemImageFactory *factory = nullptr;
    if (FAILED(SHCreateItemFromParsingName(reinterpret_cast<LPCWSTR>(parsingName.utf16()), nullptr,
                                           IID_PPV_ARGS(&factory))))
        return {};
    QImage image;
    HBITMAP bitmap = nullptr;
    if (SUCCEEDED(factory->GetImage(SIZE{size, size}, SIIGBF_ICONONLY | SIIGBF_BIGGERSIZEOK, &bitmap))) {
        image = imageFromShellBitmap(bitmap);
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

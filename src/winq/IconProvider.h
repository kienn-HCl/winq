#pragma once

#include <QQuickImageProvider>

namespace winq {

// image://icon/<kind>/<id>  (FR-10). Use with `Image { asynchronous: true; sourceSize: ... }`.
//   image://icon/app/<AppsFolder parsing name>   apps from the Apps service (Win32 and Store)
//   image://icon/file/<absolute path>            files, executables, shortcuts
//   image://icon/hwnd/<0x...>                    a window's icon
// The id part may be percent-encoded. Size comes from sourceSize (default 32).
class IconProvider : public QQuickImageProvider
{
public:
    IconProvider();
    QImage requestImage(const QString &id, QSize *size, const QSize &requestedSize) override;
};

}  // namespace winq

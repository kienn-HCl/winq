#include "HiddenWindow.h"

namespace winq {

namespace {

constexpr wchar_t kClassName[] = L"WinqHiddenWindow";

void registerClassOnce()
{
    static const bool registered = [] {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = DefWindowProcW;  // replaced per window in WM_NCCREATE
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.lpszClassName = kClassName;
        return RegisterClassExW(&wc) != 0;
    }();
    (void)registered;
}

}  // namespace

HiddenWindow::HiddenWindow(Handler handler)
    : m_handler(std::move(handler))
{
    registerClassOnce();
    m_hwnd = CreateWindowExW(WS_EX_TOOLWINDOW, kClassName, L"winq", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr,
                             GetModuleHandleW(nullptr), nullptr);
    if (m_hwnd) {
        SetWindowLongPtrW(m_hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
        SetWindowLongPtrW(m_hwnd, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(&HiddenWindow::windowProc));
    }
}

HiddenWindow::~HiddenWindow()
{
    if (m_hwnd) {
        SetWindowLongPtrW(m_hwnd, GWLP_USERDATA, 0);
        DestroyWindow(m_hwnd);
    }
}

LRESULT CALLBACK HiddenWindow::windowProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam)
{
    auto *self = reinterpret_cast<HiddenWindow *>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (self && self->m_handler)
        self->m_handler(message, wParam, lParam);
    return DefWindowProcW(hwnd, message, wParam, lParam);
}

}  // namespace winq

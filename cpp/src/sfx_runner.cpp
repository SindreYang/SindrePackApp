#include "pack_core.hpp"

#include <windows.h>
#include <gdiplus.h>

#include <memory>

#pragma comment(lib, "gdiplus.lib")

namespace {

LRESULT CALLBACK splash_window_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    auto *image = reinterpret_cast<Gdiplus::Image *>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (message == WM_NCCREATE) {
        const auto *create = reinterpret_cast<const CREATESTRUCTW *>(lparam);
        SetWindowLongPtrW(window, GWLP_USERDATA,
                          reinterpret_cast<LONG_PTR>(create->lpCreateParams));
        return TRUE;
    }
    if (message == WM_PAINT && image != nullptr) {
        PAINTSTRUCT paint{};
        HDC dc = BeginPaint(window, &paint);
        Gdiplus::Graphics graphics(dc);
        graphics.DrawImage(image, 0, 0, image->GetWidth(), image->GetHeight());
        EndPaint(window, &paint);
        return 0;
    }
    if (message == WM_ERASEBKGND) return 1;
    return DefWindowProcW(window, message, wparam, lparam);
}

void show_splash(const std::filesystem::path &path, int seconds) {
    if (seconds <= 0) return;
    Gdiplus::GdiplusStartupInput startup_input{};
    ULONG_PTR token = 0;
    if (Gdiplus::GdiplusStartup(&token, &startup_input, nullptr) != Gdiplus::Ok) return;
    std::unique_ptr<Gdiplus::Image> image(new Gdiplus::Image(path.c_str()));
    if (image->GetLastStatus() != Gdiplus::Ok || image->GetWidth() == 0 || image->GetHeight() == 0) {
        Gdiplus::GdiplusShutdown(token);
        return;
    }
    static const wchar_t class_name[] = L"SindrePackSplashWindow";
    static bool registered = false;
    if (!registered) {
        WNDCLASSW klass{};
        klass.lpfnWndProc = splash_window_proc;
        klass.hInstance = GetModuleHandleW(nullptr);
        klass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        klass.lpszClassName = class_name;
        registered = RegisterClassW(&klass) != 0;
    }
    if (!registered) {
        Gdiplus::GdiplusShutdown(token);
        return;
    }
    const int width = static_cast<int>(image->GetWidth());
    const int height = static_cast<int>(image->GetHeight());
    const int left = (GetSystemMetrics(SM_CXSCREEN) - width) / 2;
    const int top = (GetSystemMetrics(SM_CYSCREEN) - height) / 2;
    HWND window = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, class_name, L"",
                                  WS_POPUP, left, top, width, height, nullptr, nullptr,
                                  GetModuleHandleW(nullptr), image.get());
    if (window != nullptr) {
        ShowWindow(window, SW_SHOWNOACTIVATE);
        UpdateWindow(window);
        const ULONGLONG deadline = GetTickCount64() + static_cast<ULONGLONG>(seconds) * 1000ull;
        MSG message{};
        while (GetTickCount64() < deadline) {
            while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
                if (message.message == WM_QUIT) break;
                TranslateMessage(&message);
                DispatchMessageW(&message);
            }
            Sleep(10);
        }
        DestroyWindow(window);
    }
    Gdiplus::GdiplusShutdown(token);
}

}  // namespace

int APIENTRY wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    sindre::pack::set_splash_callback(show_splash);
    int exit_code = 0;
    std::wstring error;
    if (!sindre::pack::try_run_embedded_sfx(exit_code, error)) return 1;
    if (!error.empty()) {
        MessageBoxW(nullptr, error.c_str(), L"单文件运行失败", MB_OK | MB_ICONERROR);
        return 1;
    }
    return exit_code;
}

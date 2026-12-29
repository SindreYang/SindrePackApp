#include "pack_core.hpp"

#include <windows.h>

int APIENTRY wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    int exit_code = 0;
    std::wstring error;
    if (!sindre::pack::try_run_embedded_sfx(exit_code, error)) return 1;
    if (!error.empty()) {
        MessageBoxW(nullptr, error.c_str(), L"单文件运行失败", MB_OK | MB_ICONERROR);
        return 1;
    }
    return exit_code;
}

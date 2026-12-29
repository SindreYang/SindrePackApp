#include "source_assets.hpp"
#include <windows.h>
#include <array>
#include <system_error>

namespace sindre::pack {
namespace {
std::filesystem::path module_path() {
    std::array<wchar_t, 32768> buffer{};
    const DWORD length = GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
    return length ? std::filesystem::path(buffer.data(), buffer.data() + length) : std::filesystem::path{};
}

bool regular(const std::filesystem::path& path) {
    std::error_code error;
    return std::filesystem::is_regular_file(path, error);
}
}

std::optional<SourceAssets> discover_source_assets() {
    const auto arch = L"x64";
    std::filesystem::path cursor = module_path().parent_path();
    for (int level = 0; level < 5 && !cursor.empty(); ++level) {
        const auto root = cursor / L"jexchan_source";
        const auto sfx = root / arch / L"7zsd_All.sfx";
        const auto seven_zip = root / arch / L"7z" / L"7z.exe";
        const auto seven_dll = root / arch / L"7z" / L"7z.dll";
        const auto setup = root / L"part" / L"setup.wcs";
        const auto mpress = root / L"part" / L"mpress.exe";
        const auto upx = root / L"part" / L"upx.exe";
        if (regular(sfx) && regular(seven_zip) && regular(seven_dll) && regular(setup)) {
            return SourceAssets{root, sfx, seven_zip, seven_dll, setup, mpress, upx};
        }
        cursor = cursor.parent_path();
    }
    const auto cwd_root = std::filesystem::current_path() / L"jexchan_source";
    const auto cwd_sfx = cwd_root / arch / L"7zsd_All.sfx";
    const auto cwd_7z = cwd_root / arch / L"7z" / L"7z.exe";
    const auto cwd_dll = cwd_root / arch / L"7z" / L"7z.dll";
    const auto cwd_setup = cwd_root / L"part" / L"setup.wcs";
    if (regular(cwd_sfx) && regular(cwd_7z) && regular(cwd_dll) && regular(cwd_setup)) {
        return SourceAssets{cwd_root, cwd_sfx, cwd_7z, cwd_dll, cwd_setup, cwd_root / L"part" / L"mpress.exe", cwd_root / L"part" / L"upx.exe"};
    }
    return std::nullopt;
}
}

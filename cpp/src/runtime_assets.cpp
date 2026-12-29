#include "runtime_assets.hpp"

#include <array>
#include <system_error>
#include <windows.h>

namespace sindre::pack {
namespace {

std::filesystem::path module_path()
{
    std::array<wchar_t, 32768> buffer{};
    const DWORD length = GetModuleFileNameW(nullptr, buffer.data(),
                                            static_cast<DWORD>(buffer.size()));
    return length ? std::filesystem::path(buffer.data(), buffer.data() + length)
                  : std::filesystem::path{};
}

bool regular(const std::filesystem::path& path)
{
    std::error_code error;
    return std::filesystem::is_regular_file(path, error);
}

std::optional<SourceAssets> from_runtime_root(const std::filesystem::path& root)
{
    const auto x64 = root / L"x64";
    const auto sfx = root / L"7zsd_All_x64.sfx";
    const auto seven_zip = x64 / L"7z.exe";
    const auto seven_dll = x64 / L"7z.dll";
    if (!regular(sfx) || !regular(seven_zip) || !regular(seven_dll)) return std::nullopt;
    return SourceAssets{root, sfx, seven_zip, seven_dll};
}

}  // namespace

std::optional<SourceAssets> discover_source_assets()
{
    std::filesystem::path cursor = module_path().parent_path();
    for (int level = 0; level < 6 && !cursor.empty(); ++level) {
        if (const auto assets = from_runtime_root(cursor / L"runtime")) return assets;
        cursor = cursor.parent_path();
    }
    return from_runtime_root(std::filesystem::current_path() / L"runtime");
}

}  // namespace sindre::pack


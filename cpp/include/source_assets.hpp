#pragma once
#include <filesystem>
#include <optional>

namespace sindre::pack {
struct SourceAssets {
    std::filesystem::path root;
    std::filesystem::path sfx_module;
    std::filesystem::path seven_zip_executable;
    std::filesystem::path seven_zip_library;
    std::filesystem::path setup_script;
    std::filesystem::path mpress;
    std::filesystem::path upx;
};

std::optional<SourceAssets> discover_source_assets();
}

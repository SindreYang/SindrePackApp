#pragma once

#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace sindre::pack {

enum class BackendKind {
    Sfx,
    EnigmaVirtualBox,
};

struct BackendCapabilities {
    bool writes_payload_to_disk_at_runtime;
    bool requires_external_tool;
    bool supports_virtual_files;
    bool supports_virtual_registry;
    bool supports_drivers;
};

struct PackRequest {
    std::filesystem::path source_dir;
    std::filesystem::path entry_point;
    std::filesystem::path entry_point_x86;
    std::filesystem::path entry_point_x64;
    std::filesystem::path output_exe;
    std::filesystem::path icon_path;
    std::wstring product_version;
    std::wstring compression;
    std::wstring kernel;
    std::wstring compression_level;
    std::wstring packer;
    std::wstring extract_path;
    std::wstring archive_password;
    std::wstring splash_path;
    std::wstring popup_url;
    std::wstring popup_text;
    int splash_seconds = 0;
    bool hidden_run = false;
    bool execute_entry = true;
    bool request_admin = false;
    bool run_at_startup = false;
    bool delete_release = true;
    bool self_delete = false;
    bool no_wait = false;
    bool allow_multiple = true;
    bool hide_release_dir = false;
    bool hide_release_files = false;
    bool overwrite = true;
    bool read_only = false;
    bool open_release_dir = false;
    bool create_shortcut = false;
    bool protect_modification = false;
    bool prohibit_extract = false;
    std::vector<std::wstring> forwarded_args;
};

using SplashCallback = void (*)(const std::filesystem::path &, int);

struct PackResult {
    bool ok;
    std::wstring error;
};

class PackBackend {
public:
    virtual ~PackBackend() = default;
    virtual BackendKind kind() const noexcept = 0;
    virtual BackendCapabilities capabilities() const noexcept = 0;
    virtual bool validate(const PackRequest& request, std::wstring& error) const = 0;
    virtual PackResult pack(const PackRequest& request) const = 0;
};

class SfxBackend final : public PackBackend {
public:
    BackendKind kind() const noexcept override;
    BackendCapabilities capabilities() const noexcept override;
    bool validate(const PackRequest& request, std::wstring& error) const override;
    PackResult pack(const PackRequest& request) const override;
};

class EnigmaBackend final : public PackBackend {
public:
    BackendKind kind() const noexcept override;
    BackendCapabilities capabilities() const noexcept override;
    bool validate(const PackRequest& request, std::wstring& error) const override;
    PackResult pack(const PackRequest& request) const override;
};

std::wstring architecture_status();
std::wstring backend_name(BackendKind kind);
std::filesystem::path bundled_enigma_console();
bool enigma_available() noexcept;
std::unique_ptr<PackBackend> make_backend(BackendKind kind);

// Returns false when this executable has no embedded SFX payload.  When it
// returns true, the payload was detected and either launched successfully or
// failed with a diagnostic in `error`.
bool try_run_embedded_sfx(int& exit_code, std::wstring& error);
void set_splash_callback(SplashCallback callback) noexcept;
void set_sfx_stub_path(const std::filesystem::path &path);

// Extracts a native SFRP2ZAR payload for the management window. The returned
// entry path is relative to `destination` and can be passed back to PackRequest
// when an existing single-file package is modified or recreated.
bool extract_sfx_payload(const std::filesystem::path& sfx,
                         const std::filesystem::path& destination,
                         std::wstring& entry,
                         std::wstring& archive_password,
                         std::wstring& error);

}  // namespace sindre::pack


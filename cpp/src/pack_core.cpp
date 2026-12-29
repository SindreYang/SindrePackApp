#include "pack_core.hpp"
#include "runtime_assets.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cwctype>
#include <cstring>
#include <fstream>
#include <limits>
#include <sstream>
#include <set>
#include <system_error>
#include <utility>
#include <vector>
#include <windows.h>
#include <shobjidl.h>
#include <shlobj.h>
#include <bcrypt.h>

#pragma comment(lib, "Bcrypt.lib")

namespace sindre::pack {
namespace {
constexpr char kArchiveMagic[8] = {'S','F','R','P','2','A','R','C'};
constexpr char kArchive7zMagic[8] = {'S','F','R','P','2','Z','A','R'};
constexpr char kFooterMagic[8] = {'S','F','R','P','2','F','T','R'};
constexpr std::uint32_t kVersion = 1;
constexpr std::uint32_t kArchive7zVersion = 3;
constexpr std::uint32_t kStoreRuntimeVersion = 2;
constexpr std::uint32_t kArchive7zArchVersion = 4;
constexpr std::uint32_t kArchive7zSplashVersion = 5;
constexpr std::uint32_t kStoreArchVersion = 3;
constexpr std::uint64_t kFooterSize = 40;
constexpr std::uint32_t kMaxFiles = 1000000;
constexpr std::uint32_t kMaxBytes = 1u << 20;
constexpr std::uint64_t kMax7zArchiveBytes = 4ull * 1024ull * 1024ull * 1024ull;
constexpr std::uint32_t kMaxExtractedFiles = 100000;
constexpr std::uint64_t kMaxExtractedBytes = 8ull * 1024ull * 1024ull * 1024ull;
constexpr DWORD k7zProcessTimeoutMs = 10u * 60u * 1000u;
constexpr WORD kSfxResourceId = 0x5346;
constexpr WORD k7zExeResourceId = 0x5347;
constexpr WORD k7zDllResourceId = 0x5344;
constexpr WORD k7zManifestResourceId = 0x534d;
constexpr WORD k7zNoticeResourceId = 0x534e;
constexpr std::uint64_t kMaxResourceBytes = 512ull * 1024ull * 1024ull;

struct FileItem { std::filesystem::path absolute; std::string relative; std::uint64_t size; };

std::filesystem::path g_embedded_7z_runtime;
std::filesystem::path g_sfx_stub_path;
SplashCallback g_splash_callback = nullptr;

// Runtime flags are shared by the portable store and 7-Zip payload formats.
// Keep bit 0/1/2 stable because older generated files already use them.
constexpr std::uint32_t kRunHidden = 1u;
constexpr std::uint32_t kRunNoWait = 2u;
constexpr std::uint32_t kRunShortcut = 4u;
constexpr std::uint32_t kRunAdmin = 8u;
constexpr std::uint32_t kRunOpenDirectory = 16u;
constexpr std::uint32_t kRunKeepRelease = 32u;
constexpr std::uint32_t kRunHideDirectory = 64u;
constexpr std::uint32_t kRunHideFiles = 128u;
constexpr std::uint32_t kRunSingleInstance = 256u;
constexpr std::uint32_t kRunSelfDelete = 512u;
constexpr std::uint32_t kRunStartup = 1024u;
constexpr std::uint32_t kRunSkipEntry = 2048u;
constexpr std::uint32_t kRunReadOnly = 4096u;
constexpr std::uint32_t kRunProtect = 8192u;
constexpr std::uint32_t kRunProhibitExtract = 16384u;

std::uint32_t runtime_flags_for(const PackRequest& request) {
    std::uint32_t flags = 0;
    if (request.hidden_run) flags |= kRunHidden;
    if (request.no_wait) flags |= kRunNoWait;
    if (request.create_shortcut) flags |= kRunShortcut;
    if (request.request_admin) flags |= kRunAdmin;
    if (request.open_release_dir) flags |= kRunOpenDirectory;
    if (!request.delete_release) flags |= kRunKeepRelease;
    if (request.hide_release_dir) flags |= kRunHideDirectory;
    if (request.hide_release_files) flags |= kRunHideFiles;
    if (!request.allow_multiple) flags |= kRunSingleInstance;
    if (request.self_delete) flags |= kRunSelfDelete;
    if (request.run_at_startup) flags |= kRunStartup;
    if (!request.execute_entry) flags |= kRunSkipEntry;
    if (request.read_only) flags |= kRunReadOnly;
    if (request.protect_modification) flags |= kRunProtect;
    if (request.prohibit_extract) flags |= kRunProhibitExtract;
    return flags;
}

void cleanup_embedded_builder_runtime() {
    if (g_embedded_7z_runtime.empty()) return;
    std::error_code ec;
    std::filesystem::remove_all(g_embedded_7z_runtime.parent_path(), ec);
    g_embedded_7z_runtime.clear();
}

struct EmbeddedBuilderRuntimeGuard {
    ~EmbeddedBuilderRuntimeGuard() { cleanup_embedded_builder_runtime(); }
};

constexpr WORD kRtIcon = 3;
constexpr WORD kRtGroupIcon = 14;
constexpr WORD kRtVersion = 16;

void append_word(std::vector<std::uint8_t>& data, WORD value) {
    data.push_back(static_cast<std::uint8_t>(value & 0xff));
    data.push_back(static_cast<std::uint8_t>((value >> 8) & 0xff));
}

void patch_word(std::vector<std::uint8_t>& data, size_t offset, WORD value) {
    data[offset] = static_cast<std::uint8_t>(value & 0xff);
    data[offset + 1] = static_cast<std::uint8_t>((value >> 8) & 0xff);
}

void align_resource(std::vector<std::uint8_t>& data) {
    while ((data.size() & 3u) != 0) data.push_back(0);
}

void append_utf16z(std::vector<std::uint8_t>& data, const std::wstring& value) {
    for (const wchar_t character : value) append_word(data, static_cast<WORD>(character));
    append_word(data, 0);
}

size_t begin_version_block(std::vector<std::uint8_t>& data, const std::wstring& key,
                           WORD value_length, WORD type) {
    const size_t start = data.size();
    append_word(data, 0);
    append_word(data, value_length);
    append_word(data, type);
    append_utf16z(data, key);
    align_resource(data);
    return start;
}

void end_version_block(std::vector<std::uint8_t>& data, size_t start) {
    const auto length = data.size() - start;
    if (length <= 0xffff) patch_word(data, start, static_cast<WORD>(length));
}

bool parse_version_words(const std::wstring& value, DWORD& high, DWORD& low) {
    std::array<unsigned long, 4> parts{};
    size_t start = 0;
    size_t count = 0;
    while (start <= value.size() && count < parts.size()) {
        const size_t end = value.find(L'.', start);
        const auto token = value.substr(start, end == std::wstring::npos ? end : end - start);
        if (token.empty()) return false;
        wchar_t* parse_end = nullptr;
        const unsigned long number = std::wcstoul(token.c_str(), &parse_end, 10);
        if (parse_end == token.c_str() || *parse_end != L'\0' || number > 0xffff) return false;
        parts[count++] = number;
        if (end == std::wstring::npos) {
            start = value.size();
            break;
        }
        start = end + 1;
    }
    if (start < value.size() || count == 0) return false;
    high = (static_cast<DWORD>(parts[0]) << 16) | parts[1];
    low = (static_cast<DWORD>(parts[2]) << 16) | parts[3];
    return true;
}

bool build_version_resource(const std::wstring& product_version,
                            std::vector<std::uint8_t>& resource,
                            std::wstring& error) {
    DWORD version_high = 0;
    DWORD version_low = 0;
    if (!parse_version_words(product_version, version_high, version_low)) {
        error = L"product version must contain one to four numeric components";
        return false;
    }
    struct FixedVersionInfo {
        DWORD signature = 0xFEEF04BD;
        DWORD structure_version = 0x00010000;
        DWORD file_version_ms = 0;
        DWORD file_version_ls = 0;
        DWORD product_version_ms = 0;
        DWORD product_version_ls = 0;
        DWORD file_flags_mask = 0x3f;
        DWORD file_flags = 0;
        DWORD file_os = 0x00040004;
        DWORD file_type = 1;
        DWORD file_subtype = 0;
        DWORD file_date_ms = 0;
        DWORD file_date_ls = 0;
    } fixed;
    fixed.file_version_ms = version_high;
    fixed.file_version_ls = version_low;
    fixed.product_version_ms = version_high;
    fixed.product_version_ls = version_low;

    const size_t root = begin_version_block(resource, L"VS_VERSION_INFO",
                                            sizeof(fixed), 0);
    const auto* fixed_bytes = reinterpret_cast<const std::uint8_t*>(&fixed);
    resource.insert(resource.end(), fixed_bytes, fixed_bytes + sizeof(fixed));
    align_resource(resource);
    const size_t strings = begin_version_block(resource, L"StringFileInfo", 0, 1);
    const size_t table = begin_version_block(resource, L"040904B0", 0, 1);
    const std::pair<std::wstring, std::wstring> values[] = {
        {L"ProductName", L"Sindre Pack"},
        {L"FileDescription", L"Sindre Pack single-file builder"},
        {L"CompanyName", L"SindreLab"},
        {L"FileVersion", product_version},
        {L"ProductVersion", product_version},
    };
    for (const auto& [key, value] : values) {
        const size_t item = begin_version_block(resource, key,
                                                static_cast<WORD>(value.size() + 1), 1);
        append_utf16z(resource, value);
        end_version_block(resource, item);
        align_resource(resource);
    }
    end_version_block(resource, table);
    end_version_block(resource, strings);
    align_resource(resource);
    const size_t var = begin_version_block(resource, L"VarFileInfo", 0, 1);
    const size_t translation = begin_version_block(resource, L"Translation", 4, 0);
    append_word(resource, 0x0409);
    append_word(resource, 0x04b0);
    end_version_block(resource, translation);
    end_version_block(resource, var);
    end_version_block(resource, root);
    return resource.size() <= 0xffff;
}

std::filesystem::path self_path() {
    std::vector<wchar_t> b(512);
    for (;;) {
        const DWORD n = GetModuleFileNameW(nullptr, b.data(), static_cast<DWORD>(b.size()));
        if (!n) return {};
        if (n < b.size() - 1) return {b.data(), b.data() + n};
        if (b.size() >= 32768) return {};
        b.resize(b.size() * 2);
    }
}

bool running_on_64bit_windows() {
    SYSTEM_INFO info{};
    GetNativeSystemInfo(&info);
    return info.wProcessorArchitecture == PROCESSOR_ARCHITECTURE_AMD64 ||
           info.wProcessorArchitecture == PROCESSOR_ARCHITECTURE_IA64 ||
           info.wProcessorArchitecture == PROCESSOR_ARCHITECTURE_ARM64;
}

struct SevenZipRuntime {
    std::filesystem::path executable;
    std::filesystem::path library;
};

bool reparse(const std::filesystem::path& path);

bool sha256_file(const std::filesystem::path& path, std::string& hex,
                 std::wstring& error) {
    BCRYPT_ALG_HANDLE algorithm = nullptr;
    BCRYPT_HASH_HANDLE hash = nullptr;
    DWORD object_size = 0;
    DWORD result_size = 0;
    if (BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0) < 0 ||
        BCryptGetProperty(algorithm, BCRYPT_OBJECT_LENGTH,
                          reinterpret_cast<PUCHAR>(&object_size), sizeof(object_size),
                          &result_size, 0) < 0) {
        if (algorithm) BCryptCloseAlgorithmProvider(algorithm, 0);
        error = L"cannot initialize SHA-256 validation";
        return false;
    }
    std::vector<UCHAR> object(object_size);
    std::array<UCHAR, 32> digest{};
    if (BCryptCreateHash(algorithm, &hash, object.data(), object_size, nullptr, 0, 0) < 0) {
        BCryptCloseAlgorithmProvider(algorithm, 0);
        error = L"cannot initialize SHA-256 hash";
        return false;
    }
    std::ifstream input(path, std::ios::binary);
    std::vector<char> buffer(64 * 1024);
    while (input) {
        input.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
        const auto count = input.gcount();
        if (count > 0 && BCryptHashData(hash, reinterpret_cast<PUCHAR>(buffer.data()),
                                        static_cast<ULONG>(count), 0) < 0) {
            BCryptDestroyHash(hash); BCryptCloseAlgorithmProvider(algorithm, 0);
            error = L"cannot hash 7-Zip runtime";
            return false;
        }
    }
    if (!input.eof() || BCryptFinishHash(hash, digest.data(),
                                         static_cast<ULONG>(digest.size()), 0) < 0) {
        BCryptDestroyHash(hash); BCryptCloseAlgorithmProvider(algorithm, 0);
        error = L"cannot finish SHA-256 validation";
        return false;
    }
    BCryptDestroyHash(hash);
    BCryptCloseAlgorithmProvider(algorithm, 0);
    static constexpr char digits[] = "0123456789abcdef";
    hex.clear();
    for (const auto byte : digest) {
        hex.push_back(digits[byte >> 4]);
        hex.push_back(digits[byte & 0x0f]);
    }
    return true;
}

bool materialize_embedded_builder_runtime(std::filesystem::path& runtime_root,
                                          std::wstring& error) {
    const HRSRC executable_resource = FindResourceW(nullptr, MAKEINTRESOURCEW(k7zExeResourceId),
                                                     MAKEINTRESOURCEW(10));
    const HRSRC library_resource = FindResourceW(nullptr, MAKEINTRESOURCEW(k7zDllResourceId),
                                                 MAKEINTRESOURCEW(10));
    const HRSRC manifest_resource = FindResourceW(nullptr, MAKEINTRESOURCEW(k7zManifestResourceId),
                                                  MAKEINTRESOURCEW(10));
    const HRSRC notice_resource = FindResourceW(nullptr, MAKEINTRESOURCEW(k7zNoticeResourceId),
                                                MAKEINTRESOURCEW(10));
    if (!executable_resource || !library_resource || !manifest_resource || !notice_resource) {
        error = L"bundled 7-Zip runtime is missing for this builder";
        return false;
    }
    wchar_t temp_path[MAX_PATH] = {};
    const DWORD temp_length = GetTempPathW(MAX_PATH, temp_path);
    if (temp_length == 0 || temp_length >= MAX_PATH) {
        error = L"cannot obtain temporary directory for embedded builder runtime";
        return false;
    }
    wchar_t temp_name[MAX_PATH] = {};
    if (!GetTempFileNameW(temp_path, L"7zb", 0, temp_name)) {
        error = L"cannot allocate embedded builder runtime directory";
        return false;
    }
    DeleteFileW(temp_name);
    if (!CreateDirectoryW(temp_name, nullptr)) {
        error = L"cannot create embedded builder runtime directory";
        return false;
    }
    const auto arch = sizeof(void*) == 8 ? L"x64" : L"x86";
    runtime_root = std::filesystem::path(temp_name) / arch;
    std::error_code ec;
    std::filesystem::create_directories(runtime_root, ec);
    auto materialize = [&](HRSRC resource, const std::filesystem::path& destination,
                           DWORD maximum_size) {
        const DWORD size = SizeofResource(nullptr, resource);
        HGLOBAL loaded = LoadResource(nullptr, resource);
        const void* bytes = loaded ? LockResource(loaded) : nullptr;
        if (size == 0 || size > maximum_size || !bytes) return false;
        std::ofstream output(destination, std::ios::binary | std::ios::trunc);
        if (!output) return false;
        output.write(static_cast<const char*>(bytes), size);
        output.close();
        return static_cast<bool>(output);
    };
    const auto root = runtime_root.parent_path();
    const DWORD expected_exe_size = sizeof(void*) == 8 ? 574464 : 355840;
    const DWORD expected_dll_size = sizeof(void*) == 8 ? 1897984 : 1312256;
    if (ec || !materialize(executable_resource, runtime_root / L"7z.exe", expected_exe_size) ||
        !materialize(library_resource, runtime_root / L"7z.dll", expected_dll_size) ||
        !materialize(manifest_resource, runtime_root / L"7z-backend-manifest.json", 64 * 1024) ||
        !materialize(notice_resource, runtime_root / L"NOTICE-7ZIP.txt", 128 * 1024)) {
        std::filesystem::remove_all(root, ec);
        error = L"cannot materialize embedded builder 7-Zip runtime";
        return false;
    }
    return true;
}

bool validate_7z_runtime(SevenZipRuntime& runtime, std::wstring& error) {
    if (g_embedded_7z_runtime.empty()) {
        const bool embedded_complete =
            FindResourceW(nullptr, MAKEINTRESOURCEW(k7zExeResourceId), MAKEINTRESOURCEW(10)) &&
            FindResourceW(nullptr, MAKEINTRESOURCEW(k7zDllResourceId), MAKEINTRESOURCEW(10)) &&
            FindResourceW(nullptr, MAKEINTRESOURCEW(k7zManifestResourceId), MAKEINTRESOURCEW(10)) &&
            FindResourceW(nullptr, MAKEINTRESOURCEW(k7zNoticeResourceId), MAKEINTRESOURCEW(10));
        if (embedded_complete &&
            materialize_embedded_builder_runtime(g_embedded_7z_runtime, error)) {
            // Prefer the verified embedded builder runtime over any stale
            // sidecar. This also keeps a copied builder self-contained.
        } else {
            g_embedded_7z_runtime.clear();
        }
    }
    if (g_embedded_7z_runtime.empty()) {
        const auto sidecar_root = self_path().parent_path() / L"runtime" /
                                  (sizeof(void*) == 8 ? L"x64" : L"x86");
        std::error_code sidecar_error;
        if (!std::filesystem::is_regular_file(sidecar_root / L"7z.exe", sidecar_error) ||
            !std::filesystem::is_regular_file(sidecar_root / L"7z.dll", sidecar_error)) {
            if (!materialize_embedded_builder_runtime(g_embedded_7z_runtime, error)) return false;
        }
    }
    const auto root = g_embedded_7z_runtime.empty()
        ? self_path().parent_path() / L"runtime"
        : g_embedded_7z_runtime;
    const std::wstring arch = sizeof(void*) == 8 ? L"x64" : L"x86";
    const auto runtime_root = g_embedded_7z_runtime.empty() ? root : root;
    const auto manifest_path = g_embedded_7z_runtime.empty()
        ? runtime_root / L"7z-backend-manifest.json"
        : runtime_root / L"7z-backend-manifest.json";
    runtime.executable = g_embedded_7z_runtime.empty()
        ? runtime_root / arch / L"7z.exe" : runtime_root / L"7z.exe";
    runtime.library = g_embedded_7z_runtime.empty()
        ? runtime_root / arch / L"7z.dll" : runtime_root / L"7z.dll";
    std::error_code ec;
    if (!std::filesystem::is_regular_file(runtime.executable, ec) ||
        !std::filesystem::is_regular_file(runtime.library, ec) ||
        reparse(runtime.executable) || reparse(runtime.library) ||
        !std::filesystem::is_regular_file(manifest_path, ec) ||
        reparse(manifest_path) ||
        !std::filesystem::is_regular_file(runtime_root / L"NOTICE-7ZIP.txt", ec) ||
        reparse(runtime_root / L"NOTICE-7ZIP.txt")) {
        error = L"bundled 7-Zip runtime is missing for this architecture";
        return false;
    }
    std::ifstream manifest(manifest_path, std::ios::binary);
    const std::string manifest_text((std::istreambuf_iterator<char>(manifest)),
                                    std::istreambuf_iterator<char>());
    if (manifest_text.find("\"version\": \"26.06\"") == std::string::npos ||
        manifest_text.find("\"compression_backend\": \"connected\"") == std::string::npos) {
        error = L"7-Zip runtime manifest is invalid";
        return false;
    }
    DWORD binary_type = 0;
    if (!GetBinaryTypeW(runtime.executable.c_str(), &binary_type) ||
        (sizeof(void*) == 8 ? binary_type != SCS_64BIT_BINARY
                            : binary_type != SCS_32BIT_BINARY)) {
        error = L"bundled 7-Zip executable architecture does not match the builder";
        return false;
    }
    const std::uintmax_t expected_exe_size = sizeof(void*) == 8 ? 574464 : 355840;
    const std::uintmax_t expected_dll_size = sizeof(void*) == 8 ? 1897984 : 1312256;
    if (std::filesystem::file_size(runtime.executable, ec) != expected_exe_size ||
        std::filesystem::file_size(runtime.library, ec) != expected_dll_size) {
        error = L"bundled 7-Zip runtime size does not match the manifest";
        return false;
    }
    const std::string expected_exe_hash = sizeof(void*) == 8
        ? "dc0493429fe28136fcb177a0e77c9875cbb3b0bff5f2f8eeba4df302e98cef76"
        : "decacebbb5855e69f70874836c69c90a4f589ea7b13772b90c90bd3c61da0edf";
    const std::string expected_dll_hash = sizeof(void*) == 8
        ? "500db9eb17f3c21b729ba41dd02ecfe1823da05028c7e4ba129084cc74cc364e"
        : "af55cda37bb7c02b9dbc91786e33d2a86095ce83878fe79a820ea9e22ab1e5b1";
    std::string actual_exe_hash;
    std::string actual_dll_hash;
    if (!sha256_file(runtime.executable, actual_exe_hash, error) ||
        !sha256_file(runtime.library, actual_dll_hash, error) ||
        actual_exe_hash != expected_exe_hash || actual_dll_hash != expected_dll_hash ||
        manifest_text.find(actual_exe_hash) == std::string::npos ||
        manifest_text.find(actual_dll_hash) == std::string::npos) {
        error = L"bundled 7-Zip runtime SHA-256 validation failed";
        return false;
    }
    return true;
}
std::wstring lower(std::wstring s) { for (auto& c : s) c = std::towlower(c); return s; }
bool reparse(const std::filesystem::path& p) {
    const DWORD a = GetFileAttributesW(p.c_str());
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_REPARSE_POINT) != 0;
}
bool contains_reparse(const std::filesystem::path& root,
                      const std::filesystem::path& relative) {
    auto current = root;
    for (const auto& component : relative) {
        if (component == L"." || component.empty()) continue;
        current /= component;
        if (reparse(current)) return true;
    }
    return false;
}
bool path_has_reparse_component(const std::filesystem::path& path) {
    std::error_code ec;
    auto current = path.root_path();
    const auto absolute = std::filesystem::absolute(path, ec);
    if (ec) return true;
    current = absolute.root_path();
    for (const auto& component : absolute.relative_path()) {
        if (component == L"." || component.empty()) continue;
        current /= component;
        if (reparse(current)) return true;
    }
    return false;
}
bool within(const std::filesystem::path& base, const std::filesystem::path& candidate) {
    std::error_code e;
    const auto b = std::filesystem::weakly_canonical(base, e);
    if (e) return false;
    const auto c = std::filesystem::weakly_canonical(candidate, e);
    if (e) return false;
    const auto r = std::filesystem::relative(c, b, e);
    if (e || r.empty()) return !e;
    return *r.begin() != L"..";
}
std::string to_utf8(const std::wstring& s) {
    if (s.empty()) return {};
    const int n = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, s.data(),
                                      static_cast<int>(s.size()), nullptr, 0, nullptr, nullptr);
    if (n <= 0) return {};
    std::string r(static_cast<size_t>(n), '\0');
    if (WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, s.data(),
                            static_cast<int>(s.size()), r.data(), n, nullptr, nullptr) != n)
        return {};
    return r;
}
bool from_utf8(const std::string& s, std::wstring& out) {
    if (s.empty()) { out.clear(); return true; }
    const int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s.data(),
                                      static_cast<int>(s.size()), nullptr, 0);
    if (n <= 0) return false;
    out.assign(static_cast<size_t>(n), L'\0');
    return MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s.data(),
                               static_cast<int>(s.size()), out.data(), n) == n;
}
bool safe_relative(const std::wstring& s) {
    const std::filesystem::path p(s);
    if (s.empty() || p.is_absolute() || p.has_root_name() || p.has_root_directory())
        return false;
    for (const auto& part : p)
        if (part == L".." || part.wstring().find(L':') != std::wstring::npos) return false;
    return true;
}
bool validate_common(const PackRequest& r, std::wstring& e) {
    std::error_code ec;
    if (!std::filesystem::is_directory(r.source_dir, ec) || ec || reparse(r.source_dir)) {
        e = L"source directory does not exist or is a reparse point"; return false;
    }
    const auto validate_entry = [&](const std::filesystem::path& relative) {
        if (!safe_relative(relative.wstring())) return false;
        const auto entry = r.source_dir / relative;
        if (contains_reparse(r.source_dir, relative) ||
            !std::filesystem::is_regular_file(entry, ec) || ec || reparse(entry)) return false;
        const auto ext = lower(entry.extension().wstring());
        return ext == L".exe" || ext == L".bat" || ext == L".cmd" ||
               ext == L".vbs" || ext == L".ps1";
    };
    if (!validate_entry(r.entry_point) ||
        (!r.entry_point_x86.empty() && !validate_entry(r.entry_point_x86)) ||
        (!r.entry_point_x64.empty() && !validate_entry(r.entry_point_x64))) {
        e = L"entry point must be a safe file under the source directory with a supported extension";
        return false;
    }
    if (r.output_exe.empty() || lower(r.output_exe.extension().wstring()) != L".exe") {
        e = L"output file must use the .exe extension"; return false;
    }
    if (!r.compression.empty() && lower(r.compression) != L"store" &&
        lower(r.compression) != L"7z") {
        e = L"unsupported compression backend; use store or 7z";
        return false;
    }
    if (!r.output_exe.parent_path().empty() &&
        !std::filesystem::is_directory(r.output_exe.parent_path(), ec)) {
        e = L"output directory does not exist"; return false;
    }
    if (!r.output_exe.parent_path().empty() &&
        path_has_reparse_component(r.output_exe.parent_path())) {
        e = L"output directory cannot traverse a reparse point"; return false;
    }
    if (std::filesystem::is_regular_file(r.output_exe, ec) && reparse(r.output_exe)) {
        e = L"existing output EXE cannot be a reparse point"; return false;
    }
    if (within(r.source_dir, r.output_exe)) {
        e = L"output EXE must not be inside source directory"; return false;
    }
    if (!r.icon_path.empty() &&
        (!std::filesystem::is_regular_file(r.icon_path, ec) || ec || reparse(r.icon_path))) {
        e = L"icon file does not exist or is a reparse point"; return false;
    }
    if (!r.splash_path.empty() &&
        (!std::filesystem::is_regular_file(r.splash_path, ec) || ec || reparse(r.splash_path))) {
        e = L"splash image does not exist or is a reparse point"; return false;
    }
    if (r.splash_seconds < 0 || r.splash_seconds > 600) {
        e = L"splash display seconds must be between 0 and 600"; return false;
    }
    if (!r.product_version.empty()) {
        DWORD version_high = 0;
        DWORD version_low = 0;
        if (!parse_version_words(r.product_version, version_high, version_low)) {
            e = L"product version must contain one to four numeric components";
            return false;
        }
    }
    return true;
}
std::uint32_t crc_update(std::uint32_t crc, const void* data, size_t size) {
    const auto* p = static_cast<const std::uint8_t*>(data);
    while (size--) {
        crc ^= *p++;
        for (int bit = 0; bit < 8; ++bit)
            crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
    }
    return crc;
}
bool write_part(std::ostream& out, const void* data, size_t size, std::uint32_t& crc) {
    out.write(static_cast<const char*>(data), static_cast<std::streamsize>(size));
    if (!out) return false;
    crc = crc_update(crc, data, size);
    return true;
}
template<class T> bool write_part(std::ostream& out, T value, std::uint32_t& crc) {
    return write_part(out, &value, sizeof(value), crc);
}
template<class T> bool write_plain(std::ostream& out, T value) {
    out.write(reinterpret_cast<const char*>(&value), sizeof(value));
    return static_cast<bool>(out);
}
bool collect(const PackRequest& r, std::vector<FileItem>& items, std::wstring& e) {
    std::error_code ec;
    std::set<std::wstring> names;
    std::filesystem::recursive_directory_iterator it(
        r.source_dir, std::filesystem::directory_options::skip_permission_denied, ec);
    if (ec) { e = L"cannot enumerate source directory"; return false; }
    for (const auto& item : it) {
        const auto p = item.path();
        if (item.is_symlink(ec) || reparse(p)) {
            if (item.is_directory(ec)) it.disable_recursion_pending();
            continue;
        }
        if (!item.is_regular_file(ec)) continue;
        const auto rel = std::filesystem::relative(p, r.source_dir, ec);
        if (ec || rel.empty() || rel.is_absolute()) { e = L"cannot normalize source path"; return false; }
        const auto rel_w = rel.generic_wstring();
        const auto rel_u = to_utf8(rel_w);
        if (rel_u.empty() || rel_u.size() > kMaxBytes ||
            !names.insert(lower(rel_w)).second) {
            e = L"invalid or duplicate source path"; return false;
        }
        const auto size = std::filesystem::file_size(p, ec);
        if (ec) { e = L"cannot read source file size"; return false; }
        items.push_back({p, rel_u, size});
    }
    if (items.empty()) { e = L"source directory contains no regular files"; return false; }
    if (items.size() > kMaxFiles) { e = L"source contains too many files"; return false; }
    std::sort(items.begin(), items.end(), [](const FileItem& a, const FileItem& b) {
        return a.relative < b.relative;
    });
    return true;
}

bool reject_reparse_tree(const std::filesystem::path& root, std::wstring& error) {
    std::error_code ec;
    std::filesystem::recursive_directory_iterator it(
        root, std::filesystem::directory_options::skip_permission_denied, ec);
    if (ec) { error = L"cannot enumerate source directory for reparse validation"; return false; }
    for (const auto& item : it) {
        if (item.is_symlink(ec) || reparse(item.path())) {
            error = L"source tree contains a symlink or reparse point";
            return false;
        }
    }
    return true;
}

bool validate_extracted_tree(const std::filesystem::path& root, std::wstring& error) {
    std::error_code ec;
    std::uint32_t files = 0;
    std::uint64_t bytes = 0;
    std::filesystem::recursive_directory_iterator it(root, ec);
    if (ec) { error = L"cannot enumerate extracted 7-Zip tree"; return false; }
    for (const auto& item : it) {
        if (item.is_symlink(ec) || reparse(item.path())) {
            error = L"extracted 7-Zip tree contains a symlink or reparse point";
            return false;
        }
        if (!item.is_regular_file(ec)) continue;
        if (++files > kMaxExtractedFiles) {
            error = L"extracted 7-Zip tree exceeds the file-count limit";
            return false;
        }
        const auto size = std::filesystem::file_size(item.path(), ec);
        if (ec || size > kMaxExtractedBytes - std::min(bytes, kMaxExtractedBytes)) {
            error = L"extracted 7-Zip tree exceeds the size limit";
            return false;
        }
        bytes += size;
    }
    return true;
}
std::filesystem::path temp_output(const std::filesystem::path& output, std::wstring& e) {
    const auto parent = output.parent_path().empty() ? std::filesystem::current_path() : output.parent_path();
    if (parent.wstring().size() >= MAX_PATH) { e = L"output path is too long"; return {}; }
    wchar_t p[MAX_PATH] = {};
    if (!GetTempFileNameW(parent.c_str(), L"sfp", 0, p)) { e = L"cannot create temporary output"; return {}; }
    DeleteFileW(p);
    return p;
}
std::wstring quote(const std::wstring& s) {
    if (s.empty()) return L"\"\"";
    bool needs = false;
    for (const auto c : s) if (std::iswspace(c) || c == L'"') needs = true;
    if (!needs) return s;
    std::wstring out = L"\"";
    unsigned backslashes = 0;
    for (const auto c : s) {
        if (c == L'\\') ++backslashes;
        else if (c == L'"') {
            out.append(backslashes * 2 + 1, L'\\'); out += L'"'; backslashes = 0;
        } else {
            out.append(backslashes, L'\\'); backslashes = 0; out += c;
        }
    }
    out.append(backslashes * 2, L'\\');
    return out + L"\"";
}

bool run_process_capture(const std::filesystem::path& application,
                         const std::wstring& command_line,
                         const std::filesystem::path& working_directory,
                         DWORD& exit_code, std::wstring& output, std::wstring& error) {
    wchar_t temp_path[MAX_PATH] = {};
    const DWORD temp_length = GetTempPathW(MAX_PATH, temp_path);
    if (temp_length == 0 || temp_length >= MAX_PATH) {
        error = L"cannot obtain temporary directory for 7-Zip diagnostics";
        return false;
    }
    wchar_t log_path[MAX_PATH] = {};
    if (GetTempFileNameW(temp_path, L"7zp", 0, log_path) == 0) {
        error = L"cannot create 7-Zip diagnostics file";
        return false;
    }
    SECURITY_ATTRIBUTES security{};
    security.nLength = sizeof(security);
    security.bInheritHandle = TRUE;
    HANDLE log = CreateFileW(log_path, GENERIC_READ | GENERIC_WRITE,
                             FILE_SHARE_READ | FILE_SHARE_WRITE, &security,
                             CREATE_ALWAYS, FILE_ATTRIBUTE_TEMPORARY, nullptr);
    if (log == INVALID_HANDLE_VALUE) {
        DeleteFileW(log_path);
        error = L"cannot open 7-Zip diagnostics file";
        return false;
    }
    SetHandleInformation(log, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT);
    std::vector<wchar_t> mutable_command(command_line.begin(), command_line.end());
    mutable_command.push_back(L'\0');
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    startup.dwFlags = STARTF_USESTDHANDLES;
    startup.hStdOutput = log;
    startup.hStdError = log;
    PROCESS_INFORMATION process{};
    const BOOL started = CreateProcessW(application.c_str(), mutable_command.data(),
                                        nullptr, nullptr, TRUE, CREATE_NO_WINDOW,
                                        nullptr, working_directory.c_str(), &startup,
                                        &process);
    if (!started) {
        const DWORD last_error = GetLastError();
        CloseHandle(log); DeleteFileW(log_path);
        error = L"cannot start bundled 7-Zip (Win32 " + std::to_wstring(last_error) + L")";
        return false;
    }
    CloseHandle(process.hThread);
    const DWORD wait_result = WaitForSingleObject(process.hProcess, k7zProcessTimeoutMs);
    if (wait_result == WAIT_TIMEOUT) {
        TerminateProcess(process.hProcess, 0xDEAD);
        CloseHandle(process.hProcess);
        CloseHandle(log);
        DeleteFileW(log_path);
        error = L"bundled 7-Zip timed out";
        return false;
    }
    exit_code = 1;
    GetExitCodeProcess(process.hProcess, &exit_code);
    CloseHandle(process.hProcess);
    FlushFileBuffers(log);
    CloseHandle(log);
    std::ifstream diagnostics(log_path, std::ios::binary);
    const std::string diagnostics_text{
        std::istreambuf_iterator<char>(diagnostics), std::istreambuf_iterator<char>()};
    if (!from_utf8(diagnostics_text, output)) {
        output.assign(diagnostics_text.begin(), diagnostics_text.end());
    }
    DeleteFileW(log_path);
    return true;
}
bool make_temp_dir(std::filesystem::path& p, std::wstring& e) {
    wchar_t t[MAX_PATH] = {};
    const DWORD n = GetTempPathW(MAX_PATH, t);
    if (!n || n >= MAX_PATH) { e = L"cannot obtain temporary directory"; return false; }
    wchar_t f[MAX_PATH] = {};
    if (!GetTempFileNameW(t, L"sfx", 0, f)) { e = L"cannot allocate temporary directory"; return false; }
    DeleteFileW(f);
    if (!CreateDirectoryW(f, nullptr)) { e = L"cannot create temporary directory"; return false; }
    p = f; return true;
}
bool make_persistent_release_dir(const std::filesystem::path& output,
                                 std::filesystem::path& p, std::wstring& e) {
    wchar_t local_app_data[MAX_PATH] = {};
    const DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", local_app_data, MAX_PATH);
    if (!n || n >= MAX_PATH) { e = L"cannot locate the local application data folder"; return false; }
    p = std::filesystem::path(local_app_data) / L"SindrePack" / L"Releases" / output.stem();
    std::error_code ec;
    std::filesystem::remove_all(p, ec);
    if (ec) { e = L"cannot replace the previous shortcut release"; return false; }
    std::filesystem::create_directories(p.parent_path(), ec);
    if (ec) { e = L"cannot create the shortcut release folder"; return false; }
    return true;
}
bool register_startup_entry(const std::filesystem::path& target, std::wstring& e) {
    const auto module = self_path();
    std::wstring name = L"SindrePack_" + (module.empty() ? target.stem().wstring() : module.stem().wstring());
    for (auto& c : name) if (c == L' ' || c == L'\\' || c == L'/') c = L'_';
    HKEY key = nullptr;
    const LSTATUS opened = RegCreateKeyExW(HKEY_CURRENT_USER,
        L"Software\\Microsoft\\Windows\\CurrentVersion\\Run", 0, nullptr, 0,
        KEY_SET_VALUE, nullptr, &key, nullptr);
    if (opened != ERROR_SUCCESS) {
        e = L"cannot open the current-user startup registry key (Win32 " + std::to_wstring(opened) + L")";
        return false;
    }
    const std::wstring value = quote(target.wstring());
    const LSTATUS written = RegSetValueExW(key, name.c_str(), 0, REG_SZ,
        reinterpret_cast<const BYTE*>(value.c_str()),
        static_cast<DWORD>((value.size() + 1) * sizeof(wchar_t)));
    RegCloseKey(key);
    if (written != ERROR_SUCCESS) {
        e = L"cannot register the package in the current-user startup list (Win32 " + std::to_wstring(written) + L")";
        return false;
    }
    return true;
}
bool read_part(std::istream& in, void* data, size_t size, uint64_t& pos,
               uint64_t end, std::uint32_t& crc) {
    if (pos > end || size > end - pos) return false;
    in.read(static_cast<char*>(data), static_cast<std::streamsize>(size));
    if (!in) return false;
    pos += size; crc = crc_update(crc, data, size); return true;
}
template<class T> bool read_part(std::istream& in, T& value, uint64_t& pos,
                                uint64_t end, std::uint32_t& crc) {
    return read_part(in, &value, sizeof(value), pos, end, crc);
}
bool read_string(std::istream& in, std::string& value, uint32_t size,
                 uint64_t& pos, uint64_t end, std::uint32_t& crc) {
    if (size > kMaxBytes) return false;
    value.assign(size, '\0');
    return read_part(in, value.data(), size, pos, end, crc);
}
bool extract(std::istream& in, const std::filesystem::path& path, uint64_t size,
             uint64_t& pos, uint64_t end, std::uint32_t& crc) {
    std::error_code ec;
    std::filesystem::create_directories(path.parent_path(), ec);
    if (ec) return false;
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out) return false;
    std::vector<char> buffer(64 * 1024);
    while (size) {
        const auto n = static_cast<size_t>(std::min<uint64_t>(size, buffer.size()));
        if (!read_part(in, buffer.data(), n, pos, end, crc)) return false;
        out.write(buffer.data(), static_cast<std::streamsize>(n));
        if (!out) return false;
        size -= n;
    }
    out.flush(); return static_cast<bool>(out);
}
bool create_desktop_shortcut(const std::filesystem::path& target, std::wstring& error) {
    PWSTR desktop = nullptr;
    if (FAILED(SHGetKnownFolderPath(FOLDERID_Desktop, 0, nullptr, &desktop)) || !desktop) {
        error = L"cannot locate the desktop folder"; return false;
    }
    const auto shortcut = std::filesystem::path(desktop) / (target.stem().wstring() + L".lnk");
    CoTaskMemFree(desktop);
    HRESULT init = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    const bool uninitialize = SUCCEEDED(init);
    IShellLinkW* link = nullptr;
    HRESULT result = CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER,
                                      IID_PPV_ARGS(&link));
    if (SUCCEEDED(result)) {
        link->SetPath(target.c_str());
        link->SetWorkingDirectory(target.parent_path().c_str());
        IPersistFile* file = nullptr;
        result = link->QueryInterface(IID_PPV_ARGS(&file));
        if (SUCCEEDED(result)) { result = file->Save(shortcut.c_str(), TRUE); file->Release(); }
        link->Release();
    }
    if (uninitialize) CoUninitialize();
    if (FAILED(result)) { error = L"cannot create desktop shortcut"; return false; }
    return true;
}

bool set_release_attributes(const std::filesystem::path& root, bool hide_directory,
                            bool hide_files, bool read_only) {
    if (hide_directory) {
        const DWORD current = GetFileAttributesW(root.c_str());
        if (current == INVALID_FILE_ATTRIBUTES ||
            !SetFileAttributesW(root.c_str(), current | FILE_ATTRIBUTE_HIDDEN)) return false;
    }
    if (!hide_files && !read_only) return true;
    std::error_code ec;
    for (const auto& item : std::filesystem::recursive_directory_iterator(
             root, std::filesystem::directory_options::skip_permission_denied, ec)) {
        if (ec) break;
        if (!item.is_regular_file(ec)) continue;
        const DWORD current = GetFileAttributesW(item.path().c_str());
        if (current == INVALID_FILE_ATTRIBUTES) return false;
        DWORD updated = current;
        if (hide_files) updated |= FILE_ATTRIBUTE_HIDDEN;
        if (read_only) updated |= FILE_ATTRIBUTE_READONLY;
        if (!SetFileAttributesW(item.path().c_str(), updated)) return false;
    }
    return true;
}

bool open_release_directory(const std::filesystem::path& root) {
    return reinterpret_cast<INT_PTR>(ShellExecuteW(nullptr, L"open", root.c_str(),
                                                   nullptr, nullptr, SW_SHOWNORMAL)) > 32;
}

void schedule_self_delete() {
    const auto module = self_path();
    if (module.empty()) return;
    wchar_t comspec[MAX_PATH] = {};
    const DWORD length = GetEnvironmentVariableW(L"ComSpec", comspec, MAX_PATH);
    if (length && length < MAX_PATH) {
        const std::wstring command = quote(std::filesystem::path(comspec).wstring()) +
            L" /d /c ping 127.0.0.1 -n 2 >nul & del /f /q " + quote(module.wstring());
        std::vector<wchar_t> mutable_command(command.begin(), command.end());
        mutable_command.push_back(L'\0');
        STARTUPINFOW startup{}; startup.cb = sizeof(startup);
        PROCESS_INFORMATION process{};
        if (CreateProcessW(nullptr, mutable_command.data(), nullptr, nullptr, FALSE,
                           CREATE_NO_WINDOW | DETACHED_PROCESS | CREATE_UNICODE_ENVIRONMENT,
                           nullptr, nullptr, &startup, &process)) {
            CloseHandle(process.hThread); CloseHandle(process.hProcess); return;
        }
    }
    // Last resort when the detached helper could not be created.
    MoveFileExW(module.c_str(), nullptr, MOVEFILE_DELAY_UNTIL_REBOOT);
}

bool run_entry(const std::filesystem::path& root, const std::wstring& rel,
               const std::vector<std::wstring>& args, std::uint32_t flags,
               int& code, std::wstring& e) {
    const auto entry = root / rel;
    const auto ext = lower(entry.extension().wstring());
    std::filesystem::path app = entry;
    std::wstring parameters;
    if (ext == L".bat" || ext == L".cmd") {
        wchar_t b[MAX_PATH] = {};
        const DWORD n = GetEnvironmentVariableW(L"ComSpec", b, MAX_PATH);
        if (!n || n >= MAX_PATH) { e = L"cannot locate cmd.exe"; return false; }
        app = b; parameters = L" /d /s /c call " + quote(entry.wstring());
    } else if (ext == L".vbs" || ext == L".ps1") {
        wchar_t b[MAX_PATH] = {};
        const UINT n = GetSystemDirectoryW(b, MAX_PATH);
        if (!n || n >= MAX_PATH) { e = L"cannot locate script host"; return false; }
        app = std::filesystem::path(b) /
              (ext == L".vbs" ? L"wscript.exe" : L"WindowsPowerShell\\v1.0\\powershell.exe");
        parameters = ext == L".ps1" ? L" -NoProfile -ExecutionPolicy Bypass -File " : L" ";
        parameters += quote(entry.wstring());
    }
    for (const auto& arg : args) parameters += L" " + quote(arg);
    const std::wstring command = quote(app.wstring()) + parameters;
    if (flags & kRunSingleInstance) {
        const auto module = self_path();
        std::wstring name = L"Local\\SindrePack_" + module.stem().wstring();
        for (auto& c : name) if (c == L' ' || c == L'\\' || c == L'/') c = L'_';
        HANDLE mutex = CreateMutexW(nullptr, FALSE, name.c_str());
        if (mutex && GetLastError() == ERROR_ALREADY_EXISTS) {
            CloseHandle(mutex); code = 0; return true;
        }
        // Keep the mutex alive until the child exits by attaching it to the
        // process lifetime through a small local guard below.
        if (mutex) {
            // The handle is intentionally closed after the child wait. A new
            // invocation can then start once this package has finished.
            SetLastError(0);
            
            STARTUPINFOW si{}; si.cb = sizeof(si); PROCESS_INFORMATION pi{};
            if (flags & kRunAdmin) {
                SHELLEXECUTEINFOW shell{sizeof(shell)};
                shell.fMask = SEE_MASK_NOCLOSEPROCESS;
                shell.lpVerb = L"runas"; shell.lpFile = app.c_str(); shell.lpParameters = parameters.c_str();
                shell.lpDirectory = root.c_str(); shell.nShow = (flags & kRunHidden) ? SW_HIDE : SW_SHOWNORMAL;
                if (!ShellExecuteExW(&shell)) { CloseHandle(mutex); e = L"cannot start entry point with administrator rights (Win32 " + std::to_wstring(GetLastError()) + L")"; return false; }
                pi.hProcess = shell.hProcess;
            } else {
                const DWORD creation_flags = CREATE_UNICODE_ENVIRONMENT | ((flags & kRunHidden) ? CREATE_NO_WINDOW : 0u);
                std::vector<wchar_t> mutable_command(command.begin(), command.end()); mutable_command.push_back(L'\0');
                if (!CreateProcessW(app.c_str(), mutable_command.data(), nullptr, nullptr, FALSE, creation_flags,
                                    nullptr, root.c_str(), &si, &pi)) {
                    CloseHandle(mutex); e = L"cannot start entry point (Win32 " + std::to_wstring(GetLastError()) + L")"; return false;
                }
                CloseHandle(pi.hThread);
            }
            if (flags & kRunNoWait) { code = 0; CloseHandle(pi.hProcess); CloseHandle(mutex); return true; }
            WaitForSingleObject(pi.hProcess, INFINITE); DWORD result = 1; GetExitCodeProcess(pi.hProcess, &result);
            CloseHandle(pi.hProcess); CloseHandle(mutex); code = static_cast<int>(result); return true;
        }
    }
    if (flags & kRunAdmin) {
        SHELLEXECUTEINFOW shell{sizeof(shell)};
        shell.fMask = SEE_MASK_NOCLOSEPROCESS;
        shell.lpVerb = L"runas"; shell.lpFile = app.c_str(); shell.lpParameters = parameters.c_str();
        shell.lpDirectory = root.c_str(); shell.nShow = (flags & kRunHidden) ? SW_HIDE : SW_SHOWNORMAL;
        if (!ShellExecuteExW(&shell)) { e = L"cannot start entry point with administrator rights (Win32 " + std::to_wstring(GetLastError()) + L")"; return false; }
        if (flags & kRunNoWait) { code = 0; CloseHandle(shell.hProcess); return true; }
        WaitForSingleObject(shell.hProcess, INFINITE); DWORD result = 1; GetExitCodeProcess(shell.hProcess, &result);
        CloseHandle(shell.hProcess); code = static_cast<int>(result); return true;
    }
    std::vector<wchar_t> mutable_command(command.begin(), command.end());
    mutable_command.push_back(L'\0');
    STARTUPINFOW si{}; si.cb = sizeof(si); PROCESS_INFORMATION pi{};
    const DWORD creation_flags = CREATE_UNICODE_ENVIRONMENT |
        ((flags & kRunHidden) ? CREATE_NO_WINDOW : 0u);
    if (!CreateProcessW(app.c_str(), mutable_command.data(), nullptr, nullptr, FALSE,
                        creation_flags, nullptr, root.c_str(), &si, &pi)) {
        e = L"cannot start entry point (Win32 " + std::to_wstring(GetLastError()) + L")";
        return false;
    }
    CloseHandle(pi.hThread);
    if (flags & kRunNoWait) { code = 0; CloseHandle(pi.hProcess); return true; }
    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD result = 1; GetExitCodeProcess(pi.hProcess, &result); CloseHandle(pi.hProcess);
    code = static_cast<int>(result); return true;
}
bool read_footer(std::ifstream& in, uint64_t total, uint64_t& offset,
                 uint64_t& length, uint32_t& expected) {
    if (total < kFooterSize) return false;
    std::array<unsigned char, kFooterSize> b{};
    in.seekg(static_cast<std::streamoff>(total - kFooterSize));
    in.read(reinterpret_cast<char*>(b.data()), b.size());
    if (!in || std::memcmp(b.data(), kFooterMagic, 8) != 0) return false;
    size_t c = 8;
    auto u32 = [&](uint32_t& v) { std::memcpy(&v, b.data() + c, 4); c += 4; };
    auto u64 = [&](uint64_t& v) { std::memcpy(&v, b.data() + c, 8); c += 8; };
    uint32_t version = 0, reserved = 0, reserved2 = 0;
    u32(version); u32(reserved); u64(offset); u64(length); u32(expected); u32(reserved2);
    (void)reserved; (void)reserved2;
    return version == kVersion && offset <= total && length <= total &&
           offset <= total - length && offset + length + kFooterSize == total;
}

bool read_icon_resources(const std::filesystem::path& icon_path,
                         std::vector<std::vector<std::uint8_t>>& images,
                         std::vector<std::uint8_t>& group, std::wstring& error) {
    std::ifstream input(icon_path, std::ios::binary);
    if (!input) { error = L"cannot read icon file"; return false; }
    input.seekg(0, std::ios::end);
    const auto length = input.tellg();
    if (length <= 0 || length > static_cast<std::streamoff>(kMaxResourceBytes)) {
        error = L"icon file is too large or empty"; return false;
    }
    input.seekg(0, std::ios::beg);
    std::vector<std::uint8_t> bytes(static_cast<size_t>(length));
    input.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    if (!input || bytes.size() < 6) { error = L"icon file is truncated"; return false; }
    auto u16 = [&](size_t offset) -> WORD {
        return static_cast<WORD>(bytes[offset] | (static_cast<WORD>(bytes[offset + 1]) << 8));
    };
    if (u16(0) != 0 || u16(2) != 1) { error = L"icon file is not an ICO"; return false; }
    const WORD count = u16(4);
    if (count == 0 || count > 256 || bytes.size() < 6 + static_cast<size_t>(count) * 16) {
        error = L"icon directory is invalid"; return false;
    }
    group.reserve(6 + static_cast<size_t>(count) * 14);
    group.insert(group.end(), bytes.begin(), bytes.begin() + 4);
    group.push_back(static_cast<std::uint8_t>(count & 0xff));
    group.push_back(static_cast<std::uint8_t>(count >> 8));
    images.reserve(count);
    for (WORD index = 0; index < count; ++index) {
        const size_t entry_offset = 6 + static_cast<size_t>(index) * 16;
        const DWORD image_size = static_cast<DWORD>(bytes[entry_offset + 8]) |
            (static_cast<DWORD>(bytes[entry_offset + 9]) << 8) |
            (static_cast<DWORD>(bytes[entry_offset + 10]) << 16) |
            (static_cast<DWORD>(bytes[entry_offset + 11]) << 24);
        const DWORD image_offset = static_cast<DWORD>(bytes[entry_offset + 12]) |
            (static_cast<DWORD>(bytes[entry_offset + 13]) << 8) |
            (static_cast<DWORD>(bytes[entry_offset + 14]) << 16) |
            (static_cast<DWORD>(bytes[entry_offset + 15]) << 24);
        if (image_size == 0 || image_offset > bytes.size() ||
            image_size > bytes.size() - image_offset) {
            error = L"icon image entry is out of bounds"; return false;
        }
        images.emplace_back(bytes.begin() + image_offset,
                            bytes.begin() + image_offset + image_size);
        group.insert(group.end(), bytes.begin() + entry_offset,
                     bytes.begin() + entry_offset + 12);
        const WORD resource_id = static_cast<WORD>(index + 1);
        group.push_back(static_cast<std::uint8_t>(resource_id & 0xff));
        group.push_back(static_cast<std::uint8_t>(resource_id >> 8));
    }
    return true;
}

bool read_resource_blob(const std::filesystem::path& path,
                        std::vector<std::uint8_t>& data, std::wstring& error) {
    std::ifstream input(path, std::ios::binary);
    if (!input) { error = L"cannot read 7-Zip runtime resource: " + path.wstring(); return false; }
    input.seekg(0, std::ios::end);
    const auto size = input.tellg();
    if (size <= 0 || size > static_cast<std::streamoff>((std::numeric_limits<DWORD>::max)())) {
        error = L"7-Zip runtime resource is too large or empty"; return false;
    }
    input.seekg(0, std::ios::beg);
    data.resize(static_cast<size_t>(size));
    input.read(reinterpret_cast<char*>(data.data()), static_cast<std::streamsize>(data.size()));
    if (!input) { error = L"cannot read 7-Zip runtime resource: " + path.wstring(); return false; }
    return true;
}

bool update_rcdata_resource(HANDLE update, WORD id,
                            const std::vector<std::uint8_t>& data,
                            std::wstring& error) {
    if (!UpdateResourceW(update, MAKEINTRESOURCEW(10), MAKEINTRESOURCEW(id),
                         MAKELANGID(LANG_NEUTRAL, SUBLANG_NEUTRAL),
                         const_cast<std::uint8_t*>(data.data()),
                         static_cast<DWORD>(data.size()))) {
        error = L"7-Zip RCDATA update failed (Win32 " +
                std::to_wstring(GetLastError()) + L")";
        return false;
    }
    return true;
}

bool embed_sfx_resource(const std::filesystem::path& target,
                        const std::filesystem::path& source,
                        uint64_t archive_offset,
                        uint64_t archive_length, uint32_t archive_crc,
                        const PackRequest& request, std::wstring& error) {
    if (archive_length > kMaxResourceBytes ||
        archive_length > (std::numeric_limits<DWORD>::max)() - kFooterSize) {
        error = L"SFX payload exceeds the RCDATA resource limit";
        return false;
    }
    const auto resource_size = archive_length + kFooterSize;
    std::ifstream input(source, std::ios::binary);
    if (!input) {
        error = L"cannot reopen the SFX for resource embedding";
        return false;
    }
    input.seekg(static_cast<std::streamoff>(archive_offset), std::ios::beg);
    if (!input) {
        error = L"cannot seek to the SFX payload for resource embedding";
        return false;
    }
    std::vector<std::uint8_t> payload(static_cast<size_t>(resource_size));
    input.read(reinterpret_cast<char*>(payload.data()),
               static_cast<std::streamsize>(archive_length));
    if (!input) {
        error = L"cannot read the SFX payload for resource embedding";
        return false;
    }
    input.close();
    if (input.fail()) {
        error = L"cannot close the SFX payload before resource embedding";
        return false;
    }
    size_t cursor = static_cast<size_t>(archive_length);
    std::memcpy(payload.data() + cursor, kFooterMagic, sizeof(kFooterMagic));
    cursor += sizeof(kFooterMagic);
    const std::uint32_t version = kVersion;
    const std::uint32_t reserved = 0;
    const std::uint64_t resource_offset = 0;
    std::memcpy(payload.data() + cursor, &version, sizeof(version)); cursor += sizeof(version);
    std::memcpy(payload.data() + cursor, &reserved, sizeof(reserved)); cursor += sizeof(reserved);
    std::memcpy(payload.data() + cursor, &resource_offset, sizeof(resource_offset)); cursor += sizeof(resource_offset);
    std::memcpy(payload.data() + cursor, &archive_length, sizeof(archive_length)); cursor += sizeof(archive_length);
    std::memcpy(payload.data() + cursor, &archive_crc, sizeof(archive_crc)); cursor += sizeof(archive_crc);
    std::memcpy(payload.data() + cursor, &reserved, sizeof(reserved));

    HANDLE update = BeginUpdateResourceW(target.c_str(), FALSE);
    if (!update) {
        error = L"BeginUpdateResourceW failed (Win32 " + std::to_wstring(GetLastError()) + L")";
        return false;
    }
    const BOOL updated = UpdateResourceW(
        update, MAKEINTRESOURCEW(10), MAKEINTRESOURCEW(kSfxResourceId),
        MAKELANGID(LANG_NEUTRAL, SUBLANG_NEUTRAL), payload.data(),
        static_cast<DWORD>(payload.size()));
    if (!updated) {
        const DWORD last_error = GetLastError();
        EndUpdateResourceW(update, TRUE);
        error = L"UpdateResourceW failed (Win32 " + std::to_wstring(last_error) + L")";
        return false;
    }
    if (lower(request.compression) == L"7z") {
        SevenZipRuntime runtime;
        if (!validate_7z_runtime(runtime, error)) {
            EndUpdateResourceW(update, TRUE);
            return false;
        }
        std::vector<std::uint8_t> executable_data;
        std::vector<std::uint8_t> library_data;
        std::vector<std::uint8_t> manifest_data;
        std::vector<std::uint8_t> notice_data;
        auto runtime_root = runtime.executable.parent_path();
        std::error_code runtime_manifest_error;
        if (!std::filesystem::is_regular_file(runtime_root / L"7z-backend-manifest.json",
                                              runtime_manifest_error)) {
            runtime_root = runtime_root.parent_path();
        }
        if (!read_resource_blob(runtime.executable, executable_data, error) ||
            !read_resource_blob(runtime.library, library_data, error) ||
            !read_resource_blob(runtime_root / L"7z-backend-manifest.json", manifest_data, error) ||
            !read_resource_blob(runtime_root / L"NOTICE-7ZIP.txt", notice_data, error) ||
            !update_rcdata_resource(update, k7zExeResourceId, executable_data, error) ||
            !update_rcdata_resource(update, k7zDllResourceId, library_data, error) ||
            !update_rcdata_resource(update, k7zManifestResourceId, manifest_data, error) ||
            !update_rcdata_resource(update, k7zNoticeResourceId, notice_data, error)) {
            EndUpdateResourceW(update, TRUE);
            return false;
        }
    }
    if (!request.icon_path.empty()) {
        std::vector<std::vector<std::uint8_t>> images;
        std::vector<std::uint8_t> group;
        if (!read_icon_resources(request.icon_path, images, group, error)) {
            EndUpdateResourceW(update, TRUE);
            return false;
        }
        for (size_t index = 0; index < images.size(); ++index) {
            if (!UpdateResourceW(update, MAKEINTRESOURCEW(kRtIcon),
                                 MAKEINTRESOURCEW(static_cast<WORD>(index + 1)),
                                 MAKELANGID(LANG_NEUTRAL, SUBLANG_NEUTRAL),
                                 images[index].data(),
                                 static_cast<DWORD>(images[index].size()))) {
                const DWORD last_error = GetLastError();
                EndUpdateResourceW(update, TRUE);
                error = L"icon resource update failed (Win32 " +
                        std::to_wstring(last_error) + L")";
                return false;
            }
        }
        if (!UpdateResourceW(update, MAKEINTRESOURCEW(kRtGroupIcon),
                             MAKEINTRESOURCEW(1),
                             MAKELANGID(LANG_NEUTRAL, SUBLANG_NEUTRAL),
                             group.data(), static_cast<DWORD>(group.size()))) {
            const DWORD last_error = GetLastError();
            EndUpdateResourceW(update, TRUE);
            error = L"group icon resource update failed (Win32 " +
                    std::to_wstring(last_error) + L")";
            return false;
        }
    }
    if (!request.product_version.empty()) {
        std::vector<std::uint8_t> version_data;
        if (!build_version_resource(request.product_version, version_data, error)) {
            EndUpdateResourceW(update, TRUE);
            return false;
        }
        if (!UpdateResourceW(update, MAKEINTRESOURCEW(kRtVersion), MAKEINTRESOURCEW(1),
                             MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US), version_data.data(),
                             static_cast<DWORD>(version_data.size()))) {
            const DWORD last_error = GetLastError();
            EndUpdateResourceW(update, TRUE);
            error = L"version resource update failed (Win32 " +
                    std::to_wstring(last_error) + L")";
            return false;
        }
    }
    if (!EndUpdateResourceW(update, FALSE)) {
        error = L"EndUpdateResourceW failed (Win32 " + std::to_wstring(GetLastError()) + L")";
        return false;
    }
    return true;
}

bool create_7z_archive(const PackRequest& request, const std::filesystem::path& archive,
                       std::wstring& error) {
    if (!reject_reparse_tree(request.source_dir, error)) return false;
    SevenZipRuntime runtime;
    if (!validate_7z_runtime(runtime, error)) return false;
    std::wstring level = L"9";
    const auto requested_level = lower(request.compression_level);
    if (requested_level == L"仅存储") level = L"0";
    else if (requested_level == L"极速压缩") level = L"1";
    else if (requested_level == L"快速压缩") level = L"3";
    else if (requested_level == L"标准压缩") level = L"5";
    else if (requested_level == L"最大压缩") level = L"7";
    std::wstring command = quote(runtime.executable.wstring()) + L" a -t7z " +
        quote(archive.wstring()) + L" * -r -y -bd -mx=" + level;
    if (!request.archive_password.empty()) command += L" -p" + quote(request.archive_password);
    DWORD exit_code = 1;
    std::wstring diagnostics;
    if (!run_process_capture(runtime.executable, command, request.source_dir,
                             exit_code, diagnostics, error)) return false;
    if (exit_code != 0) {
        error = L"bundled 7-Zip failed with exit code " + std::to_wstring(exit_code) +
                L"\r\n" + diagnostics;
        return false;
    }
    std::error_code ec;
    const auto size = std::filesystem::file_size(archive, ec);
    if (ec || size == 0 || size > kMax7zArchiveBytes) {
        error = L"bundled 7-Zip produced an invalid archive";
        return false;
    }
    return true;
}

bool extract_7z_archive(const std::filesystem::path& archive,
                        const std::filesystem::path& destination,
                        const std::wstring& password,
                        std::wstring& error) {
    SevenZipRuntime runtime;
    if (!validate_7z_runtime(runtime, error)) return false;
    const std::wstring password_switch = password.empty() ? L"" : L" -p" + quote(password);
    const std::wstring list_command = quote(runtime.executable.wstring()) + L" l -slt " +
        quote(archive.wstring()) + password_switch + L" -bd";
    DWORD list_exit_code = 1;
    std::wstring listing;
    if (!run_process_capture(runtime.executable, list_command, destination,
                             list_exit_code, listing, error)) return false;
    if (list_exit_code != 0) {
        error = L"bundled 7-Zip listing failed with exit code " +
                std::to_wstring(list_exit_code) + L"\r\n" + listing;
        return false;
    }
    std::uint64_t listed_bytes = 0;
    std::uint32_t listed_files = 0;
    bool first_path_line = true;
    size_t cursor = 0;
    while (cursor < listing.size()) {
        const size_t line_end = listing.find_first_of(L"\r\n", cursor);
        const auto line = listing.substr(cursor,
                                         line_end == std::wstring::npos ? line_end : line_end - cursor);
        if (line.rfind(L"Size = ", 0) == 0) {
            try {
                const auto value = std::stoull(line.substr(7));
                if (value > kMaxExtractedBytes - std::min(listed_bytes, kMaxExtractedBytes)) {
                    error = L"7-Zip archive exceeds the uncompressed size limit";
                    return false;
                }
                listed_bytes += value;
            } catch (...) {
                error = L"7-Zip archive contains an invalid size listing";
                return false;
            }
        } else if (line.rfind(L"Path = ", 0) == 0 && line.size() > 7) {
            const auto listed_path = line.substr(7);
            if (first_path_line) {
                first_path_line = false;
                if (line_end == std::wstring::npos) break;
                cursor = listing.find_first_not_of(L"\r\n", line_end);
                if (cursor == std::wstring::npos) break;
                continue;
            }
            if (!safe_relative(listed_path)) {
                error = L"7-Zip archive contains an unsafe path";
                return false;
            }
            if (++listed_files > kMaxExtractedFiles) {
                error = L"7-Zip archive exceeds the file-count limit";
                return false;
            }
        }
        if (line_end == std::wstring::npos) break;
        cursor = listing.find_first_not_of(L"\r\n", line_end);
        if (cursor == std::wstring::npos) break;
    }
    const std::wstring command = quote(runtime.executable.wstring()) + L" x " +
        quote(archive.wstring()) + password_switch + L" -o" + quote(destination.wstring()) + L" -y -bd";
    DWORD exit_code = 1;
    std::wstring diagnostics;
    if (!run_process_capture(runtime.executable, command, destination,
                             exit_code, diagnostics, error)) return false;
    if (exit_code != 0) {
        error = L"bundled 7-Zip extraction failed with exit code " +
                std::to_wstring(exit_code) + L"\r\n" + diagnostics;
        return false;
    }
    return true;
}

bool apply_requested_packer(const PackRequest& request, const std::filesystem::path& target, std::wstring& error) {
    const auto packer = lower(request.packer);
    if (packer.empty() || packer == L"不加壳" || packer == L"none") return true;
    (void)target;
    error = L"当前自包含版本不包含外部加壳工具：" + request.packer;
    return false;
}

PackResult pack_7z_sfx(const PackRequest& request) {
    std::wstring error;
    if (!validate_common(request, error)) return {false, std::move(error)};
    const auto builder = g_sfx_stub_path.empty() ? self_path() : g_sfx_stub_path;
    if (builder.empty()) return {false, L"cannot locate builder executable"};
    if (lower(builder.wstring()) == lower(request.output_exe.wstring()))
        return {false, L"output EXE cannot overwrite the running builder"};
    const bool has_arch_entries = !request.entry_point_x86.empty() && !request.entry_point_x64.empty();
    const auto archive_version = request.splash_path.empty()
        ? (has_arch_entries ? kArchive7zArchVersion : kArchive7zVersion)
        : kArchive7zSplashVersion;
    const auto entry = to_utf8(request.entry_point.generic_wstring());
    const auto entry_x86 = to_utf8(request.entry_point_x86.generic_wstring());
    const auto entry_x64 = to_utf8(request.entry_point_x64.generic_wstring());
    if (entry.empty() || entry.size() > kMaxBytes) return {false, L"entry point cannot be represented as UTF-8"};
    if (request.forwarded_args.size() > kMaxFiles) return {false, L"too many forwarded arguments"};
    const auto archive = temp_output(request.output_exe, error);
    if (archive.empty()) return {false, std::move(error)};
    auto cleanup_archive = [&] { std::error_code ec; std::filesystem::remove(archive, ec); };
    if (!create_7z_archive(request, archive, error)) { cleanup_archive(); return {false, std::move(error)}; }
    const auto temporary = temp_output(request.output_exe, error);
    if (temporary.empty()) { cleanup_archive(); return {false, std::move(error)}; }
    auto cleanup = [&] { std::error_code ec; std::filesystem::remove(temporary, ec); std::filesystem::remove(archive, ec); };
    if (!CopyFileW(builder.c_str(), temporary.c_str(), FALSE)) { cleanup(); return {false, L"cannot copy builder"}; }
    if (!apply_requested_packer(request, temporary, error)) { cleanup(); return {false, std::move(error)}; }
    std::ofstream out(temporary, std::ios::binary | std::ios::app);
    if (!out) { cleanup(); return {false, L"cannot open temporary SFX"}; }
    const auto offset = static_cast<std::uint64_t>(std::filesystem::file_size(temporary));
    std::uint32_t crc = 0xffffffffu;
    if (!write_part(out, kArchive7zMagic, sizeof(kArchive7zMagic), crc) ||
         !write_part(out, archive_version, crc) ||
        !write_part(out, static_cast<std::uint32_t>(entry.size()), crc) ||
        !write_part(out, static_cast<std::uint32_t>(request.forwarded_args.size()), crc) ||
        !write_part(out, static_cast<std::uint64_t>(std::filesystem::file_size(archive)), crc) ||
         !write_part(out, entry.data(), entry.size(), crc) ||
         (has_arch_entries && (entry_x86.size() > kMaxBytes || entry_x64.size() > kMaxBytes ||
          !write_part(out, static_cast<std::uint32_t>(entry_x86.size()), crc) ||
          !write_part(out, entry_x86.data(), entry_x86.size(), crc) ||
          !write_part(out, static_cast<std::uint32_t>(entry_x64.size()), crc) ||
          !write_part(out, entry_x64.data(), entry_x64.size(), crc)))) {
        cleanup(); return {false, L"cannot write 7-Zip SFX manifest"};
    }
    for (const auto& argument : request.forwarded_args) {
        const auto encoded = to_utf8(argument);
        if (encoded.size() > kMaxBytes ||
            !write_part(out, static_cast<std::uint32_t>(encoded.size()), crc) ||
            !write_part(out, encoded.data(), encoded.size(), crc)) {
            cleanup(); return {false, L"cannot write 7-Zip SFX arguments"};
        }
    }
    const auto url = to_utf8(request.popup_url);
    const auto popup = to_utf8(request.popup_text);
    std::string splash;
    if (!request.splash_path.empty()) {
        std::error_code splash_error;
        const auto relative_splash = std::filesystem::relative(request.splash_path, request.source_dir, splash_error);
        if (splash_error || relative_splash.empty() || relative_splash.native().rfind(L"..", 0) == 0) {
            cleanup();
            return {false, L"splash image must be inside the source directory"};
        }
        splash = to_utf8(relative_splash.generic_wstring());
    }
    const std::uint32_t runtime_flags = runtime_flags_for(request);
    if (url.size() > kMaxBytes || popup.size() > kMaxBytes ||
        !write_part(out, static_cast<std::uint32_t>(url.size()), crc) ||
        !write_part(out, url.data(), url.size(), crc) ||
        !write_part(out, static_cast<std::uint32_t>(popup.size()), crc) ||
        !write_part(out, popup.data(), popup.size(), crc) ||
        !write_part(out, runtime_flags, crc) ||
        (archive_version >= kArchive7zSplashVersion &&
         (!write_part(out, static_cast<std::uint32_t>(splash.size()), crc) ||
          !write_part(out, splash.data(), splash.size(), crc) ||
          !write_part(out, static_cast<std::uint32_t>(request.splash_seconds), crc))) ||
        !write_part(out, static_cast<std::uint32_t>(to_utf8(request.archive_password).size()), crc) ||
        !write_part(out, to_utf8(request.archive_password).data(), to_utf8(request.archive_password).size(), crc)) {
        cleanup(); return {false, L"cannot write 7-Zip SFX notification data"};
    }
    std::ifstream input(archive, std::ios::binary);
    std::vector<char> buffer(64 * 1024);
    while (input) {
        input.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
        const auto count = input.gcount();
        if (count > 0 && !write_part(out, buffer.data(), static_cast<size_t>(count), crc)) {
            cleanup(); return {false, L"cannot write 7-Zip SFX payload"};
        }
    }
    if (!input.eof()) { cleanup(); return {false, L"cannot read 7-Zip archive"}; }
    out.flush();
    if (!out) { cleanup(); return {false, L"cannot flush 7-Zip SFX"}; }
    const auto length = static_cast<std::uint64_t>(std::filesystem::file_size(temporary)) - offset;
    crc ^= 0xffffffffu;
    if (!out.write(kFooterMagic, sizeof(kFooterMagic)) || !write_plain(out, kVersion) ||
        !write_plain(out, std::uint32_t(0)) || !write_plain(out, offset) ||
        !write_plain(out, length) || !write_plain(out, crc) || !write_plain(out, std::uint32_t(0))) {
        cleanup(); return {false, L"cannot write 7-Zip SFX footer"};
    }
    out.close();
    if (!out) { cleanup(); return {false, L"cannot close 7-Zip SFX"}; }
    const auto resource_temporary = temp_output(request.output_exe, error);
    if (!resource_temporary.empty() && CopyFileW(builder.c_str(), resource_temporary.c_str(), FALSE)) {
        std::wstring resource_error;
        if (embed_sfx_resource(resource_temporary, temporary, offset, length, crc, request, resource_error)) {
            cleanup();
            if (!MoveFileExW(resource_temporary.c_str(), request.output_exe.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
                std::error_code ec; std::filesystem::remove(resource_temporary, ec);
                return {false, L"cannot publish 7-Zip SFX output (Win32 " + std::to_wstring(GetLastError()) + L")"};
            }
            return {true, request.output_exe.wstring()};
        }
        std::error_code ec; std::filesystem::remove(resource_temporary, ec); error = std::move(resource_error);
    }
    cleanup();
    return {false, L"cannot embed 7-Zip SFX runtime: " + error};
}

} // namespace

BackendKind SfxBackend::kind() const noexcept { return BackendKind::Sfx; }
BackendCapabilities SfxBackend::capabilities() const noexcept { return {true, false, false, false, false}; }
bool SfxBackend::validate(const PackRequest& r, std::wstring& e) const { return validate_common(r, e); }

PackResult SfxBackend::pack(const PackRequest& r) const {
    const auto compression = lower(r.compression);
    if (compression == L"7z") return pack_7z_sfx(r);
    std::wstring e;
    if (!validate(r, e)) return {false, std::move(e)};
    const auto builder = g_sfx_stub_path.empty() ? self_path() : g_sfx_stub_path;
    if (builder.empty()) return {false, L"cannot locate builder executable"};
    if (lower(builder.wstring()) == lower(r.output_exe.wstring()))
        return {false, L"output EXE cannot overwrite the running builder"};
    std::vector<FileItem> files;
    if (!collect(r, files, e)) return {false, std::move(e)};
    const bool has_arch_entries = !r.entry_point_x86.empty() && !r.entry_point_x64.empty();
    const auto store_version = has_arch_entries ? kStoreArchVersion : kStoreRuntimeVersion;
    const auto entry = to_utf8(r.entry_point.generic_wstring());
    const auto entry_x86 = to_utf8(r.entry_point_x86.generic_wstring());
    const auto entry_x64 = to_utf8(r.entry_point_x64.generic_wstring());
    if (entry.empty() || entry.size() > kMaxBytes)
        return {false, L"entry point cannot be represented as UTF-8"};
    if (r.forwarded_args.size() > kMaxFiles)
        return {false, L"too many forwarded arguments"};
    const auto temporary = temp_output(r.output_exe, e);
    if (temporary.empty()) return {false, std::move(e)};
    auto cleanup = [&] { std::error_code ignored; std::filesystem::remove(temporary, ignored); };
    if (!CopyFileW(builder.c_str(), temporary.c_str(), FALSE)) {
        cleanup(); return {false, L"cannot copy builder"};
    }
    if (!apply_requested_packer(r, temporary, e)) { cleanup(); return {false, std::move(e)}; }
    std::ofstream out(temporary, std::ios::binary | std::ios::app);
    if (!out) { cleanup(); return {false, L"cannot open temporary SFX"}; }
    const auto offset = static_cast<uint64_t>(std::filesystem::file_size(temporary));
    std::uint32_t crc = 0xffffffffu;
    if (!write_part(out, kArchiveMagic, sizeof(kArchiveMagic), crc) ||
         !write_part(out, store_version, crc) ||
        !write_part(out, static_cast<std::uint32_t>(files.size()), crc) ||
        !write_part(out, static_cast<std::uint32_t>(entry.size()), crc) ||
        !write_part(out, static_cast<std::uint32_t>(r.forwarded_args.size()), crc) ||
         !write_part(out, entry.data(), entry.size(), crc) ||
         (has_arch_entries && (entry_x86.size() > kMaxBytes || entry_x64.size() > kMaxBytes ||
          !write_part(out, static_cast<std::uint32_t>(entry_x86.size()), crc) ||
          !write_part(out, entry_x86.data(), entry_x86.size(), crc) ||
          !write_part(out, static_cast<std::uint32_t>(entry_x64.size()), crc) ||
          !write_part(out, entry_x64.data(), entry_x64.size(), crc)))) {
        cleanup(); return {false, L"cannot write SFX manifest"};
    }
    for (const auto& arg : r.forwarded_args) {
        const auto encoded = to_utf8(arg);
        if (encoded.size() > kMaxBytes ||
            !write_part(out, static_cast<std::uint32_t>(encoded.size()), crc) ||
            !write_part(out, encoded.data(), encoded.size(), crc)) {
            cleanup(); return {false, L"cannot write SFX arguments"};
        }
    }
    if (!write_part(out, runtime_flags_for(r), crc)) {
        cleanup(); return {false, L"cannot write SFX runtime options"};
    }
    for (const auto& file : files) {
        if (!write_part(out, static_cast<std::uint32_t>(file.relative.size()), crc) ||
            !write_part(out, file.size, crc) ||
            !write_part(out, file.relative.data(), file.relative.size(), crc)) {
            cleanup(); return {false, L"cannot write SFX metadata"};
        }
        std::ifstream input(file.absolute, std::ios::binary);
        if (!input) { cleanup(); return {false, L"cannot read source file"}; }
        std::vector<char> buffer(64 * 1024);
        while (input) {
            input.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
            const auto count = input.gcount();
            if (count > 0 && !write_part(out, buffer.data(), static_cast<size_t>(count), crc)) {
                cleanup(); return {false, L"cannot write SFX payload"};
            }
        }
        if (!input.eof()) { cleanup(); return {false, L"cannot finish source read"}; }
    }
    out.flush();
    if (!out) { cleanup(); return {false, L"cannot flush SFX"}; }
    const auto length = static_cast<uint64_t>(std::filesystem::file_size(temporary)) - offset;
    crc ^= 0xffffffffu;
    if (!out.write(kFooterMagic, sizeof(kFooterMagic))) {
        cleanup(); return {false, L"cannot write SFX footer"};
    }
    if (!write_plain(out, kVersion) ||
        !write_plain(out, std::uint32_t(0)) ||
        !write_plain(out, offset) || !write_plain(out, length) ||
        !write_plain(out, crc) || !write_plain(out, std::uint32_t(0))) {
        cleanup(); return {false, L"cannot write SFX footer"};
    }
    out.close();
    if (!out) { cleanup(); return {false, L"cannot close SFX"}; }
    const auto resource_temporary = temp_output(r.output_exe, e);
    if (!resource_temporary.empty() &&
        CopyFileW(builder.c_str(), resource_temporary.c_str(), FALSE)) {
        std::wstring resource_error;
        if (embed_sfx_resource(resource_temporary, temporary, offset, length, crc,
                               r, resource_error)) {
            cleanup();
            if (!MoveFileExW(resource_temporary.c_str(), r.output_exe.c_str(),
                             MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
                std::error_code ignored;
                std::filesystem::remove(resource_temporary, ignored);
                return {false, L"cannot publish resource-backed SFX output (Win32 " +
                                std::to_wstring(GetLastError()) + L")"};
            }
            return {true, r.output_exe.wstring()};
        }
        std::error_code ignored;
        std::filesystem::remove(resource_temporary, ignored);
        e = std::move(resource_error);
    } else if (!resource_temporary.empty()) {
        std::error_code ignored;
        std::filesystem::remove(resource_temporary, ignored);
    }
    if (!MoveFileExW(temporary.c_str(), r.output_exe.c_str(),
                     MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        cleanup(); return {false, L"cannot publish SFX output (Win32 " +
                                std::to_wstring(GetLastError()) + L")"};
    }
    return {true, r.output_exe.wstring() +
                    L" (resource embedding unavailable; appended SFRP2 fallback used: " +
                    e + L")"};
}

BackendKind EnigmaBackend::kind() const noexcept { return BackendKind::EnigmaVirtualBox; }
BackendCapabilities EnigmaBackend::capabilities() const noexcept { return {false, true, true, true, false}; }
bool EnigmaBackend::validate(const PackRequest& r, std::wstring& e) const {
    if (!enigma_available()) {
        e = L"Enigma Virtual Box integration is unavailable: bundled enigmavbconsole.exe was not found";
        return false;
    }
    return validate_common(r, e);
}
PackResult EnigmaBackend::pack(const PackRequest& r) const {
    std::wstring e; if (!validate(r, e)) return {false, std::move(e)};
    return {false, L"Enigma Virtual Box integration is not enabled in this build"};
}
std::wstring architecture_status() {
    return std::wstring(L"pack-core-cpp/0.2.0 | SFX backend=available (PE RCDATA resource; appended fallback) | Enigma backend=") +
           (enigma_available() ? L"detected (adapter unavailable)"
                               : L"unavailable (console not found)");
}
std::filesystem::path bundled_enigma_console() {
    const auto root = self_path().parent_path();
    if (root.empty()) return {};
    const std::filesystem::path candidates[] = {
        root / L"enigmavbconsole.exe",
        root / L"backends" / L"enigma" / L"enigmavbconsole.exe",
        root / L"tools" / L"enigma" / L"enigmavbconsole.exe"};
    for (const auto& p : candidates) {
        std::error_code ec;
        if (std::filesystem::is_regular_file(p, ec) && !reparse(p)) return p;
    }
    return {};
}
bool enigma_available() noexcept {
    try { return !bundled_enigma_console().empty(); } catch (...) { return false; }
}
std::wstring backend_name(BackendKind k) {
    return k == BackendKind::Sfx
        ? L"SFX (PE resource-backed Store/7z single-file; legacy appended Store fallback)"
        : L"Enigma Virtual Box (external backend; not enabled)";
}
std::unique_ptr<PackBackend> make_backend(BackendKind k) {
    if (k == BackendKind::Sfx) return std::make_unique<SfxBackend>();
    if (k == BackendKind::EnigmaVirtualBox) return std::make_unique<EnigmaBackend>();
    return nullptr;
}

bool run_sfx_file(const std::filesystem::path& self, int& code, std::wstring& e) {
    std::error_code ec;
    const auto total = std::filesystem::file_size(self, ec);
    if (ec || total < kFooterSize) return false;
    std::ifstream in(self, std::ios::binary);
    if (!in) return false;
    uint64_t offset = 0, length = 0; uint32_t expected = 0;
    if (!read_footer(in, total, offset, length, expected)) {
        in.clear(); in.seekg(static_cast<std::streamoff>(total - kFooterSize));
        char marker[8]{}; in.read(marker, 8);
        if (in && std::memcmp(marker, kFooterMagic, 8) == 0)
            e = L"SFX footer is invalid or truncated";
        else return false;
        return true;
    }
    in.clear(); in.seekg(static_cast<std::streamoff>(offset));
    uint64_t pos = offset, end = offset + length; uint32_t crc = 0xffffffffu;
    char magic[8]{};
    if (!read_part(in, magic, 8, pos, end, crc) ||
        (std::memcmp(magic, kArchiveMagic, 8) != 0 &&
         std::memcmp(magic, kArchive7zMagic, 8) != 0)) {
        e = L"SFX archive header is invalid"; return true;
    }
    if (std::memcmp(magic, kArchive7zMagic, 8) == 0) {
        uint32_t version = 0, entry_size = 0, arg_count = 0;
        uint64_t archive_size = 0;
        if (!read_part(in, version, pos, end, crc) ||
             (version != 1 && version != 2 && version != kArchive7zVersion && version != kArchive7zArchVersion && version != kArchive7zSplashVersion) ||
            !read_part(in, entry_size, pos, end, crc) ||
            !read_part(in, arg_count, pos, end, crc) ||
            !read_part(in, archive_size, pos, end, crc) ||
             (version != 1 && version != 2 && version != kArchive7zVersion && version != kArchive7zArchVersion) || entry_size == 0 || entry_size > kMaxBytes ||
            arg_count > kMaxFiles || archive_size > kMax7zArchiveBytes) {
            e = L"7-Zip SFX manifest is invalid"; return true;
        }
        std::string entry8;
        if (!read_string(in, entry8, entry_size, pos, end, crc)) {
            e = L"7-Zip SFX entry point is invalid"; return true;
        }
        std::wstring entry;
        if (!from_utf8(entry8, entry) || !safe_relative(entry)) {
            e = L"7-Zip SFX entry point is unsafe"; return true;
        }
        if (version >= kArchive7zArchVersion) {
            uint32_t x86_size = 0, x64_size = 0;
            std::string x86_8, x64_8;
            std::wstring x86, x64;
            if (!read_part(in, x86_size, pos, end, crc) || x86_size == 0 || x86_size > kMaxBytes ||
                !read_string(in, x86_8, x86_size, pos, end, crc) ||
                !read_part(in, x64_size, pos, end, crc) || x64_size == 0 || x64_size > kMaxBytes ||
                !read_string(in, x64_8, x64_size, pos, end, crc) ||
                !from_utf8(x86_8, x86) || !from_utf8(x64_8, x64) ||
                !safe_relative(x86) || !safe_relative(x64)) {
                e = L"7-Zip SFX architecture entry data is invalid"; return true;
            }
            entry = running_on_64bit_windows() ? x64 : x86;
        }
        std::vector<std::wstring> args;
        args.reserve(arg_count);
        for (uint32_t i = 0; i < arg_count; ++i) {
            uint32_t n = 0; std::string a8; std::wstring a;
            if (!read_part(in, n, pos, end, crc) || n > kMaxBytes ||
                !read_string(in, a8, n, pos, end, crc) || !from_utf8(a8, a)) {
                e = L"7-Zip SFX arguments are invalid"; return true;
            }
            args.push_back(std::move(a));
        }
        std::wstring popup_url;
        std::wstring popup_text;
        std::wstring splash_path;
        std::uint32_t splash_seconds = 0;
        std::wstring archive_password;
        std::uint32_t runtime_flags = 0;
        if (version >= 2) {
            uint32_t url_size = 0, popup_size = 0;
            std::string url8, popup8;
            if (!read_part(in, url_size, pos, end, crc) || url_size > kMaxBytes ||
                !read_string(in, url8, url_size, pos, end, crc) ||
                !read_part(in, popup_size, pos, end, crc) || popup_size > kMaxBytes ||
                !read_string(in, popup8, popup_size, pos, end, crc) ||
                !read_part(in, runtime_flags, pos, end, crc) ||
                !from_utf8(url8, popup_url) || !from_utf8(popup8, popup_text)) {
                e = L"7-Zip SFX notification data is invalid"; return true;
            }
            if (version >= kArchive7zSplashVersion) {
                uint32_t splash_size = 0;
                std::string splash8;
                if (!read_part(in, splash_size, pos, end, crc) || splash_size > kMaxBytes ||
                    !read_string(in, splash8, splash_size, pos, end, crc) ||
                    !read_part(in, splash_seconds, pos, end, crc) ||
                    !from_utf8(splash8, splash_path) || !safe_relative(splash_path)) {
                    e = L"7-Zip SFX splash data is invalid"; return true;
                }
            }
        }
        if (version >= kArchive7zVersion) {
            uint32_t password_size = 0;
            std::string password8;
            if (!read_part(in, password_size, pos, end, crc) || password_size > kMaxBytes ||
                !read_string(in, password8, password_size, pos, end, crc) ||
                !from_utf8(password8, archive_password)) {
                e = L"7-Zip SFX password data is invalid"; return true;
            }
        }
        std::filesystem::path root;
        if (!make_temp_dir(root, e)) return true;
        auto clean = [&] { std::error_code x; std::filesystem::remove_all(root, x); };
        const auto archive_path = root / L"payload.7z";
        std::ofstream archive_output(archive_path, std::ios::binary | std::ios::trunc);
        if (!archive_output) { clean(); e = L"cannot create extracted 7-Zip archive"; return true; }
        std::vector<char> archive_buffer(64 * 1024);
        uint64_t remaining = archive_size;
        while (remaining != 0) {
            const auto count = static_cast<size_t>(std::min<uint64_t>(remaining, archive_buffer.size()));
            if (!read_part(in, archive_buffer.data(), count, pos, end, crc)) {
                clean(); e = L"7-Zip SFX archive data is truncated"; return true;
            }
            archive_output.write(archive_buffer.data(), static_cast<std::streamsize>(count));
            if (!archive_output) { clean(); e = L"cannot materialize 7-Zip archive"; return true; }
            remaining -= count;
        }
        archive_output.close();
        crc ^= 0xffffffffu;
        if (pos != end || crc != expected) {
            clean(); e = L"7-Zip SFX integrity check failed"; return true;
        }
        if (!extract_7z_archive(archive_path, root, archive_password, e) ||
            !validate_extracted_tree(root, e)) { clean(); return true; }
        std::error_code ignored; std::filesystem::remove(archive_path, ignored);
        if (!std::filesystem::is_regular_file(root / entry)) {
            clean(); e = L"7-Zip SFX entry point was not extracted"; return true;
        }
        bool keep_root = false;
        if (runtime_flags & (kRunShortcut | kRunKeepRelease | kRunOpenDirectory | kRunStartup)) {
            std::filesystem::path persistent_root;
            if (!make_persistent_release_dir(root / entry, persistent_root, e)) { clean(); return true; }
            std::error_code move_error;
            std::filesystem::rename(root, persistent_root, move_error);
            if (move_error) {
                clean(); e = L"cannot keep extracted release files"; return true;
            }
            root = std::move(persistent_root);
            keep_root = true;
        }
        if (!splash_path.empty() && g_splash_callback)
            g_splash_callback(root / splash_path, static_cast<int>(splash_seconds));
        if (!popup_text.empty()) MessageBoxW(nullptr, popup_text.c_str(), L"单文件制作工具", MB_OK | MB_ICONINFORMATION);
        if (!popup_url.empty()) ShellExecuteW(nullptr, L"open", popup_url.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        if (!set_release_attributes(root, (runtime_flags & kRunHideDirectory) != 0,
                                    (runtime_flags & kRunHideFiles) != 0,
                                    (runtime_flags & kRunReadOnly) != 0)) {
            if (keep_root) clean(); e = L"cannot set release file attributes"; return true;
        }
        if ((runtime_flags & kRunStartup) && !register_startup_entry(root / entry, e)) {
            if (keep_root) clean(); return true;
        }
        if ((runtime_flags & kRunShortcut) && !create_desktop_shortcut(root / entry, e)) { clean(); return true; }
        if (!(runtime_flags & kRunSkipEntry)) run_entry(root, entry, args, runtime_flags, code, e);
        else code = 0;
        if (runtime_flags & kRunOpenDirectory) open_release_directory(root);
        if (!keep_root) clean();
        if (runtime_flags & kRunSelfDelete) schedule_self_delete();
        return true;
    }
    uint32_t version = 0, count = 0, entry_size = 0, arg_count = 0;
    if (!read_part(in, version, pos, end, crc) ||
        !read_part(in, count, pos, end, crc) ||
        !read_part(in, entry_size, pos, end, crc) ||
        !read_part(in, arg_count, pos, end, crc) ||
         (version != kVersion && version != kStoreRuntimeVersion && version != kStoreArchVersion) || count > kMaxFiles || entry_size == 0 ||
        entry_size > kMaxBytes || arg_count > kMaxFiles) {
        e = L"SFX manifest is invalid"; return true;
    }
    std::string entry8;
    if (!read_string(in, entry8, entry_size, pos, end, crc)) {
        e = L"SFX entry point is invalid"; return true;
    }
    std::wstring entry;
    if (!from_utf8(entry8, entry) || !safe_relative(entry)) {
        e = L"SFX entry point is unsafe"; return true;
    }
    if (version >= kStoreArchVersion) {
        uint32_t x86_size = 0, x64_size = 0;
        std::string x86_8, x64_8;
        std::wstring x86, x64;
        if (!read_part(in, x86_size, pos, end, crc) || x86_size == 0 || x86_size > kMaxBytes ||
            !read_string(in, x86_8, x86_size, pos, end, crc) ||
            !read_part(in, x64_size, pos, end, crc) || x64_size == 0 || x64_size > kMaxBytes ||
            !read_string(in, x64_8, x64_size, pos, end, crc) ||
            !from_utf8(x86_8, x86) || !from_utf8(x64_8, x64) ||
            !safe_relative(x86) || !safe_relative(x64)) {
            e = L"SFX architecture entry data is invalid"; return true;
        }
        entry = running_on_64bit_windows() ? x64 : x86;
    }
    std::vector<std::wstring> args;
    args.reserve(arg_count);
    for (uint32_t i = 0; i < arg_count; ++i) {
        uint32_t n = 0; std::string a8; std::wstring a;
        if (!read_part(in, n, pos, end, crc) || n > kMaxBytes ||
            !read_string(in, a8, n, pos, end, crc) || !from_utf8(a8, a)) {
            e = L"SFX arguments are invalid"; return true;
        }
        args.push_back(std::move(a));
    }
    std::uint32_t runtime_flags = 0;
    if (version >= kStoreRuntimeVersion && !read_part(in, runtime_flags, pos, end, crc)) {
        e = L"SFX runtime options are invalid"; return true;
    }
    std::filesystem::path root;
    if (!make_temp_dir(root, e)) return true;
    auto clean = [&] { std::error_code x; std::filesystem::remove_all(root, x); };
    std::set<std::wstring> names;
    std::uint64_t store_payload_bytes = 0;
    for (uint32_t i = 0; i < count; ++i) {
        uint32_t path_size = 0; uint64_t file_size = 0; std::string p8; std::wstring p;
        if (!read_part(in, path_size, pos, end, crc) || path_size == 0 ||
            path_size > kMaxBytes || !read_part(in, file_size, pos, end, crc) ||
            !read_string(in, p8, path_size, pos, end, crc) ||
            !from_utf8(p8, p) || !safe_relative(p) || !names.insert(lower(p)).second ||
            file_size > kMaxExtractedBytes - std::min(store_payload_bytes, kMaxExtractedBytes) ||
            !extract(in, root / p, file_size, pos, end, crc)) {
            clean(); e = L"SFX extraction failed"; return true;
        }
        store_payload_bytes += file_size;
    }
    crc ^= 0xffffffffu;
    if (pos != end || crc != expected) {
        clean(); e = L"SFX integrity check failed"; return true;
    }
    if (!std::filesystem::is_regular_file(root / entry)) {
        clean(); e = L"SFX entry point was not extracted"; return true;
    }
    bool keep_root = false;
    if (runtime_flags & (kRunShortcut | kRunKeepRelease | kRunOpenDirectory | kRunStartup)) {
        std::filesystem::path persistent_root;
        if (!make_persistent_release_dir(root / entry, persistent_root, e)) { clean(); return true; }
        std::error_code move_error;
        std::filesystem::rename(root, persistent_root, move_error);
        if (move_error) { clean(); e = L"cannot keep extracted files"; return true; }
        root = std::move(persistent_root); keep_root = true;
    }
    if (!set_release_attributes(root, (runtime_flags & kRunHideDirectory) != 0,
                                (runtime_flags & kRunHideFiles) != 0,
                                (runtime_flags & kRunReadOnly) != 0)) {
        if (keep_root) clean(); e = L"cannot set release file attributes"; return true;
    }
    if ((runtime_flags & kRunStartup) && !register_startup_entry(root / entry, e)) {
        if (keep_root) clean(); return true;
    }
    if (!(runtime_flags & kRunSkipEntry)) run_entry(root, entry, args, runtime_flags, code, e);
    else code = 0;
    if (runtime_flags & kRunOpenDirectory) open_release_directory(root);
    if (!keep_root) clean();
    if (runtime_flags & kRunSelfDelete) schedule_self_delete();
    return true;
}

bool try_run_embedded_sfx(int& code, std::wstring& error) {
    const auto self = self_path();
    if (self.empty()) return false;

    HRSRC resource = FindResourceW(nullptr, MAKEINTRESOURCEW(kSfxResourceId),
                                   MAKEINTRESOURCEW(10));
    if (resource) {
        const DWORD resource_size = SizeofResource(nullptr, resource);
        HGLOBAL loaded = LoadResource(nullptr, resource);
        const void* data = loaded ? LockResource(loaded) : nullptr;
        if (resource_size == 0 || resource_size > kMaxResourceBytes || !data) {
            error = L"embedded SFX RCDATA resource is invalid";
            return true;
        }
        std::filesystem::path embedded_runtime_root;
        const HRSRC embedded_exe = FindResourceW(nullptr, MAKEINTRESOURCEW(k7zExeResourceId),
                                                 MAKEINTRESOURCEW(10));
        const HRSRC embedded_dll = FindResourceW(nullptr, MAKEINTRESOURCEW(k7zDllResourceId),
                                                 MAKEINTRESOURCEW(10));
        const HRSRC embedded_manifest = FindResourceW(nullptr, MAKEINTRESOURCEW(k7zManifestResourceId),
                                                      MAKEINTRESOURCEW(10));
        const HRSRC embedded_notice = FindResourceW(nullptr, MAKEINTRESOURCEW(k7zNoticeResourceId),
                                                    MAKEINTRESOURCEW(10));
        if (embedded_exe || embedded_dll || embedded_manifest || embedded_notice) {
            if (!embedded_exe || !embedded_dll || !embedded_manifest || !embedded_notice) {
                error = L"embedded 7-Zip runtime resources are incomplete";
                return true;
            }
            wchar_t bundle_path[MAX_PATH] = {};
            const DWORD bundle_length = GetTempPathW(MAX_PATH, bundle_path);
            if (bundle_length == 0 || bundle_length >= MAX_PATH) {
                error = L"cannot obtain temporary directory for embedded 7-Zip runtime";
                return true;
            }
            wchar_t bundle_name[MAX_PATH] = {};
            if (!GetTempFileNameW(bundle_path, L"7zr", 0, bundle_name)) {
                error = L"cannot create temporary directory for embedded 7-Zip runtime";
                return true;
            }
            DeleteFileW(bundle_name);
            if (!CreateDirectoryW(bundle_name, nullptr)) {
                error = L"cannot create temporary directory for embedded 7-Zip runtime";
                return true;
            }
            const auto arch = sizeof(void*) == 8 ? L"x64" : L"x86";
            embedded_runtime_root = std::filesystem::path(bundle_name) / arch;
            std::error_code runtime_error;
            std::filesystem::create_directories(embedded_runtime_root, runtime_error);
            auto materialize = [&](HRSRC source, const std::filesystem::path& destination,
                                   DWORD maximum_size) {
                const DWORD size = SizeofResource(nullptr, source);
                HGLOBAL handle = LoadResource(nullptr, source);
                const void* bytes = handle ? LockResource(handle) : nullptr;
                if (size == 0 || size > maximum_size || !bytes) return false;
                std::ofstream output(destination, std::ios::binary | std::ios::trunc);
                if (!output) return false;
                output.write(static_cast<const char*>(bytes), size);
                output.close();
                return static_cast<bool>(output);
            };
            const DWORD expected_exe_size = sizeof(void*) == 8 ? 574464 : 355840;
            const DWORD expected_dll_size = sizeof(void*) == 8 ? 1897984 : 1312256;
            if (runtime_error ||
                !materialize(embedded_exe, embedded_runtime_root / L"7z.exe", expected_exe_size) ||
                !materialize(embedded_dll, embedded_runtime_root / L"7z.dll", expected_dll_size) ||
                !materialize(embedded_manifest, embedded_runtime_root / L"7z-backend-manifest.json", 64 * 1024) ||
                !materialize(embedded_notice, embedded_runtime_root / L"NOTICE-7ZIP.txt", 128 * 1024)) {
                std::error_code ignored; std::filesystem::remove_all(bundle_name, ignored);
                error = L"cannot materialize embedded 7-Zip runtime";
                return true;
            }
            g_embedded_7z_runtime = embedded_runtime_root;
        }
        wchar_t temp_path[MAX_PATH] = {};
        const DWORD temp_length = GetTempPathW(MAX_PATH, temp_path);
        if (temp_length == 0 || temp_length >= MAX_PATH) {
            error = L"cannot obtain temporary directory for embedded SFX";
            return true;
        }
        wchar_t temp_file[MAX_PATH] = {};
        if (GetTempFileNameW(temp_path, L"sfr", 0, temp_file) == 0) {
            error = L"cannot create temporary file for embedded SFX";
            return true;
        }
        const std::filesystem::path resource_file(temp_file);
        {
            std::ofstream output(resource_file, std::ios::binary | std::ios::trunc);
            if (!output) {
                DeleteFileW(temp_file);
                error = L"cannot write embedded SFX resource";
                return true;
            }
            output.write(static_cast<const char*>(data), resource_size);
            output.flush();
            if (!output) {
                output.close();
                DeleteFileW(temp_file);
                error = L"cannot write embedded SFX resource";
                return true;
            }
        }
        const bool handled = run_sfx_file(resource_file, code, error);
        DeleteFileW(temp_file);
        g_embedded_7z_runtime.clear();
        if (!embedded_runtime_root.empty()) {
            std::error_code ignored;
            std::filesystem::remove_all(embedded_runtime_root.parent_path(), ignored);
        }
        if (!handled && error.empty()) {
            error = L"embedded SFX resource is invalid";
        }
        return true;
    }
    return run_sfx_file(self, code, error);
}

void set_splash_callback(SplashCallback callback) noexcept {
    g_splash_callback = callback;
}

void set_sfx_stub_path(const std::filesystem::path &path) {
    g_sfx_stub_path = path;
}

bool extract_sfx_payload(const std::filesystem::path& self,
                         const std::filesystem::path& destination,
                         std::wstring& entry,
                         std::wstring& archive_password,
                         std::wstring& e) {
    // Published outputs carry the custom archive as an RCDATA resource so
    // version/icon resource updates cannot move the footer overlay. Materialize
    // that resource before parsing the portable footer format.
    HMODULE module = LoadLibraryExW(self.c_str(), nullptr, LOAD_LIBRARY_AS_DATAFILE | LOAD_LIBRARY_AS_IMAGE_RESOURCE);
    if (module) {
        HRSRC resource = FindResourceW(module, MAKEINTRESOURCEW(kSfxResourceId), RT_RCDATA);
        if (resource) {
            const DWORD resource_size = SizeofResource(module, resource);
            HGLOBAL loaded = LoadResource(module, resource);
            const void* data = loaded ? LockResource(loaded) : nullptr;
            if (!data || resource_size < kFooterSize || resource_size > kMaxResourceBytes) {
                FreeLibrary(module); e = L"单文件内置 SFX 数据无效"; return false;
            }
            wchar_t temp_path[MAX_PATH] = {};
            wchar_t temp_file[MAX_PATH] = {};
            const DWORD path_length = GetTempPathW(MAX_PATH, temp_path);
            if (!path_length || path_length >= MAX_PATH ||
                !GetTempFileNameW(temp_path, L"mng", 0, temp_file)) {
                FreeLibrary(module); e = L"无法创建单文件解包临时文件"; return false;
            }
            const std::filesystem::path materialized(temp_file);
            std::ofstream output(materialized, std::ios::binary | std::ios::trunc);
            if (!output.write(static_cast<const char*>(data), resource_size)) {
                output.close(); DeleteFileW(temp_file); FreeLibrary(module);
                e = L"无法读取单文件内置 SFX 数据"; return false;
            }
            output.close();
            FreeLibrary(module);
            const bool result = extract_sfx_payload(materialized, destination, entry,
                                                    archive_password, e);
            DeleteFileW(temp_file);
            return result;
        }
        FreeLibrary(module);
    }
    std::error_code ec;
    const auto total = std::filesystem::file_size(self, ec);
    if (ec || total < kFooterSize) { e = L"单文件格式无法识别"; return false; }
    std::ifstream in(self, std::ios::binary);
    if (!in) { e = L"无法读取单文件"; return false; }
    uint64_t offset = 0, length = 0; uint32_t expected = 0;
    if (!read_footer(in, total, offset, length, expected)) {
        e = L"单文件缺少有效的 SFX 尾部"; return false;
    }
    in.clear(); in.seekg(static_cast<std::streamoff>(offset));
    uint64_t pos = offset, end = offset + length; uint32_t crc = 0xffffffffu;
    char magic[8]{};
    if (!read_part(in, magic, 8, pos, end, crc)) {
        e = L"单文件归档头无效"; return false;
    }
    if (std::memcmp(magic, kArchiveMagic, sizeof(kArchiveMagic)) == 0) {
        uint32_t version = 0, count = 0, entry_size = 0, arg_count = 0;
        if (!read_part(in, version, pos, end, crc) ||
            (version != kVersion && version != kStoreRuntimeVersion && version != kStoreArchVersion) ||
            !read_part(in, count, pos, end, crc) || count > kMaxFiles ||
            !read_part(in, entry_size, pos, end, crc) || entry_size == 0 || entry_size > kMaxBytes ||
            !read_part(in, arg_count, pos, end, crc) || arg_count > kMaxFiles) {
            e = L"store SFX 配置数据无效"; return false;
        }
        std::string entry8;
        if (!read_string(in, entry8, entry_size, pos, end, crc) ||
            !from_utf8(entry8, entry) || !safe_relative(entry)) {
            e = L"store SFX 入口文件无效"; return false;
        }
        if (version >= kStoreArchVersion) {
            uint32_t x86_size = 0, x64_size = 0; std::string x86_8, x64_8;
            std::wstring x86, x64;
            if (!read_part(in, x86_size, pos, end, crc) || x86_size == 0 || x86_size > kMaxBytes ||
                !read_string(in, x86_8, x86_size, pos, end, crc) ||
                !read_part(in, x64_size, pos, end, crc) || x64_size == 0 || x64_size > kMaxBytes ||
                !read_string(in, x64_8, x64_size, pos, end, crc) ||
                !from_utf8(x86_8, x86) || !from_utf8(x64_8, x64) ||
                !safe_relative(x86) || !safe_relative(x64)) {
                e = L"store SFX 架构入口数据无效"; return false;
            }
            entry = running_on_64bit_windows() ? x64 : x86;
        }
        for (uint32_t i = 0; i < arg_count; ++i) {
            uint32_t n = 0; std::string unused;
            if (!read_part(in, n, pos, end, crc) || n > kMaxBytes ||
                !read_string(in, unused, n, pos, end, crc)) {
                e = L"store SFX 参数数据无效"; return false;
            }
        }
        uint32_t runtime_flags = 0;
        if (version >= kStoreRuntimeVersion) {
            if (!read_part(in, runtime_flags, pos, end, crc)) {
                e = L"store SFX 运行选项无效"; return false;
            }
        }
        if ((runtime_flags & (kRunProtect | kRunProhibitExtract)) != 0) {
            e = L"该单文件已启用防修改，不能提取或修改";
            return false;
        }
        std::error_code destination_error;
        std::filesystem::create_directories(destination, destination_error);
        if (destination_error) { e = L"无法创建解包目录"; return false; }
        std::set<std::wstring> names;
        uint64_t extracted_bytes = 0;
        for (uint32_t i = 0; i < count; ++i) {
            uint32_t path_size = 0; uint64_t file_size = 0; std::string path8; std::wstring path;
            if (!read_part(in, path_size, pos, end, crc) || path_size == 0 || path_size > kMaxBytes ||
                !read_part(in, file_size, pos, end, crc) || file_size > kMaxExtractedBytes - std::min(extracted_bytes, kMaxExtractedBytes) ||
                !read_string(in, path8, path_size, pos, end, crc) || !from_utf8(path8, path) ||
                !safe_relative(path) || !names.insert(lower(path)).second ||
                !extract(in, destination / path, file_size, pos, end, crc)) {
                std::filesystem::remove_all(destination, destination_error);
                e = L"store SFX 提取失败"; return false;
            }
            extracted_bytes += file_size;
        }
        crc ^= 0xffffffffu;
        if (pos != end || crc != expected || !std::filesystem::is_regular_file(destination / entry)) {
            std::filesystem::remove_all(destination, destination_error);
            e = L"store SFX 完整性校验失败"; return false;
        }
        archive_password.clear();
        return true;
    }
    if (std::memcmp(magic, kArchive7zMagic, sizeof(kArchive7zMagic)) != 0) {
        e = L"当前单文件不是本程序生成的 SFX"; return false;
    }
    uint32_t version = 0, entry_size = 0, arg_count = 0;
    uint64_t archive_size = 0;
    if (!read_part(in, version, pos, end, crc) ||
         (version != 1 && version != 2 && version != kArchive7zVersion && version != kArchive7zArchVersion && version != kArchive7zSplashVersion) ||
        !read_part(in, entry_size, pos, end, crc) ||
        !read_part(in, arg_count, pos, end, crc) ||
        !read_part(in, archive_size, pos, end, crc) ||
        entry_size == 0 || entry_size > kMaxBytes || arg_count > kMaxFiles ||
        archive_size > kMax7zArchiveBytes) {
        e = L"7z SFX 配置数据无效"; return false;
    }
    std::string entry8;
    if (!read_string(in, entry8, entry_size, pos, end, crc) ||
        !from_utf8(entry8, entry) || !safe_relative(entry)) {
        e = L"7z SFX 入口文件无效"; return false;
    }
    if (version >= kArchive7zArchVersion) {
        uint32_t x86_size = 0, x64_size = 0;
        std::string x86_8, x64_8;
        std::wstring x86, x64;
        if (!read_part(in, x86_size, pos, end, crc) || x86_size == 0 || x86_size > kMaxBytes ||
            !read_string(in, x86_8, x86_size, pos, end, crc) ||
            !read_part(in, x64_size, pos, end, crc) || x64_size == 0 || x64_size > kMaxBytes ||
            !read_string(in, x64_8, x64_size, pos, end, crc) ||
            !from_utf8(x86_8, x86) || !from_utf8(x64_8, x64) ||
            !safe_relative(x86) || !safe_relative(x64)) {
            e = L"7z SFX 架构入口数据无效"; return false;
        }
        entry = running_on_64bit_windows() ? x64 : x86;
    }
    for (uint32_t i = 0; i < arg_count; ++i) {
        uint32_t n = 0; std::string unused;
        if (!read_part(in, n, pos, end, crc) || n > kMaxBytes ||
            !read_string(in, unused, n, pos, end, crc)) {
            e = L"7z SFX 参数数据无效"; return false;
        }
    }
    uint32_t runtime_flags = 0;
    if (version >= 2) {
        uint32_t url_size = 0, popup_size = 0; std::string unused;
        if (!read_part(in, url_size, pos, end, crc) || url_size > kMaxBytes ||
            !read_string(in, unused, url_size, pos, end, crc) ||
            !read_part(in, popup_size, pos, end, crc) || popup_size > kMaxBytes ||
            !read_string(in, unused, popup_size, pos, end, crc) ||
            !read_part(in, runtime_flags, pos, end, crc)) {
            e = L"7z SFX 通知配置无效"; return false;
        }
        if (version >= kArchive7zSplashVersion) {
            uint32_t splash_size = 0, splash_seconds = 0;
            if (!read_part(in, splash_size, pos, end, crc) || splash_size > kMaxBytes ||
                !read_string(in, unused, splash_size, pos, end, crc) ||
                !read_part(in, splash_seconds, pos, end, crc)) {
                e = L"7z SFX 闪屏配置无效"; return false;
            }
        }
    }
    if ((runtime_flags & (kRunProtect | kRunProhibitExtract)) != 0) {
        e = L"该单文件已启用防修改，不能提取或修改";
        return false;
    }
    archive_password.clear();
    if (version >= kArchive7zVersion) {
        uint32_t password_size = 0; std::string password8;
        if (!read_part(in, password_size, pos, end, crc) || password_size > kMaxBytes ||
            !read_string(in, password8, password_size, pos, end, crc) ||
            !from_utf8(password8, archive_password)) {
            e = L"7z SFX 密码数据无效"; return false;
        }
    }
    std::filesystem::create_directories(destination, ec);
    if (ec) { e = L"无法创建解包目录"; return false; }
    const auto archive_path = destination / L".sindre_payload.7z";
    std::filesystem::remove(archive_path, ec);
    std::ofstream archive_output(archive_path, std::ios::binary | std::ios::trunc);
    if (!archive_output) { e = L"无法写入临时 7z 文件"; return false; }
    std::vector<char> buffer(64 * 1024);
    uint64_t remaining = archive_size;
    while (remaining != 0) {
        const auto count = static_cast<size_t>(std::min<uint64_t>(remaining, buffer.size()));
        if (!read_part(in, buffer.data(), count, pos, end, crc)) {
            archive_output.close(); std::filesystem::remove_all(destination, ec);
            e = L"7z SFX 数据不完整"; return false;
        }
        archive_output.write(buffer.data(), static_cast<std::streamsize>(count));
        if (!archive_output) {
            archive_output.close(); std::filesystem::remove_all(destination, ec);
            e = L"无法保存临时 7z 文件"; return false;
        }
        remaining -= count;
    }
    archive_output.close();
    crc ^= 0xffffffffu;
    if (pos != end || crc != expected) {
        std::filesystem::remove_all(destination, ec);
        e = L"7z SFX 完整性校验失败"; return false;
    }
    if (!extract_7z_archive(archive_path, destination, archive_password, e) ||
        !validate_extracted_tree(destination, e) ||
        !std::filesystem::is_regular_file(destination / entry)) {
        std::filesystem::remove_all(destination, ec);
        if (e.empty()) e = L"7z SFX 解包失败";
        return false;
    }
    std::filesystem::remove(archive_path, ec);
    return true;
}
} // namespace sindre::pack













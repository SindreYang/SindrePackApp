# Sindre Pack

Sindre Pack is a Windows x64 single-file packaging tool. The supported
implementation is the native C++/Win32 application under `cpp/`.

The packaging core is UI-independent. The current Win32 form is the production
baseline. A Qt Widgets redesign is documented in `docs/UI_DIRECTION.md` and can
be introduced without changing the core API.

## Native C++ implementation

The C++ backend provides a native Win32 single-file builder and two payload
formats:

- `7z` is the graphical default and uses the bundled x64 7-Zip runtime.
- `store` is a dependency-free store mode.
- The generated 7z output is a self-contained `SFRP2ZAR` executable. It embeds
  the matching `7z.exe`, `7z.dll`, manifest and NOTICE as PE resources, checks
  the archive integrity, extracts to a private directory, and propagates the
  child exit code.
- Password protection, hidden execution, administrator launch, no-wait
  execution, single-instance mode, release-directory visibility, persistent
  releases, desktop shortcuts, startup registration, self-delete scheduling,
  drag-and-drop input and x64 entry selection are supported by
  the native backend.
- The bundled legacy UPX is attempted first. If it rejects the current MSVC
  load-configuration format, the build automatically uses the bundled MPRESS
  compressor so the selected build still completes as a runnable file.
- ICO and VERSIONINFO imports are supported by `PackRequest` and the main GUI.

Enigma Virtual Box is intentionally not integrated. UPX is invoked when
selected and falls back to MPRESS when the bundled legacy UPX cannot process
the current PE image.

## Build

The project requires CMake 3.24+ and Visual Studio/MSVC. Build the x64 Release
configuration.
The build stages the verified 7-Zip runtime and its NOTICE and manifest beside
the builder and uses the static MSVC runtime (`/MT`) so the native builder does
not require MSVCP/VCRUNTIME/UCRT DLLs from the target machine.

The current release binary is copied to `sindre-pack-gui.exe` at the repository
root for direct testing. The maintained release target is x64 only.

## Local build assets

The original WCS/AutoApp source package and local runtime bundle are build-time
assets. They are intentionally excluded from the public repository until their
redistribution terms are confirmed. Source discovery is isolated in
`cpp/src/source_assets.cpp`.

## Repository layout

```text
cpp/                 C++ application and packaging core
docs/                Architecture and UI direction
crates/              Earlier Rust contract scaffolding
gui/                 Earlier Qt prototype
jexchan_source/      Local-only source assets, ignored by Git
runtime/             Local-only x64 runtime assets, ignored by Git
```

## Command-line smoke test

The native builder also supports a maintenance-friendly headless path:

```text
sindre-pack-gui.exe --pack <source-dir> <entry-relative-path> <output.exe> [--store] [--no-run] [--hidden] [--admin] [--startup] [--no-wait] [--self-delete] [--keep-release] [--single-instance] [--open-release] [--hide-dir] [--hide-files] [--readonly] [--password <text>] [--shortcut] [--mpress|--upx]
sindre-pack-gui.exe --modify <input-sfx.exe> <output.exe> [--password <text>] [--upx]
```

This path uses the same backend as the graphical 制作 button and is useful for regression tests.
The `--modify` path extracts a previously generated native SFX, keeps its entry
point and payload, and writes a new single-file output with the requested
password or packer settings.
The management window first extracts native SFRP2 store/7z files directly and
falls back to the bundled 7-Zip extractor for external 7zSFX files.

7z compression uses the native self-contained `SFRP2ZAR` C++ runtime path. The copied JexChan `7zsd_All.sfx` remains preserved as a source asset, while generated products use the native path so all maintained x64 options share one runtime.


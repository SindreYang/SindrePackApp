# C++/MSVC fallback GUI

This directory contains the native Win32 implementation used when the Rust
GUI is unavailable. The C++ backend now provides Store and 7z SFRP2
self-extracting archives:

- `pack_core` owns the backend contracts and the SFRP2 writer/loader.
- Payloads are embedded as PE `RT_RCDATA` resources when possible; the loader
  also reads the legacy appended SFRP2 form for compatibility.
- The loader extracts to a private temporary directory, validates paths and
  CRC32, starts `.exe`, `.bat`, `.cmd`, `.vbs`, or `.ps1`, waits for the child,
  and propagates its exit code.
- ICO and VERSIONINFO resources are imported when present in `PackRequest`.
- A verified 7-Zip 26.06 x64/x86 CLI+DLL sidecar is staged under the builder's
  `runtime` directory with hashes and `NOTICE-7ZIP.txt`. Selecting
  `PackRequest.compression = L"7z"` uses only that validated absolute sidecar,
  embeds the matching CLI+DLL+manifest+NOTICE as RCDATA in the generated SFX,
  and never falls back silently to Store. The sidecar is a builder-time
  dependency only. The generated SFX releases its embedded runtime files to a
  private temporary directory, validates them, invokes them by absolute path,
  and cleans them up.
- `store` remains the default mode.
- UPX is not bundled and no Enigma adapter is silently assumed.
- `EnigmaBackend` remains an explicit unavailable adapter even if a console is
  detected beside the executable. Detection does not mean it can build.

The Rust implementation remains in `crates/pack-core` and `crates/pack-gui`.
The Rust contract crate is still interface-only and does not claim to write
SFX files. The Qt prototype is unchanged.


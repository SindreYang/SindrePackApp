# C++/Qt/MSVC GUI

This directory contains the maintained Qt Widgets GUI and the C++ packaging
core. The backend provides Store and 7z SFRP2 self-extracting archives:

- `pack_core` owns the backend contracts and the SFRP2 writer/loader.
- Payloads are embedded as PE `RT_RCDATA` resources when possible; the loader
  also reads the legacy appended SFRP2 form for compatibility.
- The loader extracts to a private temporary directory, validates paths and
  CRC32, starts `.exe`, `.bat`, `.cmd`, `.vbs`, or `.ps1`, waits for the child,
  and propagates its exit code.
- ICO and VERSIONINFO resources are imported when present in `PackRequest`.
- A verified 7-Zip x64 CLI+DLL sidecar is staged under the builder's
  `runtime` directory with hashes and `NOTICE-7ZIP.txt`. Selecting
  `PackRequest.compression = L"7z"` uses only that validated absolute sidecar,
  embeds the matching CLI+DLL+manifest+NOTICE as RCDATA in the generated SFX,
  and never falls back silently to Store. The sidecar is a builder-time
  dependency only. The generated SFX releases its embedded runtime files to a
  private temporary directory, validates them, invokes them by absolute path,
  and cleans them up.
- `store` remains the default mode.
- External packers are not required for a clean build.
- Enigma Virtual Box is intentionally outside the supported backend set.

The GUI target is `sindre-pack-gui` and uses Qt 5 Widgets. The packaging core
does not depend on GUI layout code.


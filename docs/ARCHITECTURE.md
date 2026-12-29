# Architecture

## Current implementation

The maintained desktop path is the Qt 5 Widgets GUI over the C++ core:

```text
Qt Widgets GUI (C++/MSVC) -> pack_core -> SFX backend
                                         |- Store SFRP2
                                         `- 7z SFRP2ZAR
```

Store remains the default compression mode. `PackRequest.compression = "7z"`
selects the controlled 7-Zip 26.06 CLI+DLL runtime. The generated 7z SFX
embeds the matching runtime, manifest and NOTICE as RCDATA, releases them to a
private temporary directory, validates them, and invokes them by absolute path.

## Backend contract

`PackBackend` exposes `kind`, `capabilities`, `validate`, and `pack`.

- C++ `SfxBackend` implements Store and 7z.
- Enigma Virtual Box is outside the supported backend set.
- External packers are not part of the supported build environment.

## Resource and safety boundaries

- Payload publication uses temporary files and `MoveFileExW`.
- Paths, source trees, output parents, and extracted trees reject reparse points.
- Store and 7z extraction enforce file-count and total-byte limits.
- Embedded 7z resources are checked for architecture, size, manifest version and
  SHA256 before use.
- 7z child processes have bounded execution time and report non-zero exit codes
  and captured diagnostics.
- Windows system DLLs and build tools are not bundled as application payloads.

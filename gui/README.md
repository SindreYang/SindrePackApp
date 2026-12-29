# Qt prototype (not the default GUI)

The product GUI moved to `crates/pack-gui`, which uses the native Win32 API
through the Rust `windows` crate and directly depends on `pack-core`.

This Qt Widgets directory is retained only as an architecture prototype for a
possible future cross-platform UI. It is not a workspace member and is not part
of the default build or release output.


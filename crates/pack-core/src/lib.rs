//! Backend-neutral packaging contracts.
//!
//! This first-stage crate intentionally contains no archive writer and does not
//! spawn external packers.  It defines the boundary that the Qt GUI will call.

mod backend;
mod error;
mod ffi;
mod model;

pub use backend::{BackendCapabilities, BackendKind, EnigmaBackend, PackBackend, SfxBackend};
pub use error::PackError;
pub use model::{CompressionMode, PackRequest, VersionMetadata};

/// Human-readable status used by the thin GUI shell.  This does not perform
/// discovery, spawn a process, or start a packing operation.
pub fn architecture_status() -> String {
    let sfx = SfxBackend::default().capabilities();
    let enigma = EnigmaBackend::default().capabilities();
    format!(
        "core {} | SFX backend=interface-only writes_to_disk={} | Enigma external_tool={} virtual_files={} drivers={}",
        env!("CARGO_PKG_VERSION"),
        sfx.writes_payload_to_disk_at_runtime,
        enigma.requires_external_tool,
        enigma.supports_virtual_files,
        enigma.supports_drivers,
    )
}


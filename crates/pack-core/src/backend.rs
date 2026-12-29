use crate::{CompressionMode, PackError, PackRequest};

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum BackendKind {
    Sfx,
    EnigmaVirtualBox,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct BackendCapabilities {
    pub writes_payload_to_disk_at_runtime: bool,
    pub requires_external_tool: bool,
    pub supports_virtual_files: bool,
    pub supports_virtual_registry: bool,
    pub supports_drivers: bool,
}

pub trait PackBackend: Send + Sync {
    fn kind(&self) -> BackendKind;
    fn capabilities(&self) -> BackendCapabilities;
    fn validate(&self, request: &PackRequest) -> Result<(), PackError>;
    fn pack(&self, request: &PackRequest) -> Result<(), PackError>;
}

#[derive(Debug, Default, Clone, Copy)]
pub struct SfxBackend;

impl PackBackend for SfxBackend {
    fn kind(&self) -> BackendKind {
        BackendKind::Sfx
    }

    fn capabilities(&self) -> BackendCapabilities {
        BackendCapabilities {
            // The Rust contract crate does not link the native SFX writer.
            // Do not advertise a capability that `pack()` cannot execute.
            writes_payload_to_disk_at_runtime: false,
            requires_external_tool: false,
            supports_virtual_files: false,
            supports_virtual_registry: false,
            supports_drivers: false,
        }
    }

    fn validate(&self, request: &PackRequest) -> Result<(), PackError> {
        request.validate()
    }

    fn pack(&self, request: &PackRequest) -> Result<(), PackError> {
        self.validate(request)?;
        Err(PackError::NotImplemented(
            "SFX archive writing is intentionally outside the first-stage skeleton",
        ))
    }
}

#[derive(Debug, Default, Clone, Copy)]
pub struct EnigmaBackend;

impl PackBackend for EnigmaBackend {
    fn kind(&self) -> BackendKind {
        BackendKind::EnigmaVirtualBox
    }

    fn capabilities(&self) -> BackendCapabilities {
        BackendCapabilities {
            writes_payload_to_disk_at_runtime: false,
            requires_external_tool: true,
            supports_virtual_files: true,
            supports_virtual_registry: true,
            supports_drivers: false,
        }
    }

    fn validate(&self, request: &PackRequest) -> Result<(), PackError> {
        request.validate()?;
        if request.compression == CompressionMode::Deflate {
            // Compression is an eventual backend option.  No EVB process is
            // invoked in this skeleton, so this is only a contract placeholder.
        }
        Ok(())
    }

    fn pack(&self, request: &PackRequest) -> Result<(), PackError> {
        self.validate(request)?;
        Err(PackError::Unavailable(
            "Enigma Virtual Box integration is not enabled in the first-stage skeleton",
        ))
    }
}


use std::path::{Path, PathBuf};

use crate::PackError;

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum CompressionMode {
    Store,
    Deflate,
}

#[derive(Debug, Clone, Default, PartialEq, Eq)]
pub struct VersionMetadata {
    pub product_name: String,
    pub product_version: String,
    pub company_name: String,
    pub file_description: String,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct PackRequest {
    pub source_dir: PathBuf,
    pub entry_point: PathBuf,
    pub output_exe: PathBuf,
    pub compression: CompressionMode,
    pub icon_path: Option<PathBuf>,
    pub version: VersionMetadata,
    pub forwarded_args: Vec<String>,
}

impl PackRequest {
    pub fn validate(&self) -> Result<(), PackError> {
        if !self.source_dir.is_dir() {
            return Err(PackError::InvalidRequest(format!(
                "source directory does not exist: {}",
                self.source_dir.display()
            )));
        }

        if self.entry_point.is_absolute() {
            return Err(PackError::InvalidRequest(
                "entry_point must be relative to source_dir".into(),
            ));
        }
        if self.entry_point.components().any(|component| {
            matches!(component, std::path::Component::ParentDir)
        }) {
            return Err(PackError::InvalidRequest(
                "entry_point cannot escape source_dir".into(),
            ));
        }

        let entry = self.source_dir.join(&self.entry_point);
        if !entry.is_file() {
            return Err(PackError::InvalidRequest(format!(
                "entry point does not exist: {}",
                entry.display()
            )));
        }

        if self.output_exe.as_os_str().is_empty() {
            return Err(PackError::InvalidRequest("output path is empty".into()));
        }
        if let Some(icon) = &self.icon_path {
            if !icon.is_file() {
                return Err(PackError::InvalidRequest(format!(
                    "icon file does not exist: {}",
                    icon.display()
                )));
            }
        }
        Ok(())
    }

    pub fn entry_absolute_path(&self) -> PathBuf {
        self.source_dir.join(Path::new(&self.entry_point))
    }
}


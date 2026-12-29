use std::fmt;

#[derive(Debug, Clone, PartialEq, Eq)]
pub enum PackError {
    InvalidRequest(String),
    Unsupported(String),
    NotImplemented(&'static str),
    Unavailable(&'static str),
    Io(String),
}

impl fmt::Display for PackError {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        match self {
            Self::InvalidRequest(message) => write!(f, "invalid request: {message}"),
            Self::Unsupported(message) => write!(f, "unsupported: {message}"),
            Self::NotImplemented(message) => write!(f, "not implemented: {message}"),
            Self::Unavailable(message) => write!(f, "unavailable: {message}"),
            Self::Io(message) => write!(f, "I/O error: {message}"),
        }
    }
}

impl std::error::Error for PackError {}


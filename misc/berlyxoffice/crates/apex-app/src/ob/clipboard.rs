//! Private, multi-format clipboard shared by all the editors in the window.
use std::cell::RefCell;
thread_local! {
    static CONTENTS: RefCell<Vec<(String, Vec<u8>)>> = const {RefCell::new(Vec::new())};
}
/// Plain text.
pub const TEXT: &str = "text/plain";
/// An HTML fragment.
pub const HTML: &str = "text/html";
/// Rich Text Format.
pub const RTF: &str = "text/rtf";
/// Paragraphs of a document, as a .docx file.
pub const DOC: &str = "application/x-apexdesk-document";
/// Cells of a workbook, as an .xlsx file.
pub const CELLS: &str = "application/x-apexdesk-cells";

pub fn write(formats: &[(&str, &[u8])]) -> bool {
    CONTENTS.with(|f| {
        f.replace(
            formats
                .iter()
                .map(|(name, bytes)| (name.to_string(), bytes.to_vec()))
                .collect(),
        )
    });
    true
}
pub fn read(names: &[&str]) -> Option<(String, Vec<u8>)> {
    CONTENTS.with_borrow(|f| {
        names
            .iter()
            .find_map(|name| f.iter().find(|(n, _)| n == name).cloned())
    })
}
pub fn formats() -> Vec<String> {
    CONTENTS.with_borrow(|f| f.iter().map(|(name, _)| name.clone()).collect())
}
pub fn wayland_drops(_: &egui::Context, _: &mut egui::RawInput) {}
/// Text read from the clipboard in another format: UTF-16 with its byte
/// order mark (Firefox's HTML on Linux), UTF-8, else Latin-1.
pub fn text_of(bytes: &[u8]) -> String {
    let utf16 = |le: bool, b: &[u8]| {
        let units: Vec<u16> = b
            .chunks_exact(2)
            .map(|c| {
                if le {
                    u16::from_le_bytes([c[0], c[1]])
                } else {
                    u16::from_be_bytes([c[0], c[1]])
                }
            })
            .collect();
        String::from_utf16_lossy(&units)
            .trim_end_matches('\0')
            .to_string()
    };
    if let Some(b) = bytes.strip_prefix(&[0xFF, 0xFE]) {
        return utf16(true, b);
    }
    if let Some(b) = bytes.strip_prefix(&[0xFE, 0xFF]) {
        return utf16(false, b);
    }
    let bytes = bytes.strip_prefix(&[0xEF, 0xBB, 0xBF]).unwrap_or(bytes);
    let bytes = bytes.strip_suffix(&[0]).unwrap_or(bytes);
    match std::str::from_utf8(bytes) {
        Ok(s) => s.to_string(),
        Err(_) => bytes.iter().map(|&b| b as char).collect(),
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn text_in_its_encodings() {
        assert_eq!(text_of("<b>é</b>".as_bytes()), "<b>é</b>");
        assert_eq!(text_of(&[0xFF, 0xFE, b'<', 0, 0xE9, 0, b'>', 0]), "<é>");
        assert_eq!(text_of(&[b'a', 0xE9, 0]), "aé");
    }
}

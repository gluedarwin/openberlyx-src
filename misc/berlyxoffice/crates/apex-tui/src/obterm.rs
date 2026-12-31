//! OpenBerlyx Terminal exposes an 80x15 or 80x20 grid. No alternate screen,
//! OSC clipboard or terminal negotiation. Use ratatui's in-memory backend.
use super::{App, Cmd};
use ratatui::{
    Terminal,
    backend::{Backend, TestBackend},
    crossterm::event::{Event, KeyCode, KeyEvent, KeyModifiers},
};
use std::io::{self, Read, Write};

struct Raw(libc::termios);
impl Drop for Raw {
    fn drop(&mut self) {
        // Restore the exact pre-editor state on errors and unwinds as well.
        unsafe {
            libc::tcsetattr(0, libc::TCSANOW, &self.0);
        }
    }
}
fn glyph(s: &str) -> char {
    match s.chars().next().unwrap_or(' ') {
        '─' | '━' | '═' => '-',
        '│' | '┃' | '║' => '|',
        '\u{2500}'..='\u{257f}' => '+',
        '→' | '▶' => '>',
        '←' | '◀' => '<',
        '↑' => '^',
        '↓' | '▼' => 'v',
        '…' => '.',
        c @ ' '..='~' => c,
        _ => '?',
    }
}
fn key(code: KeyCode, m: KeyModifiers) -> Event {
    Event::Key(KeyEvent::new(code, m))
}
fn dispatch(app: &mut App, input: &str) {
    let mut chars = input.chars().peekable();
    let none = KeyModifiers::NONE;
    while let Some(c) = chars.next() {
        let code = match c {
            '\x1b' if chars.peek() == Some(&'[') => {
                chars.next();
                match chars.next() {
                    Some('A') => KeyCode::Up,
                    Some('B') => KeyCode::Down,
                    Some('C') => KeyCode::Right,
                    Some('D') => KeyCode::Left,
                    Some(d @ ('3' | '5' | '6')) => {
                        chars.next_if_eq(&'~');
                        match d {
                            '3' => KeyCode::Delete,
                            '5' => KeyCode::PageUp,
                            _ => KeyCode::PageDown,
                        }
                    }
                    _ => continue,
                }
            }
            '\x1b' => KeyCode::Esc,
            '\r' | '\n' => KeyCode::Enter,
            '\x7f' | '\x08' => KeyCode::Backspace,
            '\t' => KeyCode::Tab,
            '\u{1}'..='\u{1a}' => {
                app.handle(key(
                    KeyCode::Char((c as u8 + b'a' - 1) as char),
                    KeyModifiers::CONTROL,
                ));
                continue;
            }
            // The desktop reserves function keys. Offer a keyboard menu
            // even when it consumes Ctrl chords, too.
            '`' if app.overlay.is_none() => {
                app.run(Cmd::MenuBar);
                continue;
            }
            _ => KeyCode::Char(c),
        };
        app.handle(key(code, none));
    }
}
pub fn run(app: &mut App) -> io::Result<()> {
    let (saved, cols, rows) = unsafe {
        let mut old = std::mem::zeroed();
        let mut size: libc::winsize = std::mem::zeroed();
        if libc::tcgetattr(0, &mut old) < 0 || libc::ioctl(0, libc::TIOCGWINSZ, &mut size) < 0 {
            return Err(io::Error::last_os_error());
        }
        let mut raw = old;
        libc::cfmakeraw(&mut raw);
        if libc::tcsetattr(0, libc::TCSANOW, &raw) < 0 {
            return Err(io::Error::last_os_error());
        }
        (
            Raw(old),
            size.ws_col.clamp(20, 80),
            size.ws_row.clamp(8, 20),
        )
    };
    let mut terminal = Terminal::new(TestBackend::new(cols, rows)).expect("infallible cell buffer");
    let mut out = io::stdout().lock();
    let mut buf = [0; 512];
    let mut previous = Vec::new();
    while !app.should_quit() {
        terminal
            .draw(|f| app.draw(f))
            .expect("infallible cell buffer");
        let cursor = terminal
            .backend_mut()
            .get_cursor_position()
            .expect("infallible cell buffer");
        let cells = terminal.backend().buffer();
        let mut next = Vec::new();
        for y in 0..rows {
            let row: String = (0..cols).map(|x| glyph(cells[(x, y)].symbol())).collect();
            if previous.get(y as usize) != Some(&row) {
                write!(out, "\x1b[{};1H{}", y + 1, row)?;
            }
            next.push(row);
        }
        previous = next;
        write!(out, "\x1b[{};{}H", cursor.y + 1, cursor.x + 1)?;
        out.flush()?;
        let n = io::stdin().read(&mut buf)?;
        if n == 0 {
            break;
        }
        dispatch(app, &String::from_utf8_lossy(&buf[..n]));
    }
    drop(saved);
    Ok(())
}

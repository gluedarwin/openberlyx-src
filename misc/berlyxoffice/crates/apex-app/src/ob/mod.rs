//! OpenBerlyx display channel. The kernel resumes the client once per input
//! event, so finish deferred work and settle layout before presenting.
use egui::{
    Context, Event, Key, Modifiers, PointerButton, Pos2, RawInput, Rect, ViewportCommand, pos2,
    vec2,
};
use std::time::Instant;
mod paint;
pub mod picker;
mod slice;
use paint::{Canvas, Draw};
pub struct CreationContext {
    pub egui_ctx: Context,
}
#[derive(Default)]
pub struct Frame {
    pub cpu_usage: Option<f32>,
}
impl Frame {
    pub fn info(&self) -> &Self {
        self
    }
    pub fn _new_kittest() -> Self {
        Self::default()
    }
}
pub mod glow {
    pub enum Context {}
}
pub trait App {
    fn ui(&mut self, ui: &mut egui::Ui, frame: &mut Frame);
    fn raw_input_hook(&mut self, ctx: &Context, raw: &mut RawInput);
    fn clear_color(&self, visuals: &egui::Visuals) -> [f32; 4];
    fn on_exit(&mut self, gl: Option<&glow::Context>);
}

#[repr(C)]
#[derive(Default, Clone)]
struct Message {
    kind: i32,
    w: i32,
    h: i32,
    x: i32,
    y: i32,
    code: i32,
    flags: i32,
    mask: i32,
    accent: i32,
    text: [u8; 12],
}
const _: () = assert!(size_of::<Message>() == 48 && size_of::<Draw>() == 148);
fn present(draw: &[Draw]) -> std::io::Result<Message> {
    let mut event = Message::default();
    // OB_PRESENT copies the command array before suspending us, and fills
    // this stack-local Event when resuming. No pointers outlive this call.
    let rc = unsafe {
        libc::syscall(
            0x4f42,
            draw.as_ptr(),
            draw.len(),
            &mut event,
            0usize,
            0usize,
        )
    };
    if rc < 0 {
        Err(std::io::Error::last_os_error())
    } else {
        Ok(event)
    }
}
const BAR: i32 = 34;
const ACTIONS: [&str; 11] = [
    "Ctrl", "Shift", "Alt", "Right", "Open", "Save", "Copy", "Paste", "Undo", "Keys", "Quit",
];
const KEYS: [&str; 14] = [
    "Back", "Esc", "F1", "F2", "F3", "F4", "F5", "F6", "F7", "F8", "F9", "F10", "F11", "F12",
];
#[derive(Default)]
struct Input {
    keys: bool,
    mods: Modifiers,
    secondary: bool,
    in_bar: bool,
    pressed: Option<PointerButton>,
    quit: bool,
}
impl Input {
    fn labels(&self) -> &'static [&'static str] {
        if self.keys { &KEYS } else { &ACTIONS }
    }
    fn key(&mut self, k: Key, out: &mut Vec<Event>) {
        if self.mods.command {
            match k {
                Key::C => out.push(Event::Copy),
                Key::X => out.push(Event::Cut),
                Key::V => {
                    if let Some((_, b)) = crate::sysclip::read(&[crate::sysclip::TEXT]) {
                        out.push(Event::Paste(crate::sysclip::text_of(&b)))
                    }
                }
                _ => {}
            }
        }
        for pressed in [true, false] {
            out.push(Event::Key {
                key: k,
                physical_key: None,
                pressed,
                repeat: false,
                modifiers: self.mods,
            });
        }
    }
    fn events(&mut self, e: &Message, scale: f32) -> Vec<Event> {
        let pos = pos2(e.x as f32 / scale, (e.y - BAR) as f32 / scale);
        let mut out = Vec::new();
        if e.kind == 2 {
            self.in_bar = e.y < BAR
        }
        if self.in_bar && (2..=4).contains(&e.kind) {
            if e.kind == 4 {
                self.in_bar = false;
                if (0..BAR).contains(&e.y) {
                    let labels = self.labels();
                    let index = e.x / (e.w / labels.len() as i32).max(1);
                    if self.keys {
                        self.keys = false;
                        if let Some(&name) = labels.get(index as usize) {
                            let key = if name == "Esc" {
                                Some(Key::Escape)
                            } else {
                                Key::from_name(name)
                            };
                            if let Some(k) = key {
                                self.key(k, &mut out);
                                self.mods = Modifiers::NONE;
                            }
                        }
                        return out;
                    }
                    match index {
                        0 => {
                            self.mods.ctrl = !self.mods.ctrl;
                            self.mods.command = self.mods.ctrl;
                        }
                        1 => self.mods.shift = !self.mods.shift,
                        2 => self.mods.alt = !self.mods.alt,
                        3 => self.secondary = !self.secondary,
                        i @ 4..=8 => {
                            self.mods = Modifiers::CTRL | Modifiers::COMMAND;
                            self.key(
                                [Key::O, Key::S, Key::C, Key::V, Key::Z][(i - 4) as usize],
                                &mut out,
                            );
                            self.mods = Modifiers::NONE;
                        }
                        9 => self.keys = true,
                        10 => self.quit = true,
                        _ => {}
                    }
                }
            }
            return out;
        }
        match e.kind {
            2..=4 => {
                out.push(Event::PointerMoved(pos));
                if e.kind == 2 || e.kind == 4 {
                    let button = if e.kind == 2 {
                        let b = if self.secondary {
                            PointerButton::Secondary
                        } else {
                            PointerButton::Primary
                        };
                        self.pressed = Some(b);
                        b
                    } else {
                        self.pressed.take().unwrap_or(PointerButton::Primary)
                    };
                    out.push(Event::PointerButton {
                        pos,
                        button,
                        pressed: e.kind == 2,
                        modifiers: self.mods,
                    });
                    if e.kind == 4 {
                        self.secondary = false;
                        self.mods = Modifiers::NONE
                    }
                }
            }
            5 => {
                let text = std::str::from_utf8(&e.text)
                    .unwrap_or("")
                    .trim_end_matches('\0');
                let key = match e.code {
                    8 => Some(Key::Backspace),
                    9 => Some(Key::Tab),
                    13 => Some(Key::Enter),
                    27 => Some(Key::Escape),
                    256 => Some(Key::ArrowLeft),
                    257 => Some(Key::ArrowRight),
                    258 => Some(Key::ArrowUp),
                    259 => Some(Key::ArrowDown),
                    260 => Some(Key::Delete),
                    261 => {
                        self.mods = Modifiers::CTRL | Modifiers::COMMAND;
                        Some(Key::S)
                    }
                    262 => Some(Key::PageUp),
                    263 => Some(Key::PageDown),
                    300..=311 => Key::from_name(&format!("F{}", e.code - 299)),
                    _ => Key::from_name(&text.to_ascii_uppercase()),
                };
                if let Some(k) = key {
                    self.key(k, &mut out);
                }
                if !self.mods.command
                    && !self.mods.alt
                    && !text.is_empty()
                    && !text.chars().any(char::is_control)
                {
                    out.push(Event::Text(text.into()));
                }
                self.mods = Modifiers::NONE;
            }
            6 => {
                out.push(Event::PointerMoved(pos));
                out.push(Event::MouseWheel {
                    unit: egui::MouseWheelUnit::Point,
                    delta: vec2(0., -40. * e.code as f32),
                    phase: egui::TouchPhase::Move,
                    modifiers: self.mods,
                });
            }
            7 => self.quit = true,
            _ => {}
        }
        out
    }
}

pub fn window(args: &[String], started: Instant) {
    let probe = args[0] == "--ob-probe";
    let receive = |draw: &[Draw]| {
        present(draw).unwrap_or_else(|err| {
            eprintln!("BerlyxOffice needs the OpenBerlyx GUI channel ({err})");
            std::process::exit(2);
        })
    };
    let mut e = if probe {
        Message {
            kind: 1,
            w: 1000,
            h: 660,
            ..Default::default()
        }
    } else if let Ok(config) = std::env::var("BO_DISPLAY") {
        let mut dimensions = config.split(',').filter_map(|s| s.parse::<i32>().ok());
        Message {
            kind: 1,
            w: dimensions.next().unwrap_or(800),
            h: dimensions.next().unwrap_or(580),
            flags: dimensions.next().unwrap_or(0),
            ..Default::default()
        }
    } else {
        receive(&[])
    };
    let mut preparing = !probe;
    if preparing {
        slice::begin(&e);
    }
    crate::jobs::attach();
    let ctx = Context::default();
    let cc = CreationContext {
        egui_ctx: ctx.clone(),
    };
    let mut app = crate::app::App::new(
        &cc,
        args[1..].iter().map(Into::into).collect(),
        None,
        started,
    );
    if preparing {
        slice::checkpoint();
    }
    // Host integration tests can replay a stream of display-channel events
    // through the real gesture, shortcut and editor paths. Only in probe mode.
    let mut replay = std::collections::VecDeque::new();
    if probe && let Ok(script) = std::env::var("BO_PROBE_INPUT") {
        for token in script.split_whitespace() {
            if let Some((x, y)) = token.split_once(',') {
                let (x, y) = (x.parse().expect("click x"), y.parse().expect("click y"));
                for kind in [2, 4] {
                    replay.push_back(Message {
                        kind,
                        x,
                        y,
                        ..e.clone()
                    });
                }
            } else {
                for c in token.chars() {
                    let mut text = [0; 12];
                    c.encode_utf8(&mut text);
                    replay.push_back(Message {
                        kind: 5,
                        code: c as i32,
                        text,
                        ..e.clone()
                    });
                }
            }
        }
    }
    let mut input = Input::default();
    let mut frame = Frame::default();
    let mut canvas = Canvas::default();
    let mut time = 0.0_f64;
    loop {
        let scale = (e.w as f32 / 780.)
            .min((e.h - BAR) as f32 / 470.)
            .clamp(0.4, 1.);
        let screen = Rect::from_min_size(Pos2::ZERO, vec2(e.w as f32, (e.h - BAR) as f32) / scale);
        let mut events = input.events(&e, scale);
        let modifiers = events
            .iter()
            .find_map(|event| match event {
                Event::Key { modifiers, .. } | Event::PointerButton { modifiers, .. } => {
                    Some(*modifiers)
                }
                _ => None,
            })
            .unwrap_or(input.mods);
        let mut shapes = Vec::new();
        let mut closing = std::mem::take(&mut input.quit);
        for pass in 0..4 {
            let before = Instant::now();
            time = (time + 1. / 60.).max(started.elapsed().as_secs_f64());
            events.insert(
                0,
                Event::ModifiersChanged(if pass == 0 { modifiers } else { input.mods }),
            );
            let mut raw = RawInput {
                time: Some(time),
                screen_rect: Some(screen),
                events: std::mem::take(&mut events),
                system_theme: Some(if e.flags & 1 == 1 {
                    egui::Theme::Dark
                } else {
                    egui::Theme::Light
                }),
                ..Default::default()
            };
            let viewport = raw.viewports.entry(egui::ViewportId::ROOT).or_default();
            viewport.inner_rect = Some(screen);
            viewport.focused = Some(true);
            if closing {
                viewport.events.push(egui::ViewportEvent::Close);
            }
            app.raw_input_hook(&ctx, &mut raw);
            let out = ctx.run_ui(raw, |ui| {
                app.ui(ui, &mut frame);
                picker::show(ui.ctx());
            });
            shapes = out.shapes;
            canvas.textures(out.textures_delta);
            for cmd in out.platform_output.commands {
                match cmd {
                    egui::OutputCommand::CopyText(t) => {
                        if crate::sysclip::read(&[crate::sysclip::TEXT])
                            .is_none_or(|(_, b)| b != t.as_bytes())
                        {
                            crate::sysclip::write(&[(crate::sysclip::TEXT, t.as_bytes())]);
                        }
                    }
                    egui::OutputCommand::CopyImage(im) => {
                        if let Some(data) = crate::charts::encode_png(&im) {
                            crate::sysclip::write(&[("image/png", &data)]);
                        }
                    }
                    egui::OutputCommand::OpenUrl(url) => {
                        crate::sysclip::write(&[(crate::sysclip::TEXT, url.url.as_bytes())]);
                    }
                }
            }
            if let Some(v) = out.viewport_output.get(&egui::ViewportId::ROOT) {
                for cmd in &v.commands {
                    match cmd {
                        ViewportCommand::CancelClose => closing = false,
                        ViewportCommand::Close => input.quit = true,
                        _ => {}
                    }
                }
            }
            if closing {
                app.on_exit(None);
                return;
            }
            closing = std::mem::take(&mut input.quit);
            if preparing {
                slice::checkpoint();
            }
            let worked = crate::jobs::drain() | crate::jobs::resume_macros();
            if preparing {
                slice::checkpoint();
            }
            frame.cpu_usage = Some(before.elapsed().as_secs_f32());
            if pass >= 1 && !worked && !closing && !ctx.has_requested_repaint() {
                break;
            }
        }
        let draw = canvas.render(&e, &input, scale, shapes);
        if probe {
            if let Some(next) = replay.pop_front() {
                e = next;
                continue;
            }
            println!(
                "BerlyxOffice | {} | {} draw commands",
                app.editor_name(),
                draw.len()
            );
            for d in draw.iter().filter(|d| d.kind == 2) {
                println!(
                    "{} {} {}",
                    d.x,
                    d.y,
                    String::from_utf8_lossy(&d.text).trim_end_matches('\0')
                );
            }
            break;
        }
        if preparing {
            slice::finish();
            preparing = false;
            eprintln!("BerlyxOffice ready ({} commands)", draw.len());
        }
        e = receive(&draw);
    }
}

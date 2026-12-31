//! Lower egui shapes to OpenBerlyx boxes and UTF-8 text runs. Keep painter
//! order even when decorative strokes have to yield to editor content.
use super::{BAR, Input, Message};
use egui::{
    Color32, ColorImage, Pos2, Rect, Shape, TextureId, TexturesDelta, epaint::ClippedShape, pos2,
    vec2,
};
use std::{collections::HashMap, sync::Arc};

#[repr(C)]
pub(super) struct Draw {
    pub kind: i32,
    pub x: i32,
    pub y: i32,
    w: i32,
    h: i32,
    color: i32,
    aux: i32,
    pub text: [u8; 120],
}
impl Draw {
    fn new(x: i32, y: i32, w: i32, h: i32, color: i32, aux: i32) -> Self {
        Self {
            kind: 1,
            x,
            y,
            w,
            h,
            color,
            aux,
            text: [0; 120],
        }
    }
    fn label(mut self, s: &str) -> Self {
        self.kind = 2;
        let mut n = s.len().min(119);
        while !s.is_char_boundary(n) {
            n -= 1
        }
        self.text[..n].copy_from_slice(&s.as_bytes()[..n]);
        self
    }
}
pub(super) fn loading(w: i32, h: i32) -> [Draw; 4] {
    [
        Draw::new(0, 0, w, h, 0x152839, 0),
        Draw::new(36, 36, 460, 44, 0xffffff, 3).label("BerlyxOffice"),
        Draw::new(36, 102, 300, 6, 0x62d6be, 3),
        Draw::new(36, 124, 540, 30, 0xe4edf2, 0)
            .label("Preparing editors…"),
    ]
}
fn rgb(c: Color32) -> i32 {
    let [r, g, b, _] = c.to_srgba_unmultiplied();
    i32::from_be_bytes([0, r, g, b])
}
#[derive(Default)]
pub(super) struct Canvas {
    images: HashMap<TextureId, Arc<ColorImage>>,
    pending: Vec<(u8, Draw)>,
    scale: f32,
}
impl Canvas {
    pub fn textures(&mut self, mut delta: TexturesDelta) {
        for id in delta.free.drain() {
            self.images.remove(&id);
        }
        for (id, parts) in delta.set.drain() {
            if id == TextureId::default() {
                continue;
            }
            for update in parts {
                let egui::ImageData::Color(img) = update.image;
                if let Some([x, y]) = update.pos {
                    if let Some(dest) = self.images.get_mut(&id) {
                        let d = Arc::make_mut(dest);
                        if x + img.width() <= d.width() && y + img.height() <= d.height() {
                            for j in 0..img.height() {
                                let a = (y + j) * d.width() + x;
                                d.pixels[a..a + img.width()].copy_from_slice(
                                    &img.pixels[j * img.width()..(j + 1) * img.width()],
                                );
                            }
                        }
                    }
                } else {
                    self.images.insert(id, img);
                }
            }
        }
    }
    fn area(&self, r: Rect, c: Color32, aux: i32) -> Draw {
        let p = r.min * self.scale;
        Draw::new(
            p.x.round() as i32,
            p.y.round() as i32 + BAR,
            (r.width() * self.scale).round().max(1.) as i32,
            (r.height() * self.scale).round().max(1.) as i32,
            rgb(c),
            aux,
        )
    }
    fn block(&mut self, clip: Rect, r: Rect, c: Color32, radius: i32, priority: u8) {
        let r = r.intersect(clip);
        if c.a() < 36 || !r.is_positive() || !r.is_finite() || self.pending.len() >= 12000 {
            return;
        }
        self.pending.push((priority, self.area(r, c, radius)));
    }
    fn line(&mut self, clip: Rect, a: Pos2, b: Pos2, c: Color32, width: f32) {
        if c.a() < 36 || width <= 0. {
            return;
        }
        let d = b - a;
        let n = (d.x.abs().min(d.y.abs()) / width.max(1.))
            .ceil()
            .clamp(1., 12.) as usize;
        for i in 0..n {
            let r = Rect::from_two_pos(
                a + d * (i as f32 / n as f32),
                a + d * ((i + 1) as f32 / n as f32),
            )
            .expand(width * 0.5);
            self.block(clip, r, c, 0, if n > 1 { 1 } else { 2 });
        }
    }
    fn image(&mut self, clip: Rect, r: Rect, id: TextureId) {
        let Some(im) = self.images.get(&id).cloned() else {
            return;
        };
        if im.pixels.is_empty() || !r.is_positive() {
            return;
        }
        // The desktop channel has no bitmap primitive. Preview a sampled
        // mosaic; the original image stays in the model and in exports.
        let nx = if r.width() > 160. { 16 } else { 5 };
        let ny = if r.height() > 160. { 12 } else { 5 };
        let step = r.size() / vec2(nx as f32, ny as f32);
        for y in 0..ny {
            for x in 0..nx {
                let c = im[(
                    (2 * x + 1) * im.width() / (2 * nx),
                    (2 * y + 1) * im.height() / (2 * ny),
                )];
                self.block(
                    clip,
                    Rect::from_min_size(
                        r.min + step * vec2(x as f32, y as f32),
                        step + vec2(0.6, 0.6),
                    ),
                    c,
                    0,
                    2,
                );
            }
        }
    }
    fn paint(&mut self, clip: Rect, shape: &Shape) {
        if !clip.is_positive() || self.pending.len() >= 12000 {
            return;
        }
        match shape {
            Shape::Vec(shapes) => {
                for s in shapes {
                    self.paint(clip, s)
                }
            }
            Shape::Rect(s) => {
                let r = s.rect;
                let rad = (s.corner_radius.nw as f32 * self.scale) as i32;
                if s.brush.is_some() {
                    self.image(clip, r, s.fill_texture_id());
                    return;
                }
                if s.stroke.width > 0. && s.fill.a() > 180 {
                    self.block(clip, r, s.stroke.color, rad, 2);
                    self.block(clip, r.shrink(s.stroke.width), s.fill, rad, 3);
                } else {
                    self.block(clip, r, s.fill, rad, 3);
                    if !s.stroke.is_empty() {
                        let pts = [
                            r.left_top(),
                            r.right_top(),
                            r.right_bottom(),
                            r.left_bottom(),
                            r.left_top(),
                        ];
                        for p in pts.windows(2) {
                            self.line(clip, p[0], p[1], s.stroke.color, s.stroke.width);
                        }
                    }
                }
            }
            Shape::Text(t) => {
                let fmt = t.galley.job.sections.first().map(|s| &s.format);
                let mut c = t
                    .override_text_color
                    .or_else(|| fmt.map(|f| f.color))
                    .unwrap_or(t.fallback_color);
                if c == Color32::PLACEHOLDER {
                    c = t.fallback_color;
                }
                if c.a() < 36 {
                    return;
                }
                let size = fmt.map_or(14., |f| f.font_id.size);
                let style = if size >= 23. {
                    3
                } else if size >= 17. {
                    1
                } else {
                    0
                };
                for row in &t.galley.rows {
                    let r = row.rect().translate(t.pos.to_vec2());
                    if !r.intersects(clip) {
                        continue;
                    }
                    let mut text = String::new();
                    let mut start = r.left();
                    for g in &row.glyphs {
                        let x = r.left() + g.pos.x;
                        if x + 1. < clip.left() || x >= clip.right() {
                            continue;
                        }
                        if text.len() + g.chr.len_utf8() > 119 {
                            self.run(clip, r, start, c, style, &text);
                            text.clear();
                        }
                        if text.is_empty() {
                            start = x;
                        }
                        text.push(g.chr);
                    }
                    self.run(clip, r, start, c, style, &text);
                }
            }
            Shape::LineSegment { points, stroke } => {
                self.line(clip, points[0], points[1], stroke.color, stroke.width)
            }
            Shape::Circle(s) => self.block(
                clip,
                Rect::from_center_size(s.center, vec2(2. * s.radius, 2. * s.radius)),
                if s.fill.a() > 32 {
                    s.fill
                } else {
                    s.stroke.color
                },
                s.radius as i32,
                2,
            ),
            Shape::Ellipse(s) => self.block(
                clip,
                Rect::from_center_size(s.center, s.radius * 2.),
                s.fill,
                s.radius.y as i32,
                2,
            ),
            Shape::Path(s) => {
                if let egui::epaint::ColorMode::Solid(c) = s.stroke.color {
                    for p in s.points.windows(2).take(128) {
                        self.line(clip, p[0], p[1], c, s.stroke.width);
                    }
                }
                if s.closed && s.fill.a() > 64 {
                    self.block(clip, Rect::from_points(&s.points), s.fill, 2, 1);
                }
            }
            Shape::Mesh(m) => self.image(clip, m.calc_bounds(), m.texture_id),
            _ => {}
        }
    }
    fn run(&mut self, clip: Rect, r: Rect, x: f32, color: Color32, style: i32, text: &str) {
        if text.trim().is_empty() || self.pending.len() >= 12000 {
            return;
        }
        let mut d = self.area(
            Rect::from_min_max(
                pos2(x.max(clip.left()), r.top()),
                pos2(clip.right(), r.bottom()),
            ),
            color,
            style,
        );
        d.w = d.w.max(12);
        d.h = d.h.max(18);
        d.y = ((r.center().y * self.scale) as i32 + BAR - d.h / 2).max(BAR);
        self.pending.push((4, d.label(text)));
    }
    pub fn render(
        &mut self,
        e: &Message,
        input: &Input,
        scale: f32,
        shapes: Vec<ClippedShape>,
    ) -> Vec<Draw> {
        self.scale = scale;
        let screen = Rect::from_min_size(Pos2::ZERO, vec2(e.w as f32, (e.h - BAR) as f32) / scale);
        let bg = if e.flags & 1 == 1 { 0x19212c } else { 0xf4f6fa };
        let mut list = vec![
            Draw::new(0, 0, e.w, e.h, bg, 0),
            Draw::new(0, 0, e.w, BAR, 0x152839, 0),
        ];
        let w = e.w / input.labels().len() as i32;
        for (i, name) in input.labels().iter().enumerate() {
            let x = i as i32 * w;
            let active = !input.keys
                && match i {
                    0 => input.mods.ctrl,
                    1 => input.mods.shift,
                    2 => input.mods.alt,
                    3 => input.secondary,
                    _ => false,
                };
            if active {
                list.push(Draw::new(x + 2, 3, w - 4, BAR - 6, 0x116d82, 6));
            }
            list.push(Draw::new(x + 6, 0, w - 6, BAR, 0xf2f6fc, 1).label(name));
        }
        for s in shapes {
            self.paint(s.clip_rect.intersect(screen), &s.shape);
        }
        let mut keep = [0usize; 5];
        let mut left = 512 - list.len();
        for priority in (1..=4).rev() {
            let n = self
                .pending
                .iter()
                .filter(|(p, _)| *p == priority)
                .count()
                .min(left);
            keep[priority as usize] = n;
            left -= n;
        }
        // Later controls (modal dialogs and menus) are on top.
        let offset = list.len();
        for (p, d) in self.pending.drain(..).rev() {
            if keep[p as usize] > 0 {
                list.push(d);
                keep[p as usize] -= 1;
            }
        }
        list[offset..].reverse();
        list
    }
}

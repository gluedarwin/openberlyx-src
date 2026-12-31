//! Non-blocking file picker for the guest filesystem.
use crate::file_dialog::Kind;
use std::{cell::RefCell, path::PathBuf, sync::mpsc::Sender};
type Reply = Sender<Option<Vec<PathBuf>>>;
struct Dialog {
    kind: Kind,
    title: String,
    dir: PathBuf,
    name: String,
    filter: Vec<String>,
    files: Vec<(bool, String)>,
    selected: Vec<PathBuf>,
    tx: Reply,
    error: String,
    confirm: Option<PathBuf>,
}
thread_local! {static CURRENT:RefCell<Option<Dialog>>=const{RefCell::new(None)};}
pub fn open(
    kind: Kind,
    title: String,
    dir: Option<PathBuf>,
    name: String,
    filter: Vec<String>,
    tx: Reply,
) {
    let base = dir.filter(|p| p.is_dir()).unwrap_or_else(|| {
        let docs = PathBuf::from("/Home/Documents");
        if docs.is_dir() {
            docs
        } else {
            std::env::current_dir().unwrap_or_else(|_| "/Home".into())
        }
    });
    let mut d = Dialog {
        kind,
        title,
        dir: base,
        name,
        filter,
        files: Vec::new(),
        selected: Vec::new(),
        tx,
        error: String::new(),
        confirm: None,
    };
    d.refresh();
    CURRENT.replace(Some(d));
}
impl Dialog {
    fn refresh(&mut self) {
        self.confirm = None;
        self.selected.clear();
        self.files.clear();
        self.error.clear();
        match self.dir.read_dir() {
            Ok(items) => {
                for f in items.flatten() {
                    let name = f.file_name().to_string_lossy().into_owned();
                    if name != "." && name != ".." {
                        self.files.push((f.path().is_dir(), name));
                    }
                }
            }
            Err(e) => self.error = e.to_string(),
        }
        self.files.sort_by_key(|(dir, n)| (!dir, n.to_lowercase()));
    }
    fn submit(&mut self) -> Option<Vec<PathBuf>> {
        if !self.selected.is_empty() {
            return Some(self.selected.clone());
        }
        let mut p = self.dir.join(&self.name);
        if self.kind == Kind::Folder && p.is_dir() {
            return Some(vec![p]);
        }
        if p.is_dir() {
            self.dir = p;
            self.name.clear();
            self.refresh();
            return None;
        }
        if self.kind == Kind::Save {
            if p.extension().is_none()
                && let Some(ext) = self
                    .filter
                    .first()
                    .filter(|s| !s.is_empty() && !s.contains(['*', '/']))
            {
                p.set_extension(ext);
            }
            if p.exists() && self.confirm.as_ref() != Some(&p) {
                self.error = format!("Replace {}? Press Save again to confirm.", p.display());
                self.confirm = Some(p);
                return None;
            }
        } else if self.kind == Kind::Folder || !p.is_file() {
            self.error = "Choose an existing path".into();
            return None;
        }
        Some(vec![p])
    }
}
pub fn show(ctx: &egui::Context) {
    CURRENT.with_borrow_mut(|slot| {
        let Some(d) = slot else { return };
        let mut done = None;
        let modal = egui::Modal::new(egui::Id::new("berlyx-file-picker")).show(ctx, |ui| {
            ui.set_width(490.);
            ui.heading(if d.title.is_empty() {
                "Choose a file"
            } else {
                &d.title
            });
            ui.horizontal(|ui| {
                if ui.button("Up").clicked() && d.dir.pop() {
                    d.refresh();
                }
                if ui.button("Home").clicked() {
                    d.dir = "/Home".into();
                    d.refresh();
                }
                ui.label(d.dir.display().to_string());
            });
            ui.separator();
            let mut enter = None;
            let mut submit = false;
            egui::ScrollArea::vertical().max_height(185.).show_rows(
                ui,
                24.,
                d.files.len(),
                |ui, range| {
                    for i in range {
                        let (folder, name) = &d.files[i];
                        let path = d.dir.join(name);
                        let selected = d.selected.contains(&path) || d.name == *name;
                        let label = if *folder {
                            format!("[ {name} ]")
                        } else {
                            name.clone()
                        };
                        let r = ui.selectable_label(selected, label);
                        if r.clicked() {
                            d.error.clear();
                            d.confirm = None;
                            if *folder {
                                enter = Some(path);
                            } else if d.kind == Kind::PickMany {
                                if selected {
                                    d.selected.retain(|p| p != &path)
                                } else {
                                    d.selected.push(path)
                                }
                            } else {
                                d.name = name.clone();
                                submit = r.double_clicked();
                            }
                        }
                    }
                },
            );
            if let Some(path) = enter {
                d.dir = path;
                if d.kind != Kind::Save {
                    d.name.clear();
                }
                d.refresh();
            }
            ui.separator();
            let r = ui.add(
                egui::TextEdit::singleline(&mut d.name)
                    .desired_width(480.)
                    .hint_text("Name or full path"),
            );
            if r.changed() {
                d.selected.clear();
                d.confirm = None;
                d.error.clear();
            }
            submit |= r.lost_focus() && ui.input(|i| i.key_pressed(egui::Key::Enter));
            if !d.error.is_empty() {
                ui.label(&d.error);
            }
            ui.horizontal(|ui| {
                if ui.button("Cancel").clicked() {
                    done = Some(None)
                }
                let label = match d.kind {
                    Kind::Save => "Save",
                    Kind::Folder => "Choose folder",
                    _ => "Open",
                };
                if (ui.button(label).clicked() || submit)
                    && let Some(paths) = d.submit()
                {
                    done = Some(Some(paths))
                }
                if !d.selected.is_empty() {
                    ui.label(format!("{} selected", d.selected.len()));
                } else {
                    ui.label(
                        d.filter
                            .iter()
                            .take(6)
                            .cloned()
                            .collect::<Vec<_>>()
                            .join(", "),
                    );
                }
            });
        });
        if modal.should_close() {
            done = Some(None)
        }
        if let Some(answer) = done {
            let _ = d.tx.send(answer);
            *slot = None;
            ctx.request_repaint();
        }
    });
}

//! OpenBerlyx entry point. All editors use the same application state.
#![allow(dead_code)]
extern crate self as eframe;
pub use egui;
pub use ob::{App, CreationContext, Frame, glow};
mod app;
mod autocorrect;
mod barcode;
mod blocks;
mod brand;
mod chart_picture;
mod charts;
mod cjk_fonts;
mod cli;
mod clip_history;
mod common;
mod db_view;
mod default_apps;
mod diag;
mod doc_view;
mod file_dialog;
mod fonts;
mod formula_help;
mod gradient;
mod gradient_ui;
mod headless;
mod i18n;
mod icons;
mod images;
mod imposition;
mod ink;
mod instance;
mod jobs;
mod labels_ui;
mod library;
#[cfg_attr(not(feature = "empresa"), path = "license_free.rs")]
mod license;
mod links;
mod lockfile;
mod mail;
mod mcp;
mod media;
mod merge_data;
mod net;
mod note_view;
mod ob;
mod objects;
mod painter;
mod palette;
mod pdf_out;
mod pdf_view;
mod pii;
mod policy;
mod portable;
mod print;
mod read_aloud;
mod script;
#[cfg_attr(not(feature = "empresa"), path = "seats_free.rs")]
mod seats;
mod selection_pane;
mod settings;
mod shapes;
mod sheet_view;
mod slides_view;
mod speech;
mod spell;
mod symbols;
#[path = "ob/clipboard.rs"]
mod sysclip;
mod templates;
mod text_fx;
mod text_fx_ui;
mod theme;
mod themes_ui;
mod thesaurus;
mod toolstrip;
mod touch;
mod vtext;
mod widgets;
mod window_frame;

fn main() {
    let started = std::time::Instant::now();
    apex_io::picture::set_decoder(|b| {
        images::decode(b).map(|d| (d.width, d.height, d.rgba.to_vec()))
    });
    let args: Vec<_> = std::env::args().skip(1).collect();
    if args
        .first()
        .is_some_and(|x| x == "--ob-window" || x == "--ob-probe")
    {
        diag::install();
        ob::window(&args, started);
        return;
    }
    if let [cmd, path] = args.as_slice()
        && cmd == "new-notebook"
    {
        let file = std::path::Path::new(path);
        if file.exists() || !note_view::is_note_file(file) {
            eprintln!("Choose an unused .apexnote path");
            std::process::exit(2)
        }
        if let Err(e) = note_view::NoteView::create(file) {
            eprintln!("Cannot create notebook: {e:?}");
            std::process::exit(1)
        }
        return;
    }
    if let Some(code) = cli::run(&args) {
        std::process::exit(code);
    }
    eprintln!(
        "BerlyxOffice    gui /Home/.fix/office.lua
Terminal       berlyxoffice tui [file]
Commands       berlyxoffice --help"
    );
}

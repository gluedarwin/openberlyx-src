# BerlyxOffice

BerlyxOffice is an experimental native port of the public **ApexDesk 1.1.0** suite for x86-64 OpenBerlyx. It brings the document, spreadsheet, presentation, database, notebook and PDF editors into one application. The build uses the original Rust editing engines, a new OpenBerlyx display and input backend, and a guest package recipe. You supply a stock OpenBerlyx installation. This project contains no operating system image.

**Scope.** This is a source port of the GPL edition. It has incomplete feature parity with the newer ApexDesk repository. See [port status and limitations](docs/port.md) before using it with valuable files. Keep backups, especially when using an emulator or working close to the guest's file size limit.

## Build on Linux

Use an x86-64 Linux host with GNU Make, GCC, musl-gcc, a Rust toolchain installed with rustup, Python 3.12 and libzstd.so.1. The build was developed with Rust 1.101.0. The first build downloads crates pinned in Cargo.lock and compiles the suite. From this directory run

```sh
rustup target add x86_64-unknown-linux-musl
make package
```

For fewer concurrent compiler jobs use `make package JOBS=2`. The output directory `dist/port` holds the native program's launchers, compressed load segments and verified installation recipe. `dist/office.ob` contains only the recipe and its manifest for OpenBerlyx's read-only file import. Keep the two outputs from the same build together.

## Install on OpenBerlyx

Use an image containing the matching `vendor/additional/office.tsv` index from [OpenBerlyx](https://github.com/gluedarwin/openberlyx-src). Open the Store with F4 and choose **BerlyxOffice → Install**. Alternatively open Terminal with F2 and run

```sh
fix install berlyxoffice
berlyxoffice
```

The same commands work with `fixpkg` and the full package path `misc/berlyxoffice`. The guest fetches the 17 files from [dist/berlyxoffice](../../dist/berlyxoffice), checks their sizes and hashes against its read-only index, then installs the suite under `/Home/.fix`. No local file server is needed. For offline installation, stage the exact package files in `/Home/berlyxoffice` and use `fix install --offline berlyxoffice`. Avoid updating with a document open. A live session is temporary.

Launch from the Store, launcher or Terminal. The OS resumes loading automatically. Use Open, Save and Quit inside the window. For help and package maintenance run

```sh
fix info berlyxoffice
fix run berlyxoffice --version
berlyxoffice eval 41+1
fix remove berlyxoffice
```

## Rebuilding the distribution

Run `make package` with the pinned Rust toolchain above. Publish only the payloads named in `dist/port/office.tsv` and that manifest in the branch's `dist/berlyxoffice` directory. Copy the same manifest into the OS tree at `vendor/additional/office.tsv`, update the branch checksums and rebuild the OS image before deploying new builds. A different toolchain can change the hashes. The generated `office.ob` and local HTTP recipe are for standalone development tests only.

## Terminal tools

```sh
berlyxoffice --help
berlyxoffice tui
berlyxoffice eval 6+7
berlyxoffice convert sales.csv --to xlsx
berlyxoffice set sales.xlsx B1 =A1*3
berlyxoffice get sales.xlsx B1
berlyxoffice convert memo.docx --to pdf
berlyxoffice new-notebook notes.apexnote
```

In the terminal editor, use the backtick key for the menu. Its text grid approximates unsupported Unicode characters. Use the window for the complete set of editor views. Some upstream help strings describe commands that require an external service or a separate business license.

## Tests

Set `OB_SRC` to a stock checkout of the tested revision. The host tests use a temporary profile and package prefix. The guest test uses the stock `tests/boot.py` harness with an ephemeral VM, no user disk and a loopback server. It needs Pillow, QEMU with user networking, and the existing kernel test target. Stop `make serve` before the guest test.

```sh
make test OB_SRC=../openberlyx-src
make -C ../openberlyx-src kernel
OB_ICOUNT=1 OB_INTERACTIVE=1 make test-guest OB_SRC=../openberlyx-src
```

The VM test saves its serial log and screenshot to `dist/guest.log` and `dist/guest.png`. See [the verification notes](docs/port.md) for what each test establishes.

## Source and license

BerlyxOffice is distributed under [GPL version 3 or later](LICENSE). The 2026-12-30 port preserves the public ApexDesk 1.1.0 source from [commit f35e6fa](https://github.com/haoxiang88/apexdesk/tree/f35e6fa10470156a4e55febdf9f8bc2920031b82), published on 2026-10-15. [UPSTREAM.md](UPSTREAM.md) records the original project's documentation and licensing. Its installer and platform instructions refer to the original project. See also [third-party notices](THIRD-PARTY-NOTICES.md).

The [current ApexDesk notice](https://github.com/apexdesk/apexdesk/blob/ff69d2b33bf175164670b96897c5eabf34d38b7b/NOTICE) distinguishes the earlier GPL releases from the later PolyForm Strict code. This tree uses the earlier GPL sources. It contains no proprietary Empresa implementation. BerlyxOffice is an independent project.

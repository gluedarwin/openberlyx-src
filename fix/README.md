# fix

## OpenBerlyx guest

Run `fix list` for bundled and installed ports or `fix search TERM` for the NetBSD catalog. A bare name works if it maps to one catalog path. Use `category/package` to disambiguate. The F4 Store uses the same guest program.

    fix install pngcheck
    fix info pngcheck
    fix install --online archivers/lunzip
    fix install sysutils/tree
    fix remove pngcheck zlib

`fix install` chooses bundled sources when available. `--online` requests current metadata and distfiles. `--offline` rejects remote dependencies. `fix sync` installs missing ports from /Home/fix.conf, one per line, leaving unrelated packages in place.

The OB user-mode launcher executes native.py in isolated CPython. Unprivileged builds use a private directory under /tmp, OB networking and the embedded GCC, G++ and Binutils executables. Installations use staged files under /Home/.fix. Hidden receipts record source versions, dependency names and owned files. Shared prerequisites are reused. Removal refuses libraries with dependents. Files from trusted sources only should be installed.

### Supported source formats and limits

- FIGlet, Par, Lzip, zlib, PNGCheck and single-threaded Pigz have offline sources. The pkgsrc zlib port uses its own FILESDIR tree, which is bundled. Online builds compare the upstream version to this source. For bundled archive recipes, changed upstream checksums require a matching recipe update.
- Dependencies come from literal DEPENDS, BUILD_DEPENDS, TOOL_DEPENDS and package buildlink3.mk includes. Version checks handle simple numeric comparisons. The resolver detects cycles, tracks dependencies and links local static libraries. It does not implement all make conditionals or the full pkgsrc bootstrap framework.
- The general adapter reads literal DISTNAME assignments and simple variables, selects top-level C or C++ units, recognizes simple OBJS lists and uses selected preprocessor definitions and language modes. It does not execute arbitrary fetched shell or configure scripts. An online port needs a single gzip, bzip2 or xz tarball under 2 MiB with NetBSD size, SHA512 and BLAKE2s entries. The unpacked archive must fit 20 MiB. Up to 40 translation units are selected. Only limited single-source patches are supported.
- Large files use contiguous 32 KiB units from separate persistent and temporary pools sized at boot, including a trailing byte. Task count, compiler memory and available system calls constrain larger projects. There is no guarantee that an entry in the search index builds. Packages using CMake, Meson, Autoconf, threads, complex libtool rules or non-C languages usually need porting. The guest has no signed cache or generation switching.
- The original host program below is independent of this guest command. The guest does not call it.

## Separate host program

The rest of this document covers fix.py, the original BSD-3-Clause host program. It uses Python 3.8+ to build source packages into a user-owned store, share signed results and switch project generations. The OB guest does not call this host program.

## Install and try it

Install `fix.py` as an executable named `fix` somewhere on PATH, or build the standalone executable. The commands below assume your user bin directory is on PATH.

    mkdir -p "$HOME/.local/bin"
    install -m 755 fix.py "$HOME/.local/bin/fix"
    fix doctor

Run the next example in a new project directory. The NetBSD tree exports ordinary pkgsrc files without a fix signature, so use this example only after reviewing the recipe and accepting that source. A public export can change after release.

    fix repo add netbsd https://raw.githubusercontent.com/NetBSD/pkgsrc/trunk/misc/figlet/ --insecure
    fix search figlet --versions
    fix init figlet@netbsd
    fix fetch
    fix --offline build
    fix status
    fix shell -- figlet OB
    fix remove figlet
    fix rollback
    fix shell -- figlet OB

The first build requires an available compiler, make, patch and Bash. Use `fix shell` for an interactive shell. The shell prepends the active environment's bin directories and exports package variables. Shells have ordinary user privileges and network access.

## Projects and repositories

The default manifest is fix.yml. Use `--file PATH` to choose another. Project paths identify independent environments. The following YAML declares a repository preference, a cache and constraints. Register the names first.

    repos: [stable, current]
    caches: [team]
    packages:
      greet: "^1.2"
      banner: {repo: stable, version: ">=1,<2"}

The built-in parser accepts nested mappings, lists, quoted strings, simple inline lists and maps, and basic block strings. It also accepts JSON and writes JSON-compatible YAML. Quotes are recommended around versions. Anchors, tags and full YAML round-tripping are unsupported. Editing commands rewrite the manifest and remove comments.

    fix repo add stable https://packages.example.org/stable/ --key "$REPO_PUBLIC_KEY"
    fix repo update stable
    fix repo list
    fix install greet@^1.2
    fix install banner@stable
    fix tree
    fix path greet
    fix --build-from-source upgrade

Project order takes precedence over registration order. The last fallback is ~/.fix/local/NAME/fix.yml. One version is selected for each package name. Use exact versions, *, caret ranges or comma-separated comparisons. Conflicting constraints and dependency cycles fail. A repository can contain pkgsrc, ports and native recipes. The resolver selects the first compatible entry without backtracking.

An HTTP(S) base can expose INDEX, fix-repo.json, index.json or a BSD Makefile directory. A direct INDEX URL, tar archive, local path, Git URL ending in .git, and git+URL are supported. For a sparse checkout use `git+https://github.com/NetBSD/pkgsrc.git#trunk:misc/figlet`. For branches, register separate checkout URLs under distinct names. Git needs the git executable. Repository archives and Git exports should use absolute distfile mirrors. Prefer an indexed subset. Recursively importing a whole pkgsrc tree is expensive and encounters unsupported make expressions.

An INDEX can contain a JSON array of records with name, version, path and files. The files mapping binds each recipe file name relative to the package path to the SHA256 of its bytes. Include Makefile, distinfo, PLIST and each patch, or fix.yml and its patches. A record may also embed a recipe mapping directly. Basic pipe-delimited rows accept name, version, path, comma-separated distfile names and corresponding SHA256 values. A signed external recipe still requires file hashes. A trusted publisher can generate fix-repo.sig beside INDEX using the following code in the directory containing fix.py. The signed name must match the registration name.

    from pathlib import Path
    import fix
    name, seed = fix.secret(Path.home() / ".fix/signing.key")
    raw = Path("INDEX").read_bytes()
    sig = fix.sign(seed, fix.index_message("stable", raw))
    Path("fix-repo.sig").write_text(name + ":" + fix.b64(sig) + "\n")

The signature covers `fix-repo-1;<index-sha256>;<name>`. An invalid update leaves the previous index intact. Supply the verified public key through `--key NAME:BASE64`. Unsigned repositories require explicit `--insecure`. A repository publisher controls the build steps you run. Only register sources you trust.

## Native recipe

For a local project, put the following in fix.yml with a source directory named src. For a standalone recipe under ~/.fix/local/, use a subdirectory matching the package name. The same file can use a remote source instead.

    package:
      name: greet
      version: "1.2.0"
      description: Friendly greeter
    depends:
      banner: "*"
    build_depends: {}
    source:
      type: local
      dir: src
      exclude: ["*.o"]
    build:
      steps:
        - 'mkdir -p "$FIX_OUT/bin"'
        - 'cc greet.c -o "$FIX_OUT/bin/greet"'
    env:
      GREET_HOME: "%(out)s"

For tarball, pkgsrc or ports sources, use source.master_sites and source.distfiles. Each distfile has name, size in bytes, and at least one of sha256, sha512, blake2s or sha1. The fetcher checks every supplied digest. Use a list of repository-relative source.patches and optionally specify strip and wrksrc. Git sources accept url, ref and an optional pinned commit. Local sources and patches are hashed before staging. Ordinary local build steps receive only the copied source snapshot. Use source.exclude to omit generated files.

Steps run together in Bash with errexit and pipefail. The placeholders are `%(name)s`, `%(version)s`, `%(src)s`, `%(out)s`, `%(dep:NAME)s`, `%(jobs)s` and `%(distdir)s`. Shell equivalents include FIX_SRC, FIX_OUT, FIX_DISTDIR and FIX_DEP_NAME. SOURCE_DATE_EPOCH is fixed and TZ is UTC. Use `--jobs N` to change parallelism. Use `-v` for progress and `-q` for quiet operation.

pkgsrc support includes common assignment syntax, simple variable substitution, DISTNAME, PKGNAME, CATEGORIES, HOMEPAGE, COMMENT, MASTER_SITES, DISTFILES, EXTRACT_SUFX, DEPENDS, BUILD_DEPENDS, WRKSRC, PATCHDIR and common SUBST_SED and SUBST_VARS forms. Plain PLIST and pkg-plist paths are checked after installation. The tool does not evaluate bsd.pkg.mk, all conditional options or arbitrary port-specific targets. Legacy FTP sites are tried over HTTPS with CDN fallbacks. Additional mirror prefixes can be listed under distfile-mirrors in ~/.fix/config.yml. Standard HTTP proxy variables are honored.

## Signing and caches

    fix keygen -o ./publisher.key
    fix cache add team https://cache.example.org/fix/
    fix push --cache team --key ./publisher.key

Keep the secret outside the source tree and repository. The key file is created with mode 0600. Share only the printed public key over a verified channel. Consumers can run the following with that public key and the project manifest and lock.

    fix trust "$CACHE_PUBLIC_KEY"
    fix cache add team https://cache.example.org/fix/
    fix pull --cache team
    fix status
    fix untrust "$KEY_NAME"

The default secret is ~/.fix/signing.key. The pure Python Ed25519 implementation uses variable-time integer arithmetic. Protect the signing host. A directory or HTTP(S) prefix with PUT support can receive a push. A cache key pin restricts the locally trusted keys. A manifest cannot grant trust. Cache entries include a signed canonical file listing digest, compressed size and sorted dependency hashes. The client verifies the signature, archive size and SHA256, checks extracted paths and contents against the listing, and checks dependencies before atomic installation. Gzip is the default. Use `push --compression zstd` with zstd or zstandard available on both ends.

Only signed results are substituted. An untrusted signature falls back to source in a normal build. Pull fails if anything is unavailable or untrusted. Corrupt signed entries abort. Use `--no-substitute` to skip caches and `build -f` to compare an existing output with a new source build. A push verifies the whole closure before uploading archives and then metadata. No private key is included. Signatures cover indexes and cache entries. Distfiles rely on checksums from the chosen recipe.

## State and isolation

The default store is ~/.fix/store/HASH-NAME-VERSION. The 12-digit hexadecimal prefix is derived from the sources, checksums, patches, build instructions, environment and dependency hashes. Mirror URLs are excluded. The store records the full derivation hash and checks for collisions. Each .fix-meta.json includes provenance and the canonical content digest. The lock pins resolved recipes for subsequent builds. Upgrade resolves the current cached indexes again. Run repo update first to refresh them.

Generations live under ~/.fix/generations/ENV. Identical results do not advance the generation. `fix generations` marks the active generation. `fix rollback [N]` switches the pointer without rebuilding, fetching or rewriting the manifest. `fix generations --delete N` removes an inactive generation. `fix gc --dry-run` reports reachability across environments. `fix gc` retains all generations. `fix gc -d` removes old generations before collecting unreferenced packages. Purge removes managed state including the default signing key. Back it up first.

Builds use a private directory, a process lock, a restricted environment and a Linux seccomp filter that denies socket operations. The filter is mandatory on supported x86-64 and AArch64 Linux hosts. When Landlock ABI 3 is available it also limits filesystem access to the workspace, outputs, dependencies and selected system paths. Otherwise build steps retain the host user's filesystem privileges. Use a disposable account for unfamiliar software. This is a single-user tool with no privileged daemon, multi-user store protection or remote rollback. Toolchains and absolute paths can affect reproducibility and binary portability. Offline builds require locally available inputs and repository state. Some nonrelocatable binaries require matching store prefixes on both machines.

## Verification

Run `make test-mini`, `make test` and `make test-binary`. The last target requires PyInstaller, strip and a system Python with a shared library. The smoke suite starts an isolated local HTTP server and uses temporary FIX_TEST_HOME directories. It checks real compilation, signed metadata, wrong keys, tampering, mirror fallback, generations and rollback, GC and local recipes. Use `fix help` for the complete command list.

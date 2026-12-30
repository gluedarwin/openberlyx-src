# OpenBerlyx additional packages

## Luma

Luma is a LuaJIT IDE for [OpenBerlyx](https://github.com/gluedarwin/openberlyx-src). Use an image with Luma support. The IDE installs as a separate app and opens the Counter example on first launch.

In the OB terminal, run

```sh
fixpkg install luma
luma
```

The Store also has a Luma card. The default install assembles the six source modules in OB from the release snapshot and uses the system LuaJIT, widget library and Git. Use `fixpkg install --online luma` to fetch the matching verified release from this repository. An earlier ISO without the IDE event channel cannot launch this package.

To try a project, open **Tests** or **Run**. Use **File → Install with Fix** and enter a semantic version. The IDE writes `/Home/Counter.obfix` and `/Home/Counter.lua`. In Terminal, use `Counter` or `fixpkg run Counter` to launch the installed project. The IDE stays in its own window. Preview and terminal commands run with your local user permissions. Run only projects you trust.

```sh
fixpkg info luma
fixpkg rm luma
```

Removing Luma leaves the project folders under `/Home` intact. An installed disk keeps your projects across boots. A live session is temporary.

## Package maintenance

```sh
python3 devel/luma/package.py
(cd dist && sha256sum -c SHA256SUMS)
(cd devel/luma && luajit tests/unit.lua)
```

The generated `dist/luma.obfix` contains UTF-8 Lua sources. The [OS source](https://github.com/gluedarwin/openberlyx-src/tree/main/vendor/additional) pins the reviewed package for offline installation. Updating the trusted IDE requires rebuilding the OS snapshot and digest together. The widget library and its original license are in `devel/luma/vendor`.

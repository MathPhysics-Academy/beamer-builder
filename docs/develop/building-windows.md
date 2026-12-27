# Building on Windows

This page covers Windows with Visual Studio's compiler (MSVC). macOS and
Linux are covered in [Building from source](building.md), which also
explains the project's options and what configure leaves out; read it
for anything this page does not repeat.

This page follows CI's recipe: the `windows` job in
`.github/workflows/ci.yml` builds from scratch on each pull request.
Where this page and CI differ, CI is right. Everything here is
PowerShell.

## What you need

| What | Version | Notes |
|---|---|---|
| Visual Studio or its Build Tools, with the C++ workload | One whose MSVC has `import std` | CI uses the one on the `windows-2025` runner. MSVC 14.52 (Build Tools 2026) builds it too. |
| CMake | 4.4 or newer | CI uses 4.4.5. `winget install Kitware.CMake` |
| Ninja | 1.11 or newer | `winget install Ninja-build.Ninja` |
| Qt | 6.12 | Qt's own `msvc2022_64` build of 6.12.1, fetched by `cmake/install-qt.cmake`. Only the window needs it. |
| PDFium | chromium/8165 | `pdfium-win-x64.tgz` from [bblanchon/pdfium-binaries](https://github.com/bblanchon/pdfium-binaries). |
| OpenSSL | 3.0 or newer | CI uses the one on the runner. [Shining Light's Win64 OpenSSL](https://slproweb.com/products/Win32OpenSSL.html) in `C:\Program Files\OpenSSL-Win64` is found with no hint. |
| Capy, Corosio, Glaze | the commits in `cmake/DeckDependencyCommits.cmake` | Built and installed by `cmake/build-dependencies.cmake`. |
| TeX with Beamer | optional | For the tests that build decks. CI uses TinyTeX v2026.11, the one the app downloads. |
| NSIS | optional | Needed for the installer. The build must be able to find `makensis`. |

!!! warning "Where OpenSSL's installer puts its DLLs"
    Shining Light's installer asks where to copy OpenSSL's DLLs. Choose
    **The OpenSSL binaries (/bin) directory**, not the Windows system
    directory. The install step leaves out every DLL it finds in
    `C:\Windows\System32`, so with the DLLs there the app and `beambu`
    are installed without `libssl` and `libcrypto`: they run on your
    computer and on no one else's. An installer made on 2026-12-26 on a
    computer set up that way contained neither DLL.

## Open a shell with MSVC

`cl` and the Windows SDK must be on the PATH. Either open
**Developer PowerShell for VS** from the Start menu and make sure it is
the x64 one, or enter the developer shell from any PowerShell, as CI
does:

```powershell
$vs = & "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -property installationPath
Import-Module "$vs\Common7\Tools\Microsoft.VisualStudio.DevShell.dll"
Enter-VsDevShell -VsInstallPath $vs -SkipAutomaticLocation -DevCmdArguments "-arch=x64 -host_arch=x64"
```

Do this in every new terminal you build from.

## Install what you need

The commands below put everything in one folder outside the checkout.
Pick any folder, and run them from the top of your checkout:

```powershell
$DEPS = "C:\beamer-builder-deps"
New-Item -ItemType Directory -Force $DEPS | Out-Null
```

1. Unpack PDFium. CI checks the archive against `PDFIUM_SHA256_WINDOWS`
   in `ci.yml`. Use Windows' own `tar`: Git's `tar`, which may be found
   first, is a different program.

    ```powershell
    Invoke-WebRequest "https://github.com/bblanchon/pdfium-binaries/releases/download/chromium%2F8165/pdfium-win-x64.tgz" -OutFile pdfium.tgz
    (Get-FileHash pdfium.tgz -Algorithm SHA256).Hash
    New-Item -ItemType Directory -Force "$DEPS\pdfium" | Out-Null
    & "$env:SystemRoot\System32\tar.exe" -xzf pdfium.tgz -C "$DEPS\pdfium"
    ```

2. Install Qt. The script downloads Qt's own MSVC build of 6.12.1,
   checks each archive against the SHA-256 pinned in it, and unpacks it
   into the prefix:

    ```powershell
    cmake -DPREFIX="$DEPS/qt" -DPLATFORM=windows -P cmake/install-qt.cmake
    ```

3. Build Capy, Corosio and Glaze with MSVC. `CLONE` clones them into a
   folder at the tested commits. MSVC cannot link a Release program
   against Debug libraries, or the other way round, so each kind of
   build has a folder of its own, and the presets below look in these.
   Build the one you want, or both:

    ```powershell
    # for a Debug build (the msvc-debug preset)
    cmake -DCLONE="$DEPS/src" -DPREFIX="$DEPS/install" -DBUILD_TYPE=Debug "-DCMAKE_ARGS=-DCMAKE_CXX_COMPILER=cl" -P cmake/build-dependencies.cmake
    # for a Release build (the msvc-release preset)
    cmake -DCLONE="$DEPS/src" -DPREFIX="$DEPS/install-release" -DBUILD_TYPE=Release "-DCMAKE_ARGS=-DCMAKE_CXX_COMPILER=cl" -P cmake/build-dependencies.cmake
    ```

4. For the tests that build decks, put a TeX with Beamer on the PATH
   before you configure. Configure looks for TeX, and if it does not
   find it, it does not register the tests that need it. CI unpacks
   `TinyTeX-v2026.11.zip` from
   [rstudio/tinytex-releases](https://github.com/rstudio/tinytex-releases)
   and adds its `bin\windows` folder.

## Configure

Use one of the presets in `CMakePresets.json`:

| Preset | The build | Capy, Corosio and Glaze from |
|---|---|---|
| `msvc-debug` | Debug | `install` |
| `msvc-release` | Release | `install-release` |
| `msvc-asan` | Debug, with the address sanitizer | `install-asan` |

They find everything through one environment variable,
`BEAMER_BUILDER_DEPS`, the folder you installed into above:

```powershell
$env:BEAMER_BUILDER_DEPS = "C:/beamer-builder-deps"
cmake --preset msvc-debug
```

A preset sets the compiler (`cl`), the Ninja generator, the build
folder `build/<preset name>`, where Qt, PDFium and the three libraries
are, and Qt's `bin` folder on the PATH: the build runs programs that
load Qt's DLLs, and so do the app and its tests. The MSVC shell is still
yours to open.

Read what configure prints. It says so when it leaves the window out
(Qt not found) or the TeX tests out (no TeX found).

`msvc-asan` needs the three libraries built with the sanitizer too:
pass `-DSANITIZE=address -DHARDEN=debug` and
`-DPREFIX="$DEPS/install-asan"` to `build-dependencies.cmake`. MSVC has
the address sanitizer and no other.

## Build

```powershell
cmake --build --preset msvc-debug
```

The programs are in `build\msvc-debug\bin`: `beamer-builder.exe`,
`beambu.exe` and the tests. They start from a shell that has Qt's `bin`
on its PATH (`$env:PATH = "$env:BEAMER_BUILDER_DEPS\qt\bin;$env:PATH"`).

CMake may print "Disagreement of the location of the 'std' module"
while building. The build still finishes; the cause is not yet known.

## Run the tests

[Testing](testing.md) describes each test. On Windows, run them with:

```powershell
ctest --preset msvc-debug -LE app      # everything but the window
ctest --preset msvc-debug -L app -j4   # the window's parts
```

To run one part of the window's tests, here `sections`, from a shell
that has Qt's `bin` on its PATH (the presets set it for `cmake` and
`ctest`, not for your shell):

```powershell
$env:PATH = "$env:BEAMER_BUILDER_DEPS\qt\bin;$env:PATH"
$env:DECK_APP_ONLY = "sections"
.\build\msvc-debug\bin\deck_app_tests.exe tests\corpus
```

`deck_app_tests.exe --list` names the parts. The window's tests run
without showing a window; `$env:QT_QPA_PLATFORM = "windows"` makes them
show real windows, and some parts do not pass that way.

On a Windows computer other than CI's, these problems can occur:

- **Antivirus that reads encrypted connections.** `fetch_local` checks
  certificates against a server on the same computer. An antivirus that
  opens TLS connections and signs them again, including connections to
  `localhost`, makes the test's good-certificate checks fail with
  "certificate verify failed".
  Norton does this. The rest of the suite is not affected. The test is
  registered only when configure finds `openssl.exe`, beside the OpenSSL
  the build uses or on the PATH.
- **Smart App Control.** It can block the test programs you have just
  built, since they are not signed. It blocked them on one Windows 11
  computer until it was turned off.
- **`app.themes`** fails on some runs and passes on others, at a
  different check each time. It is a timing fault in the test that has
  not yet been located.
- **A link step fails with `LNK1104: cannot open file`** on a test
  program from time to time. Build again and it links; something on the
  computer had the file open.

## Make the installer

With NSIS installed, run `cpack` from a Release build's folder:

```powershell
cmake --preset msvc-release
cmake --build --preset msvc-release
cd build/msvc-release
cpack -G NSIS
```

The installer is `packages\beamer-builder-<version>-Windows-x64.exe`.
Make the installer you give to others from a Release build. An
installer from a Debug build is enough for trying the installer itself.

Keep three things in mind when you try an installer:

- Start it from File Explorer. If you start it from the shell you build
  in, it inherits that shell's PATH, which the MSVC environment makes
  longer than the 1,024 characters the installer can read, and it then
  leaves the PATH alone.
- If you install over a copy that is already there and answer Yes to
  uninstalling it, the installer takes `beambu` off the PATH
  ([Installing](../guide/installing.md#install-on-windows)).
- Check that the installed `bin` folder has `libssl-*.dll` and
  `libcrypto-*.dll` (see the warning at the top of this page).

## Where to go next

- [Testing](testing.md): what the tests are and how to run a part of
  them.
- [Architecture](architecture.md): how the code is laid out.

# Building from source

This page covers macOS and Linux. Windows has
[a page of its own](building-windows.md).

The most reliable recipe is the one CI uses: `.github/workflows/ci.yml`
builds every platform from scratch on each pull request, and this page
follows it.
Where the two differ, CI is right.

## What you need

| What | Version | Notes |
|---|---|---|
| CMake | 4.4 or newer | CI uses 4.4.5. `import std` is still experimental in CMake and is switched on by a value that changes between CMake releases (`cmake/DeckCxxModuleStd.cmake`). |
| Ninja | 1.11 or newer | The presets and CI use the Ninja generator; CMake needs 1.11 or newer to build C++ modules with it. |
| A C++23 compiler with `import std` | Clang 23 with libc++, or GCC 16 with libstdc++ | See [which compiler](#choose-a-compiler) below. |
| Qt | 6.12 | Qt's own build of 6.12.1, fetched by `cmake/install-qt.cmake`. Only the window needs it. |
| PDFium | chromium/8165 | The prebuilt archives from [bblanchon/pdfium-binaries](https://github.com/bblanchon/pdfium-binaries). |
| OpenSSL | 3.0 or newer | Releases ship 3.5 or newer, for the TeX download's key exchange; 3.0 builds and passes the tests. |
| Capy, Corosio, Glaze | the commits in `cmake/DeckDependencyCommits.cmake` | Built and installed by `cmake/build-dependencies.cmake`. |
| TeX with Beamer | optional | Needed only for the tests that build decks, the window's tests among them. |

Nothing is downloaded while the project configures: every library is
installed first and found through `CMAKE_PREFIX_PATH` (or `PDFium_DIR`).

## Choose a compiler

Qt's own builds use each platform's own C++ library, and the window is
built only when Qt's C++ library is the one your build uses. The
configure step checks this (`DECK_QT_SAME_CXX_LIBRARY`) and leaves the
window out if it is not.

| Platform | Compiler and library | The window |
|---|---|---|
| macOS | Homebrew's Clang 23 with its libc++ | Built. Qt's macOS build uses libc++ too. |
| Linux | GCC 16 with libstdc++ | Built. Qt's Linux build is made with GCC. |
| Linux | Clang 23 with libc++ | Not built. Only the libraries, `beambu` and their tests are built. CI's sanitizer jobs build this way. |

!!! note "Not Apple Clang"
    Apple Clang, the compiler that comes with Xcode and the Command Line
    Tools, does not build this project. The code is C++ modules
    throughout and starts from `import std`, and Apple Clang does not,
    as of this writing, ship the standard library's module. Use
    Homebrew's LLVM, as below. Building with Apple Clang has not been
    tried beyond that.

## Install what you need

The commands below put everything in one folder outside the checkout,
named by the variable `DEPS`. You can pick any folder:

```sh
export DEPS="$HOME/beamer-builder-deps"
mkdir -p "$DEPS"
```

Run them from the top of your checkout.

### macOS

1. Install Clang, Ninja and OpenSSL with Homebrew, and check that
   Homebrew's Clang is version 23:

    ```sh
    brew install llvm ninja openssl@3
    export LLVM="$(brew --prefix llvm)"
    export OPENSSL="$(brew --prefix openssl@3)"
    export SDK="$(xcrun --show-sdk-path)"
    "$LLVM/bin/clang++" --version
    ```

2. Install CMake 4.4 or newer, from
   [cmake.org](https://cmake.org/download/) or Kitware's releases on
   GitHub.
3. Unpack PDFium for your Mac, using `pdfium-mac-arm64.tgz` on Apple
   silicon or `pdfium-mac-x64.tgz` on an Intel Mac. CI checks each archive against
   the SHA-256 pinned in `ci.yml` (`PDFIUM_SHA256_MAC_ARM64`,
   `PDFIUM_SHA256_MAC_X64`).

    ```sh
    curl -fsSLo pdfium.tgz "https://github.com/bblanchon/pdfium-binaries/releases/download/chromium%2F8165/pdfium-mac-arm64.tgz"
    shasum -a 256 pdfium.tgz
    mkdir -p "$DEPS/pdfium" && tar -xzf pdfium.tgz -C "$DEPS/pdfium"
    ```

4. Install Qt. The script downloads Qt's own macOS build of 6.12.1 (one
   build for arm64 and x86_64), checks each archive against the SHA-256
   pinned in it, and unpacks it into the prefix:

    ```sh
    cmake -DPREFIX="$DEPS/qt" -DPLATFORM=mac -P cmake/install-qt.cmake
    ```

5. Build Capy, Corosio and Glaze with the same Clang and libc++. `CLONE`
   clones them into a folder at the tested commits; `BUILD_TYPE` should
   be the build type you will configure the project with:

    ```sh
    link="-L$LLVM/lib/c++ -L$LLVM/lib/unwind -lunwind"
    cmake -DCLONE="$DEPS/src" -DPREFIX="$DEPS/install" -DBUILD_TYPE=Debug \
      "-DCMAKE_ARGS=-DCMAKE_C_COMPILER=$LLVM/bin/clang;-DCMAKE_CXX_COMPILER=$LLVM/bin/clang++;-DCMAKE_OSX_SYSROOT=$SDK;-DCMAKE_CXX_FLAGS=-stdlib=libc++ -nostdinc++ -I$LLVM/include/c++/v1;-DCMAKE_EXE_LINKER_FLAGS=$link;-DCMAKE_SHARED_LINKER_FLAGS=$link;-DCMAKE_CXX_STDLIB_MODULES_JSON=$LLVM/lib/c++/libc++.modules.json;-DOPENSSL_ROOT_DIR=$OPENSSL" \
      -P cmake/build-dependencies.cmake
    ```

6. For the tests that build decks, install TeX with Beamer. The tests
   look for `pdflatex` on your `PATH` and in `/Library/TeX/texbin`, where
   MacTeX puts it. CI uses TinyTeX.

### Linux with GCC 16 (with the window)

CI builds this way in the `gcc:16.2.0` container image (Debian, GCC
16.2.0), on x86_64 and on 64-bit ARM.

1. Install GCC 16, Ninja and OpenSSL's headers, the OpenGL headers that
   Qt's Gui package requires, and the libraries Qt's offscreen platform
   loads (the window's tests use it). In CI's Debian image, the command
   is:

    ```sh
    apt-get install --no-install-recommends \
      ninja-build libssl-dev ca-certificates curl xz-utils \
      libgl1 libegl1 libopengl0 libxkbcommon0 libfontconfig1 \
      libfreetype6 libdbus-1-3 libglib2.0-0t64 fonts-dejavu-core \
      libgl-dev libglx-dev libopengl-dev libegl-dev
    ```

    CI also installs `dpkg-dev`, `file` and `rpm`, which `cpack` needs to
    make the `.deb` and `.rpm`.

2. Install CMake 4.4 or newer.
3. Unpack PDFium, using `pdfium-linux-x64.tgz`, or
   `pdfium-linux-arm64.tgz` on 64-bit ARM. CI checks it against `PDFIUM_SHA256_LINUX` or
   `PDFIUM_SHA256_LINUX_ARM64` in `ci.yml`.

    ```sh
    curl -fsSLo pdfium.tgz "https://github.com/bblanchon/pdfium-binaries/releases/download/chromium%2F8165/pdfium-linux-x64.tgz"
    sha256sum pdfium.tgz
    mkdir -p "$DEPS/pdfium" && tar -xzf pdfium.tgz -C "$DEPS/pdfium"
    ```

4. Install Qt's own Linux build of 6.12.1. The script picks `linux` or
   `linux-arm64` to match the machine, and it also unpacks the ICU 73
   that Qt Core needs:

    ```sh
    cmake -DPREFIX="$DEPS/qt" -P cmake/install-qt.cmake
    ```

5. Build Capy, Corosio and Glaze with GCC:

    ```sh
    cmake -DCLONE="$DEPS/src" -DPREFIX="$DEPS/install" -DBUILD_TYPE=Release \
      "-DCMAKE_ARGS=-DCMAKE_CXX_COMPILER=g++" \
      -P cmake/build-dependencies.cmake
    ```

6. For the tests that build decks, install TeX with Beamer. CI installs
   `texlive-latex-recommended`, `texlive-pictures`, `texlive-xetex`,
   `texlive-luatex`, `texlive-fonts-recommended`, the Chinese, Cyrillic,
   other and Japanese language packages, `cm-super` and `ghostscript`.

### Linux with Clang 23 and libc++ (no window)

1. Install Clang 23 and libc++ from [apt.llvm.org](https://apt.llvm.org),
   with Ninja and OpenSSL's headers. CI installs `clang-23`,
   `clang-tidy-23`, `libc++-23-dev`, `libc++abi-23-dev`,
   `libclang-rt-23-dev` (the sanitizers' runtimes), `ninja-build` and
   `libssl-dev` on Ubuntu 24.04.
2. Install CMake 4.4 or newer, and unpack PDFium as above.
3. Build Capy, Corosio and Glaze with Clang and libc++:

    ```sh
    cmake -DCLONE="$DEPS/src" -DPREFIX="$DEPS/install-clang" -DBUILD_TYPE=Debug \
      "-DCMAKE_ARGS=-DCMAKE_CXX_COMPILER=clang++-23;-DCMAKE_CXX_FLAGS=-stdlib=libc++" \
      -P cmake/build-dependencies.cmake
    ```

    The prefix is `install-clang`, not `install`, so that it does not
    replace a GCC build's: libraries built with libc++ and with
    libstdc++ cannot be mixed.

!!! note "One prefix for each kind of build"
    A sanitizer build of the app should find Capy and Corosio built with
    the same sanitizers, so that they are instrumented too. To build
    them that way, pass `-DSANITIZE=` and `-DHARDEN=` to
    `build-dependencies.cmake` with the values you pass as
    `DECK_SANITIZE` and `DECK_HARDEN` to the project, and give them a
    `PREFIX` of their own. The script records what it built in
    `<PREFIX>/deck-dependencies.cmake`, and the project's configure warns
    when the commits, the sanitizers or the build type differ from its own.

## Configure

### From the command line

These are the commands CI runs, with your folders in place of CI's. On
macOS:

```sh
link="-L$LLVM/lib/c++ -L$LLVM/lib/unwind -lunwind"
cmake -G Ninja -B build/dev \
  -DCMAKE_BUILD_TYPE=Debug \
  "-DCMAKE_C_COMPILER=$LLVM/bin/clang" \
  "-DCMAKE_CXX_COMPILER=$LLVM/bin/clang++" \
  "-DCMAKE_OSX_SYSROOT=$SDK" \
  "-DCMAKE_CXX_FLAGS=-stdlib=libc++ -nostdinc++ -I$LLVM/include/c++/v1" \
  "-DCMAKE_EXE_LINKER_FLAGS=$link" \
  "-DCMAKE_SHARED_LINKER_FLAGS=$link" \
  "-DCMAKE_MODULE_LINKER_FLAGS=$link" \
  "-DCMAKE_BUILD_RPATH=$LLVM/lib/c++;$LLVM/lib/unwind" \
  "-DCMAKE_CXX_STDLIB_MODULES_JSON=$LLVM/lib/c++/libc++.modules.json" \
  "-DCMAKE_PREFIX_PATH=$DEPS/install;$DEPS/qt" \
  "-DOPENSSL_ROOT_DIR=$OPENSSL" \
  "-DPDFium_DIR=$DEPS/pdfium" \
  -DDECK_WERROR=ON
```

`CMAKE_CXX_STDLIB_MODULES_JSON` tells CMake where Homebrew's libc++ keeps
its `std` module, which it does not find on its own. `CMAKE_BUILD_RPATH`
lets the programs in the build folder load Homebrew's libc++.

On Linux with GCC 16:

```sh
cmake -G Ninja -B build/gcc \
  "-DCMAKE_PREFIX_PATH=$DEPS/install;$DEPS/qt" \
  "-DPDFium_DIR=$DEPS/pdfium" \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_CXX_COMPILER=g++ \
  -DDECK_WERROR=ON
```

On Linux with Clang 23 and libc++:

```sh
cmake -G Ninja -B build/clang \
  "-DCMAKE_PREFIX_PATH=$DEPS/install-clang" \
  "-DPDFium_DIR=$DEPS/pdfium" \
  -DCMAKE_BUILD_TYPE=Debug \
  -DCMAKE_CXX_COMPILER=clang++-23 \
  -DCMAKE_CXX_FLAGS=-stdlib=libc++ \
  -DDECK_WERROR=ON
```

### With a preset

`CMakePresets.json` has presets for each system, and
`cmake --list-presets` shows the ones for yours:

| System | Presets | Compiler |
|---|---|---|
| macOS, Apple silicon or Intel | `mac-debug`, `mac-release`, `mac-asan`, `mac-tsan`, `mac-coverage`, `mac-fuzz` | Homebrew's Clang and libc++ |
| Linux, with the window | `linux-gcc-debug`, `linux-gcc-release` | `g++` |
| Linux, without the window | `linux-clang-debug`, `linux-clang-asan`, `linux-clang-tsan` | `clang++-23` with libc++ |
| Windows | `msvc-debug`, `msvc-release`, `msvc-asan` | See [Building on Windows](building-windows.md#configure) |

The macOS presets find Homebrew's LLVM with
`cmake/toolchains/homebrew-llvm.cmake`, in `/opt/homebrew` on Apple
silicon or `/usr/local` on an Intel Mac, so the same presets work on
either. The compiler and its flags are the same on both; only the PDFium
archive you unpack differs.

The presets find the dependencies through the environment variable
`BEAMER_BUILDER_DEPS`, which names the folder you installed them into
(`DEPS` in [Install what you need](#install-what-you-need)). Each preset
looks for Capy, Corosio and Glaze in the prefix built to match it:

| Folder | What it holds | Presets |
|---|---|---|
| `qt` | Qt | the macOS and GCC presets |
| `pdfium` | PDFium | all |
| `install` | Capy, Corosio and Glaze, Debug | `mac-debug`, `mac-coverage`, `linux-gcc-debug` |
| `install-release` | the same, Release | `mac-release`, `linux-gcc-release` |
| `install-asan` | built with `-DSANITIZE="address;undefined" -DHARDEN=debug` | `mac-asan`, `mac-fuzz` |
| `install-tsan` | built with `-DSANITIZE=thread` | `mac-tsan` |
| `install-clang`, `install-clang-asan`, `install-clang-tsan` | built with Clang and libc++, Debug, with the same sanitizers | `linux-clang-debug`, `linux-clang-asan`, `linux-clang-tsan` |

You need only the prefixes for the presets you use. To configure, build
and run the tests, here with `mac-debug`:

```sh
export BEAMER_BUILDER_DEPS="$DEPS"
cmake --preset mac-debug
cmake --build --preset mac-debug
ctest --preset mac-debug -E '^app\.'
```

Each preset builds in `build/<preset name>`.

#### Presets of your own

If your folders are laid out differently, or your Clang has another name
(Fedora's is `clang++`), put presets of your own in a
`CMakeUserPresets.json` beside `CMakePresets.json`. Git ignores that
file, because it differs from machine to machine. A preset of your own
can inherit one of the presets above and change what differs:

```json
{
  "version": 6,
  "configurePresets": [
    {
      "name": "dev",
      "inherits": "mac-debug",
      "cacheVariables": {
        "CMAKE_PREFIX_PATH": "/Users/you/capy-corosio;/Users/you/glaze;/Users/you/qt",
        "PDFium_DIR": "/Users/you/pdfium",
        "OPENSSL_ROOT_DIR": "/usr/local/opt/openssl@3.5"
      }
    }
  ],
  "buildPresets": [
    { "name": "dev", "configurePreset": "dev" }
  ]
}
```

It can also start from these hidden presets, which set no compiler:

| Preset | What it sets |
|---|---|
| `base` | The Ninja generator, a build folder `build/<preset name>`, a Debug build |
| `asan-mixin` | `DECK_SANITIZE=address;undefined`, `DECK_HARDEN=debug` |
| `tsan-mixin` | `DECK_SANITIZE=thread` |
| `coverage-mixin` | `DECK_COVERAGE=ON` |
| `fuzz-mixin` | `asan-mixin`, and `DECK_FUZZ=ON` |

### The project's options

| Option | Default | What it does |
|---|---|---|
| `DECK_WERROR` | `OFF` | Warnings in our own code become errors. Every CI job sets it. |
| `DECK_SANITIZE` | empty | The sanitizers to build with: any of `address`, `undefined`, `thread`, `leak`. |
| `DECK_HARDEN` | `fast` | The level of the standard library's own checks: `none`, `fast`, `extensive` or `debug`. |
| `DECK_HARDEN_CODE` | `ON` | Adds the stack protector, `_FORTIFY_SOURCE` and related flags. It stays off under the sanitizers and the fuzzer. |
| `DECK_COVERAGE` | `OFF` | Turns on Clang's source-based coverage, and adds the target `deck_coverage`. |
| `DECK_FUZZ` | `OFF` | Builds the fuzz targets as libFuzzer programs (Clang only). |
| `DECK_CLANG_TIDY` | empty | A clang-tidy program to run on each of our files as it compiles. |
| `DECK_CLAZY` | empty | The `clazy-standalone` program that the target `clazy` runs. |
| `DECK_BUILD_TESTS` | `ON` | Builds the tests and the fuzz targets. |
| `CMAKE_OSX_DEPLOYMENT_TARGET` | `15.0` | macOS: the oldest version the app runs on. |
| `DECK_CODESIGN_IDENTITY` | `-` | macOS: the identity the installed app is signed with; `-` signs it ad hoc. |

### When configure leaves something out

The configure step says what it could not find, and carries on without
it:

- *Qt 6 not found: the window is not built*: add Qt's prefix to
  `CMAKE_PREFIX_PATH`.
- *Qt 6 was built with another C++ library: the window is not built*:
  your compiler's C++ library is not Qt's. See
  [Choose a compiler](#choose-a-compiler).
- *Qt's LinguistTools not found: the app is built in English only*: the
  Qt prefix has no `qttools`.
- *Beamer not found: the needs-tex tests are not registered*, and
  *pdflatex or Beamer not found: the build tests are not registered*:
  no TeX was found. The window's tests need it too.
- If configure warns that Capy and Corosio were built from other
  commits, with other sanitizers, or as another build type, build them
  again with `build-dependencies.cmake` to match.

## Build

The commands from here on use `build/dev`, the folder of the macOS
example; for the Linux examples, use `build/gcc` or `build/clang` in its
place, and with a preset, `build/<preset name>`.

```sh
cmake --build build/dev
```

Everything built goes in `build/dev/bin`: `beambu`, the app (`Beamer
Builder.app` on macOS, `beamer-builder` on Linux), the test programs, and
the tools the build runs to make the translations.

## Run

On macOS:

```sh
open "build/dev/bin/Beamer Builder.app"
```

On Linux:

```sh
build/gcc/bin/beamer-builder
```

`beambu`, the app on the command line, is in the same folder:

```sh
build/dev/bin/beambu version
```

When you run the app from its build folder, it reads its templates and
the third-party license texts from the source tree.

## Install

```sh
cmake --install build/dev --prefix <folder>
```

Qt's deploy tool copies in Qt, its plugins, PDFium and the C++ runtime,
so that the installed copy runs on its own.

- **macOS:** The install puts `Beamer Builder.app` in `<folder>`, with
  `beambu` inside it in `Contents/MacOS`. It checks that nothing in the bundle
  needs a newer macOS than `CMAKE_OSX_DEPLOYMENT_TARGET`
  (`cmake/check-mac-minimum.cmake`), then signs it with the hardened
  runtime (`cmake/sign-mac.cmake`), ad hoc unless
  `DECK_CODESIGN_IDENTITY` names an identity.
- **Linux:** The install puts everything under the one folder.
  `beamer-builder` and `beambu` go in `bin`, and find PDFium, Qt and the
  other libraries Qt's deploy tool copies in through their rpath,
  `../lib`. The templates, license texts, man pages, icons and menu entry
  go under `share`. The packages install it under `/opt/beamer-builder`.

To check an installed copy, run the `install` tests: they install into a
scratch folder and run `beamer-builder --check` there.

```sh
ctest --test-dir build/dev -L install --output-on-failure
```

Running `cpack` in the build folder makes the packages: a disk image on
macOS, and a `.deb` and an `.rpm` on Linux.

## Build for another Mac

### Building for an older macOS

Beamer Builder supports macOS 15 and later. You can build it for an older
macOS, but that build is not tested or supported, and everything in the
app has to be built for that version. The install checks this and stops
if anything needs a newer macOS than the one you set.

1. Configure with `-DCMAKE_OSX_DEPLOYMENT_TARGET=<version>`, and build
   Capy and Corosio (`cmake/build-dependencies.cmake`) with the same
   setting.
2. Qt's own macOS build of Qt 6.12 needs macOS 14.4. For anything older,
   build Qt from source with the same deployment target.
3. Homebrew builds the C++ runtime (libc++, libc++abi, libunwind) and
   OpenSSL for the macOS it runs on, so build them yourself: for example,
   LLVM's runtimes from its source (`llvm-project/runtimes`, with
   `LLVM_ENABLE_RUNTIMES="libcxx;libcxxabi;libunwind"`), and OpenSSL with
   `-mmacosx-version-min=<version>`. Then point the build at them.
4. Run `cmake --install`. It names anything still built for a newer
   macOS.

### Building for Apple silicon on an Intel Mac

CI builds the Apple silicon app on Apple silicon. You can also build it on
an Intel Mac, but you cannot run it there, so test it on an Apple silicon
Mac. Beyond CI's steps, you need:

- Apple silicon copies of everything the app carries: Qt's own macOS
  build (it holds both architectures), PDFium's `mac-arm64` build,
  OpenSSL and LLVM's runtimes (libc++, libc++abi, libunwind) built from
  source with `-arch arm64`, and Capy and Corosio built with them
  (`CMAKE_OSX_ARCHITECTURES=arm64`).
- `-arch arm64` in `CMAKE_CXX_FLAGS` as well as in
  `CMAKE_OSX_ARCHITECTURES`. CMake's own target for `import std` uses only
  the flags, so without it that target is built for x86_64.
- `CMAKE_INSTALL_RPATH` set to the runtimes' `lib` folder. LLVM's own
  build of the runtimes names them by `@rpath`, and Qt's deploy tool
  follows `@rpath` only through the install rpath. Without it, the
  runtimes are silently left out of the app.
- Intel copies of the two programs the build runs to make the
  translations, `pseudo-ts` and `translation-check`, in place of the Apple
  silicon ones, which cannot run on an Intel Mac.

The disk image is named for the architecture it was built for.

## Where to go next

- [Architecture](architecture.md): find your way around the code.
- [Testing](testing.md): run the tests.

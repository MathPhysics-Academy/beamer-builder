# Installing

Beamer Builder comes as:

- a disk image (`.dmg`) for macOS;
- an installer (`.exe`) for Windows;
- a `.deb` or `.rpm` package for Linux.

Each file contains the app and also `beambu`, Beamer Builder's
command-line tool. This page covers installing from these files; to build Beamer
Builder from its source instead, see
[Building from source](../develop/building.md) (macOS and Linux) or
[Building on Windows](../develop/building-windows.md).

Download the file for your computer from the
[releases page](https://github.com/MathPhysics-Academy/beamer-builder/releases).

| Your computer | The file to download |
|---|---|
| Mac with Apple silicon, macOS 15 or later | `beamer-builder-0.1.0-macOS-arm64.dmg` |
| Mac with an Intel processor, macOS 15 or later | `beamer-builder-0.1.0-macOS-x86_64.dmg` |
| Windows 11, 64-bit (x64) | `beamer-builder-0.1.0-Windows-x64.exe` |
| Debian or Ubuntu | `beamer-builder_0.1.0_amd64.deb`, or `beamer-builder_0.1.0_arm64.deb` on 64-bit ARM |
| Fedora | `beamer-builder-0.1.0-1.x86_64.rpm`, or `beamer-builder-0.1.0-1.aarch64.rpm` on 64-bit ARM |

Beamer Builder builds your slides with TeX. If you have no TeX yet,
install Beamer Builder anyway: it can download a TeX for you (see
[TeX](tex.md)).

## Install on macOS

You need macOS 15 or later. To see which kind of Mac you have, choose
Apple menu ▸ About This Mac. On an Apple silicon Mac it names an Apple
chip (such as M1 or M2); on an Intel Mac it names an Intel processor.

1. Open the `.dmg` file you downloaded.
2. In the window that opens, drag Beamer Builder onto the Applications
   folder beside it.
3. Eject the disk image.
4. Open Beamer Builder from your Applications folder.

### Run beambu in a terminal

`beambu` is inside the app. To run it by name in a terminal, install the
command:

1. Open Beamer Builder.
2. Choose Beamer Builder ▸ Install the beambu Command.

This puts a link to it at `/usr/local/bin/beambu`, and the status bar
says that a terminal now runs beambu. Open a new terminal window
and run `beambu --version` to try it.

- If you do not have permission to change `/usr/local/bin`, the app asks
  macOS for an administrator's password to make the link.
- If you move the app later, choose the item again: it replaces the link
  it made before.
- If `/usr/local/bin/beambu` is already something else, the app leaves it
  unchanged and tells you.

## Install on Windows

You need Windows 11 on a 64-bit (x64) computer. Beamer Builder has not
been tried on Windows 10.

1. Open `beamer-builder-0.1.0-Windows-x64.exe`.
2. The installer is not signed, so on its first start Windows SmartScreen
   warns that it protected your PC. Choose More info ▸ Run anyway.
   If Windows' Smart App Control is on, it may block the unsigned
   installer with no Run anyway; see Microsoft's
   [Smart App Control FAQ](https://support.microsoft.com/en-us/windows/security/threat-malware-protection/smart-app-control-frequently-asked-questions).
3. Go through the installer's pages, in this order:
    1. Welcome.
    2. The PATH and the desktop icon (below).
    3. The folder to install into: `C:\Program Files\Beamer Builder`
       unless you choose another.
    4. The Start menu folder: Beamer Builder unless you choose another.
    5. The install itself.
    6. Finish, with a box to start Beamer Builder.

If an earlier copy of Beamer Builder is installed, the installer asks
"Do you want to uninstall the old version before installing the new
one?" Yes removes the earlier copy and then installs the new one; No
installs over it; Cancel stops the installer. Your settings and the TeX
the app downloaded are kept either way.

### Choose the PATH and the desktop icon

One page of the installer asks two things.

The first is whether to add beambu to the PATH, so that any terminal runs
`beambu` by name:

- Do not add beambu to the PATH (the default)
- Add beambu to the PATH for all users
- Add beambu to the PATH for the current user

The current user is the account that approved the install. If you
approved it with another account's administrator password, that is the
administrator's account, not yours: choose all users, or add the folder
yourself (below).

The second is a box labeled Create a Beamer Builder icon on the desktop.
Tick it to put a shortcut to the app on the desktop.

After the install, open a new terminal and run `beambu --version` to try
it.

!!! warning "Known problems with the PATH"
    - **Installing over an earlier copy.** If you answer Yes to
      uninstalling the earlier copy and choose to add beambu to the
      PATH, the PATH is left without it. Run the installer a second
      time with the same choice, starting it from File Explorer or from a
      terminal opened after the first run, and it adds beambu to the
      PATH.
    - **A long PATH.** If the system PATH and your own together are
      longer than 1024 characters, the installer cannot change it, and
      says "PATH too long installer unable to modify PATH". Add the
      installed `bin` folder
      (`C:\Program Files\Beamer Builder\bin` unless you chose another
      folder) to
      your PATH yourself, in Windows' environment variable settings, or
      run `beambu` by its full path.

### Add beambu to the PATH yourself

If you chose not to add it, or the entry is gone:

1. In Windows' Settings, search for "environment variables" and choose
   Edit environment variables for your account.
2. Select Path, then Edit.
3. Choose New, and enter `C:\Program Files\Beamer Builder\bin` (or the
   `bin` folder of the folder you installed into).
4. Choose OK, and open a new terminal.

### What the installer puts where

| Where | What |
|---|---|
| `C:\Program Files\Beamer Builder\bin` | `beamer-builder.exe`, `beambu.exe`, and the libraries they load |
| `C:\Program Files\Beamer Builder\plugins` | Parts of Qt the app loads |
| `C:\Program Files\Beamer Builder\translations` | Qt's own words in other languages |
| `C:\Program Files\Beamer Builder\share\beamer-builder` | The themes' templates and the license texts |
| `C:\Program Files\Beamer Builder\Uninstall.exe` | The uninstaller |
| The Start menu's Beamer Builder folder | Beamer Builder, Uninstall |
| The desktop, if you ticked the box | Beamer Builder |

The Start menu entries and the desktop icon are made for all users.

### Uninstall

In Windows' Settings, choose Apps ▸ Installed apps ▸ Beamer Builder ▸
Uninstall, or choose Uninstall in the Start menu's Beamer Builder folder.

The uninstaller removes what the installer put there. It leaves behind
the folders the app made for itself:

- `%APPDATA%\beamer-builder`: your settings, and the app's data, which
  includes the TeX it downloaded. If you moved the data in Settings, it
  is in the folder you chose, and this one holds a file,
  `data-folder.txt`, that says where.
- `%LOCALAPPDATA%\beamer-builder\cache`: files the app can make again.

Delete them to remove everything.

## Install on Linux

The packages need glibc 2.41 or newer: Debian 13, Ubuntu 25.10 and
26.04, and Fedora 42 and later. Older systems, Ubuntu 24.04 among them,
cannot run them. To see your glibc version, run `ldd --version`.

On Debian or Ubuntu:

```sh
sudo apt install ./beamer-builder_0.1.0_amd64.deb
```

On Fedora:

```sh
sudo dnf install ./beamer-builder-0.1.0-1.x86_64.rpm
```

On 64-bit ARM, use the `arm64` or `aarch64` file instead.

The package puts everything under `/opt/beamer-builder`, and then:

- links `beamer-builder` and `beambu` into `/usr/bin`, so a terminal runs
  both by name;
- adds Beamer Builder to the desktop's menu of applications;
- links both manual pages, so that `man beamer-builder` and `man beambu`
  work.

To remove it, run `sudo apt remove beamer-builder` or
`sudo dnf remove beamer-builder`. The links go with it.

## Check an install

Beamer Builder can check its installed copy without opening a window. It
prints one line for each check; each line begins with the word `ok` or
`FAILED`. It checks that:

- the templates and license texts are where they should be;
- the icon and the languages load;
- a PDF page can be drawn;
- a deck of one frame builds with the TeX it finds (skipped when there is
  no TeX);
- `beambu` runs beside it and finds the same templates;
- every library it loads comes from the app or from the system.

It exits with status 0 when every check passes, and 1 when one fails.
Run it in a terminal.

On macOS:

```sh
"/Applications/Beamer Builder.app/Contents/MacOS/Beamer Builder" --check
```

On Linux:

```sh
beamer-builder --check
```

On Windows, in Command Prompt:

```bat
"C:\Program Files\Beamer Builder\bin\beamer-builder.exe" --check | more
```

The Windows app is a window program, so it prints nothing in a terminal
unless its output goes to a file or a pipe, as `| more` does here.

## Check the download

Each Linux and Windows file in a release has a signature beside it: the
file's name with `.asc` added. It is made with the project's key, which
is `packaging/signing-key.asc` in the repository and on the release
page. Its fingerprint is `997C2E4DD0D832278AD84D0697ED786B70287A04`.
The macOS disk images are signed and notarized through Apple instead,
and macOS checks them when they open.

1. Import the key with `gpg --import signing-key.asc`, and compare its
   fingerprint with the one above.
2. In the folder that holds your download and its `.asc` file, run
   `gpg --verify` on the two, for example:

    ```sh
    gpg --verify beamer-builder_0.1.0_amd64.deb.asc beamer-builder_0.1.0_amd64.deb
    ```

    `Good signature` with that fingerprint means the file is the one
    released. gpg also warns that the key is not certified, which is
    expected for a key you have only just imported.

## Where to go next

- [TeX](tex.md): the TeX Beamer Builder needs, and how to get one.
- [Getting started](getting-started.md): open or make your first deck.
- [beambu](../beambu/index.md): Beamer Builder on the command line.
- [Starting from a terminal](command-line.md): the app's own options.

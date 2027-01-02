# Kmessaging: building, packages, internals

**English** | [Polski](building.pl.md) · [README](../README.md)

## Building by hand

Go (for the bridge, `bridged/`), TDLib (AUR `telegram-tdlib`, or built from source
as in `docker/build-tdlib.sh`) and the KDE/Qt libraries:

```fish
sudo pacman -S --needed qt6-base qt6-declarative qt6-webengine qt6-multimedia qt6-multimedia-ffmpeg qt6-lottie \
    kirigami kiconthemes knotifications kstatusnotifieritem kwindowsystem kdbusaddons prison \
    qqc2-desktop-style sonnet protobuf ffmpeg qt6-tools cmake extra-cmake-modules ninja gperf
paru -S telegram-tdlib
bridged/build-lib.sh build/bin/libkmbridge.so
```

```fish
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo -DCMAKE_INSTALL_PREFIX=/usr
cmake --build build
./build/bin/kmessaging
```

With TDLib somewhere else: `-DTd_DIR=<prefix>/lib/cmake/Td`; to link it
statically as the release packages do, add `-DKMESSAGING_TDLIB_STATIC=ON`.

Session (on by default) needs `libsodium libvips libheif gnutls nettle
libngtcp2 libevent zstd` and fetches libsession-util at configure time; give a
copy fetched before with `-DKMESSAGING_LIBSESSION_SOURCE=<dir>` (from
`packaging/libsession.sh <dir>`), or leave Session out with
`-DKMESSAGING_SESSION=OFF`.

Without installing, everything works except notifications (KNotification needs
the installed `kmessaging.notifyrc`) and the application icon.

## Telegram app key

Telegram needs an app key: an `api_id` and `api_hash` from
[my.telegram.org](https://my.telegram.org/apps). With a key built in, login is
just the QR code. To build it in, put it in `telegram-api.conf` in the source
tree (ignored by git, readable by the build: `chmod 644`):

```
api_id=1234567
api_hash=0123456789abcdef0123456789abcdef
```

`./build-local.sh` then builds it into every package. `-DKMESSAGING_TG_API_ID=…
-DKMESSAGING_TG_API_HASH=…` or the same variables in the environment work too.
A build without a key asks for one on the Telegram login page (kept in the
settings). A key built in can be read out of the binary, as with every other
Telegram client.

## Arch Linux package

One package holds everything: the bridge, TDLib and this frontend.

```fish
cd packaging/arch
makepkg -siC
```

TDLib takes long to compile. With `KMESSAGING_TDLIB_CACHE=~/.cache/kmessaging-tdlib
makepkg -siC` it is built once and then taken from that folder until
`_tdcommit` changes. `./build-local.sh` does the same in `build-dist/cache/tdlib`.

The build needs network access (Go modules).

## Release packages

`./build-local.sh` builds every format into `dist/` (each with a `.sha256`),
`./release.sh v<version>` uploads them as a GitHub release, once all of them are there and their sums match:

| file | for | built with |
|---|---|---|
| `kmessaging_<version>_amd64.deb` | Ubuntu 26.04 LTS and newer | Docker, Ubuntu 26.04 (Qt 6.10, KF 6.24, glibc 2.43) |
| `Kmessaging-<version>-x86_64.AppImage` | other distributions with glibc ≥ 2.43 | Docker, Ubuntu 26.04; Qt, KF and QML inside |
| `kmessaging-<version>-1-x86_64.pkg.tar.zst` | Arch, CachyOS | `packaging/arch/PKGBUILD`: natively from system packages on Arch/CachyOS, elsewhere Docker `archlinux:latest` |
| `Kmessaging-<version>-windows-x64-setup.exe`, `….zip` | Windows 10/11 x64 | Docker, MinGW and MSYS2 (the image is a few GB and takes about an hour, once) |

```fish
./build-local.sh                 # everything (Docker, or DOCKER=podman)
./build-local.sh deb appimage    # a selection: deb, appimage, arch, windows
./build-local.sh arch            # on Arch/CachyOS without Docker, incremental; ARCH_DOCKER=1 forces the container
./build-local.sh arch-v3         # the same, as …-x86_64_v3.pkg.tar.zst for CachyOS v3 repositories (native only)
git push origin main v0.7.0
./release.sh v0.7.0              # needs gh (gh auth login); notes from docs/release-notes/v0.7.0.md
./release.sh v0.7.0 --niepelne   # without the packages missing from dist/
```

The native Arch package is built for `x86-64-v3` (Intel from Haswell, 4th generation, and
every AMD Zen) whatever `makepkg.conf` says: its `-march` is the builder's own CPU on
CachyOS (znver4/znver5, x86-64-v4 with AVX-512), and a package built that way would not start
on most other machines. The binary is marked as needing v3, and the build stops if anything
in it needs more. The Docker build keeps Arch's generic `x86-64`. `KMESSAGING_NATIVE_FLAGS=1`
keeps the system flags. Missing dependencies are printed as a `pacman` command; the script
installs nothing itself.

Every package also contains the bridge to WhatsApp, Messenger, Instagram and Signal, a library the
app loads: `/usr/lib/<app>/libkmbridge.so`, on Windows `<app>-bridge.dll` beside the program. Until
0.9 it was a daemon of its own (`kmessaging-bridged`); the app stops one that still runs from before.

## Updates

The installed Windows version and the AppImage update themselves from the GitHub releases,
on by default; Settings → Updates turns it off. Stable versions always come; development ones
(pre-releases, the `Kmessaging-dev-…` files) only with “Update to development versions too”
(on by default in the dev app). The newest one is installed; when it is of the other flavour
the app goes over to it (dev → stable, or back): the accounts go with it (that flavour's
earlier ones are kept aside as `….before-<date>`), the settings are shared, and the previous
install is removed. A new version downloads in the background and goes in when the app quits, or at once
with “Restart and update”. The .deb and Arch packages wait for a click and the
administrator's password.

- **Windows**: the installer asks for administrator rights and installs into Program Files
  (moving 0.6's per-user install) with the `kmessaging-update` (`kmessaging-dev-update`)
  service, started on demand like browsers' update services. It runs as SYSTEM, so an update
  asks for no UAC; it checks the signature and the version itself before running the
  installer silently (`/S /UPDATE`). Log: `update-service.log` in the install folder.
- **Windows, portable**: the zip is unpacked into the app's folder (which must be writable) and
  its files change places with the old ones as the app quits; those are deleted at the next
  start. If one can't be replaced, all the old ones stay. Portable copies up to 0.7.1 have to
  be replaced by hand once.
- **AppImage**: the new file is downloaded beside the old one and replaces it (the folder
  must be writable).
- **.deb and Arch**: the package is downloaded to the app's own cache folder. “Install…” runs
  `/usr/lib/<app>/package-update` through `pkexec`, which asks for the password each time
  (`share/polkit-1/actions/io.github.damiankantorski.<app>.policy`). The helper copies the
  package where only root writes, checks the name, the version and the signature of that copy
  itself, and hands it to `apt-get install` or `pacman -U`. Then the app restarts itself. Stable and dev packages install side by side, so each follows
  its own kind only. The first version that can do this (0.8.0) has to be installed by hand.
- **Android**: the package is downloaded to the app's own folder (by itself only over Wi-Fi), and
  “Install…” gives it to the system, which takes it only with the same signature and asks the first
  time. Stable and dev install side by side, so each follows its own kind only. Google Play does not
  let apps update themselves: a package for it would have to go without this and without
  `REQUEST_INSTALL_PACKAGES`.

Every update file has an Ed25519 signature (`<file>.sig`; for the Arch package `<file>.ed25519`, as pacman takes a `.sig` for a PGP one), checked with the public key built
into the app; nothing without a good one is installed. Once:

```fish
./packaging/update-key.sh        # private key in ~/.config/kmessaging/update-ed25519.pem (back it up!),
git add packaging/update-pubkey.txt   # the public one in the repository, built in
```

The Android package has Android's own signature too, always by the same key. Once:

```fish
./packaging/android-key.sh       # the key in ~/.config/kmessaging/android (back the whole folder up!),
git add packaging/android-cert.txt    # its certificate's digest in the repository
```

Without that key nobody gets an update any more: the app would have to be uninstalled and logged in
anew. `./build-local.sh android` builds the package and signs it (`android/sign.sh`). The `lineage`
file lets phones with packages from before 0.11 go over to this key without uninstalling.

From then on `./release.sh` signs the AppImage, the installer, the zip, the .deb, the Arch package and the Android one itself. An update needs a
higher version number, dev pre-releases included.

## Development version (branch `dev`)

The `dev` branch builds **kmessaging-dev**, which installs beside `kmessaging`:
its own program name, menu entry and icon (DEV badge), and its own bridge
accounts (data in `~/.local/share/kmessaging-dev-bridged`, so
WhatsApp, Messenger, Instagram and Signal are logged in separately). Telegram and Session
are separate too, in `~/.local/share/kmessaging-dev` (before 0.7.0 they were shared), so a
newer library in the dev version doesn't touch the stable one's databases. The two apps
share the settings, and don't run at once. Settings → Updates moves the accounts from one to the other.
`./build-local.sh` builds its Arch package; `./build-local.sh deb appimage`
builds `kmessaging-dev_<version>_amd64.deb` and
`Kmessaging-dev-<version>-x86_64.AppImage` in Docker (Ubuntu 26.04), as for the
stable ones. The flavour is the default of the `KMESSAGING_DEV` option in
`CMakeLists.txt` (ON on `dev`, OFF on `main`); `./build-local.sh` and the
`PKGBUILD` follow it.

## Tests

The C++ code that stands on its own (update signatures, link previews, albums,
video conversion, …) has tests in `tests/`, a project apart from the app's:
no TDLib, libsession or KDE needed.

```fish
cmake -S tests -B build/tests -G Ninja -DKMESSAGING_TESTS_SANITIZE=ON
cmake --build build/tests
ctest --test-dir build/tests --output-on-failure
(cd bridged && go test -race ./... && go test ./internal/api)
# the library as an app sees it, how it dies included
bridged/build-lib.sh /tmp/kmb/libkmbridge.so
cc -o /tmp/kmb/try bridged/test/library.c -Ibridged/cmd/libkmbridge
/tmp/kmb/try /tmp/kmb/libkmbridge.so /tmp/kmb/data
```

The networks' client code (`src/bridge`, `src/view`) is tested against a bridge
the test plays (`tests/support/`); that needs Protobuf 32 or newer, and is left
out with a warning where it is older (Ubuntu 26.04).

```fish
# lines and branches the tests go through (clang): build/coverage/html
tests/coverage.sh
# random input to what reads a stranger's data (libFuzzer), 60 s each
tests/fuzz/run.sh 60
cd bridged && go test ./internal/mx -run '^$' -fuzz FuzzContent -fuzztime 60s
```

GitHub runs all of it on every push to `main` and `dev` (`.github/workflows/tests.yml`).

## Translations

The strings in the code are in English; translations live in `translations/`
(Qt Linguist, `.ts`) and are compiled into the program. The language follows
the system settings. Available: English and Polish (`kmessaging_pl.ts`).

- refresh the `.ts` files after code changes:
  `cmake --build build --target update_translations`
- a new language: add `translations/kmessaging_<code>.ts` to `TS_FILES` in
  `CMakeLists.txt`, refresh as above and translate it in `linguist6`
- `kmessaging_en.ts` holds only the English plural forms

## Newer libraries and older versions

A newer TDLib or libsession changes the form of its database, and older ones can't read it
afterwards. The day of the newest library that had a database is kept beside it
(`tdlib-day`, `libsession-day`), and an older app does not open it. Before a change the
database is copied to `before-update/<day>` (kept for 30 days, the two newest); a change that
fails or is cut short is undone from the copy, and an older app (0.7.0 or later) offers to go
back to it. Settings → Storage → Database migration: whether to ask first (off by default). The day in the code moves with the
library's commit (`tools/update-protocols.sh`); a patch of ours that changes libsession's
schema needs a later day by hand.

The bridges' databases are copied only until the bridge connects: an old copy of WhatsApp's
encryption state must not come back later. A network whose database can't be opened stays off,
and the others work.

## Keys in the system wallet

Off by default, on Linux only: Settings → Storage → Protection keeps the keys of
Telegram's and Session's databases in KWallet or GNOME Keyring (the Secret Service).
Without the wallet the databases don't open; nothing is deleted then, and the app
asks to try again. Downloaded files and the data of WhatsApp, Messenger, Instagram and Signal
are not covered. Kmessaging 0.6.4 and older can't open these databases until the
option is turned off.

## Signal on the real network

`tests/signal-live.py` tries Signal through the bridge with two accounts of
[signal-cli](https://github.com/AsamK/signal-cli), without a phone: messages, replies, reactions,
edits, deleting, files, albums, receipts, a group. It needs two spare numbers, registered by you;
the script says how. Not for CI.

## Switches and tools

- `kmessaging --hidden`: start straight in the tray; Settings → Autostart sets this up with the desktop session
- `KMESSAGING_BRIDGE=/path/to/libkmbridge.so`: another bridge library (kmessaging-dev only)
- `go run ./cmd/kmessaging-bridged --data <folder> --socket <path> --debug` in `bridged/`: the bridge without the app, JSON lines on a socket
- Logs kept for problem reports, 2 MB each and as much before (`.1`): the app's in `~/.local/state/kmessaging/kmessaging.log`, the bridge's in its data folder, `daemon.log` (Windows: both under `%LOCALAPPDATA%`). A crash: `kmessaging.crash` beside the app's log, `.crash.last` once shown
- `packaging/report-key.sh`: once, the key pair Settings → About → "Report a problem" encrypts for (private: `~/.config/kmessaging/report-key.pem`, back it up; public: `packaging/report-cert.pem`, commit it). Without it a report can only be saved to a file
- `tools/open-report.sh report.txt`: opens a report somebody sent, by its number (from the server, `report-server/`) or the file, from GitHub or an e-mail (the address: `kAddress` in `src/bugreport.cpp`)
- `tools/report-viewer.py`: the same in a window, with the list of reports, search and the logs' errors (needs `pyside6`); `--menu` adds it to the desktop's menu
- `KMESSAGING_VIDEO_ENCODER=nvenc|qsv|vaapi|x264`: keeps only that hardware encoder for sending (software stays the fallback)
- `tools/memprofile.fish`: memory measurement (empty Kirigami vs kmessaging, pmap, heaptrack)
- `tools/update-protocols.sh`: what the pinned protocol libraries (the bridges with whatsmeow, TDLib, libsession) are at and what is newest; `bridges`, `tdlib`, `session` or `all` moves them
- `QT_LOGGING_RULES="kmessaging.*.debug=true;whatevr.*.debug=true"`: protocol and view logs

## Structure

| file | role |
| --- | --- |
| `src/bridge/` | the bridge's library (loaded, asked and told in JSON), each network as a service, its rows in the app's format; `olddaemon`: the daemon of 0.9 stopped |
| `src/crashwatch.*` | a crash written down by the dying process and shown by a second one (`qml/CrashWindow.qml`), which waits for that asleep |
| `src/telegram/` | Telegram through TDLib (`telegram_p.h`: what its files share) |
| `src/linked/` | chats of several networks linked in one: a service over the others (`linkedchats`), their messages in order without gaps (`merge`), the groups' file (`groups`). It keeps no messages: each network's own store has them |
| `src/session/` | Session through libsession-util's client: `session_account` (account, network), `session_callbacks` (libsession's changes), `session_rows` (rows), `session_views`, `session_methods` (one member per method, in a table), `session_media` (files, pictures), `session_jpeg` (HEIC as JPEG through libvips), `session_p.h` (shared, libsession's headers); `session_off.cpp` when built without it |
| `bridged/` | the bridge (Go, AGPL-3.0): mautrix bridgev2 connectors with a local Matrix side, as a library with four C functions (`cmd/libkmbridge/kmbridge.h`: bytes and a callback, so any front end can use it) |
| `src/workspace.*` | tabs, groups, focus, drafts (saved in `~/.config/kmessaging/workspace.conf`); QML only draws it |
| `src/settings.*` | settings (`~/.config/kmessaging/settings.conf`), font sizes, colour contrast, Ctrl+wheel |
| `src/emojimodel.*` | emoji: categories, search, suggestions, recently used |
| `src/outbox.*` | sending files: scaling photos, converting videos (`media.*`), the queue, progress |
| `src/media.*` | FFmpeg's libraries: probing, remuxing and transcoding (hardware encoders), WebM stickers to WebP, voice waveforms |
| `assets/` | chat backgrounds and emoji data (`emoji.json` from [emojibase](https://emojibase.dev), MIT, `assets/LICENSE.emojibase`), and the icons (`assets/icons`, from [Nordic-Slot](https://github.com/L4ki/Slot-Plasma-Themes) by L4ki, GPL-3.0, made by `tools/make-icons.py`; the app's own, `assets/app`, drawn to match, in every form by `tools/make-app-icon.py`), and the emoji (`assets/emoji-font`, Microsoft's [Fluent UI Emoji](https://github.com/microsoft/fluentui-emoji) as a [font](https://github.com/tetunori/fluent-emoji-webfont), MIT, `assets/LICENSE.fluentemoji`, made by `tools/make-emoji-font.py`; with Qt 6.9 or newer), and for Android decorative letters (`assets/letters-font`, from [Noto](https://notofonts.github.io), OFL 1.1, `assets/LICENSE.noto`, made by `tools/make-letters-font.sh`) compiled into the program |
| `src/links/` | files sent as a link: Gofile as a guest (`filelinks`), and the locked .7z and .zip written here (`sealed`); `KMESSAGING_GOFILE_TEST=http://127.0.0.1:<port>`: a server of one's own in its place |
| `shaders/` | the dust a deleted bubble falls to (`qml/DustEffect.qml`); after a change `tools/bake-shaders.sh` (needs Qt Shader Tools), and the `.qsb` goes into the repository |
| `src/view.*` | a daemon view as a `QAbstractListModel` (subscription, upsert/remove, sorting by the daemon's key, `extend`) |
| `src/pbconvert.*` | protobuf ↔ `QVariantMap` reflection, so QML reads every row and calls every method without hand-written mapping |
| `src/desktop.*` | KNotification, KStatusNotifierItem, badge, clipboard, files |
| `qml/` | the Kirigami interface |
| `proto/` | the rows the views hold, from whatevr's protocol (BSD-3-Clause, `proto/LICENSE.whatevr`) |
| `translations/` | translations (Qt Linguist) |
| `packaging/`, `docker/` | Arch, Debian and AppImage packaging (packaging/flatpak/ holds the old whatevr-kde manifest, not built) |

The connectors come from Go modules (`bridged/go.mod`); updating them is
`tools/update-protocols.sh bridges`.

Signal's also needs Signal's own library, libsignal (Rust): `packaging/libsignal.sh` builds the
version it is made for, with a Rust of its own, once into `build-dist/cache/libsignal` (a few
minutes; about 2 GB on the disk with its tools). The packages do it themselves. By hand, the
bridge with Signal is:

```fish
set -x SIGNAL_DIR (packaging/libsignal.sh build-dist/cache/libsignal | tail -1)
bridged/build-lib.sh build/bin/libkmbridge.so
```

Without `SIGNAL_DIR` it builds without libsignal, and without Signal.

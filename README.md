# Kmessaging

**English** | [Polski](README.pl.md)

![Kmessaging](docs/screenshot.png)

*Two chats side by side in one tab, 3D bubbles, Breeze Dark theme. Screenshots from a fake test account (made-up chats, no real service).*

| Single chat | Settings | Emoji |
|---|---|---|
| ![Single chat](docs/screenshot-chat.png) | ![Settings](docs/screenshot-settings.png) | ![Emoji picker](docs/screenshot-emoji.png) |

A native multi-protocol messenger for KDE Plasma: **WhatsApp, Telegram,
Messenger, Instagram and Session** in one Qt 6 + Kirigami (C++/QML) app, no browser
engine and no bridge server. Each service is a tab down the left edge with its
own chat list; open chats from all of them share the tabs and groups on the
right.

- **WhatsApp** goes through `kmessaging-bridged` (below), with the
  [mautrix-whatsapp](https://github.com/mautrix/whatsapp) connector
  (whatsmeow), linked to your phone as a companion device. Until 0.2 it went
  through the [whatevrd](https://github.com/codelif/whatevr) daemon.
- **Telegram** goes through [TDLib](https://github.com/tdlib/td), Telegram's
  own client library, inside the app. Its account, database and files live in
  `~/.local/share/kmessaging/telegram`.
- **Messenger and Instagram** go through `kmessaging-bridged` too (code in
  `bridged/`, AGPL-3.0): the network connectors of the
  [mautrix-meta](https://github.com/mautrix/meta) bridge (bridgev2) running
  without a Matrix server, their "Matrix side" being a local database the app
  reads over a Unix socket. Data in `~/.local/share/kmessaging-bridged`.
- **Session** goes through the client in
  [libsession-util](https://github.com/session-foundation/libsession),
  built into the app as TDLib is: a new account or one restored from its
  recovery password, one-to-one chats with text, pictures, files, voice
  messages, replies and reactions, a new chat by Session ID. Groups and communities show
  up read-only for now. Data, encrypted, in `~/.local/share/kmessaging/session`.
  libsession-util is built from a pinned commit of its `dev` branch
  (`packaging/libsession.sh`; CMake fetches it by itself), on the system's
  libsodium, libvips, libheif, gnutls, ngtcp2 and libevent. Its network is
  QUIC (UDP) to Session's service nodes.

Kmessaging grew out of [whatevr-kde](https://github.com/DamianKantorski/whatevr-kde).

## Telegram (early)

- login by QR code (Telegram → Settings → Devices → Link Desktop Device) or by
  phone number, code and two-step password
- chat list with unread counts, pinned, muted, archive, people/groups filter,
  your chat folders as a bar above the list, and search; private chats,
  groups and channels
- new chat (+ or Ctrl+N): your contacts, or anyone by @username or phone number
- history with scrolling back, formatted text (bold, italic, underline,
  strikethrough, code, links, mentions, quotes, spoilers that open on a click),
  link previews, photos, videos, GIFs, voice notes (with their waveform),
  audio, files, stickers (animated ones play: Lottie `.tgs` through Qt Lottie,
  `.webm` converted once through FFmpeg's libraries), animated emoji with their effects,
  replies, reactions, edits, read receipts, "typing…"
- sending text with formatting (Telegram's `**bold**` `__italic__`
  `~~strikethrough~~` `||spoiler||` `` `code` `` `[text](url)`, and WhatsApp's
  `*bold*` `_italic_` `~strikethrough~`), media (with the same
  Standard/HD/Original preparation as WhatsApp), stickers and saved GIFs from
  a picker, voice messages (the microphone button in an empty field; Opus,
  waveform through FFmpeg's libraries); replying, reacting, editing, forwarding,
  deleting, marking read
- search in a chat (Ctrl+F), stepping through the hits
- notifications with an inline reply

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

The rest of this file describes what the services share, as WhatsApp has it.

## What works

- QR code login (KDE Prison), straight to the chats once paired
- browser-like tabs: every open chat gets a tab; drag to reorder, and a tab dropped onto the middle of another one joins it in a group
- groups: several chats side by side in one tab (up to 6), each with its own history and message field; the grid picks the number of columns for the window width; the active chat of a group is framed
- the chat list collapses to a column of avatars (with unread counters and a "typing…" dot); in a narrow window it collapses by itself
- settings (gear button or Ctrl+,): chat background (four patterns or your own picture, tiled or filling, with adjustable intensity; one for all networks, or a network's own), chat text size, scale of the whole interface, colours of my and others' bubbles (the colour of text, times and links adapts to stay readable), sender pictures beside bubbles as in Adium (others' only, or mine too)
- skins: the app's own colours whatever the desktop's are (seven built in), with bubbles, a chat background and a sound; installs `.kmskin` files and KDE colour schemes (`.colors`), has an editor for making your own (a mixer for each colour, seen in the app at once), and saves your look as a file ([docs/skins.md](docs/skins.md))
- emotes: animated sets from 7TV as a separate tab beside stickers – the Gadu-Gadu one with a click, any other by its address; downloaded to your computer, not shipped with the app. Drawn as big as an emoji, without a bubble. Sent as an animated sticker on WhatsApp and Telegram, as a GIF elsewhere
- notification sounds: six of its own, your files, the system's or none, one for each network if you like
- interface scaling on the fly: Ctrl + mouse wheel, Ctrl + plus / minus, Ctrl + 0
- KDE spell checking (Sonnet): underlines, suggestions and the language in the right-click menu; dictionaries come from hunspell packages (e.g. `hunspell-en_us`, `hunspell-pl`)
- emoji: a picker with categories and search in English and Polish, recently used, any emoji as a reaction ("+" in the message menu)
- emoji suggestions while typing: a strip above the message field for the word being typed ("love" → 🥰😍…), and a lookup after a colon (":heart", ":joy"); Tab inserts, after ":" also Enter and the arrow keys; ↓ lets go of the word, and moving the cursor over words shows none; Right Shift+↑ opens the emoji picker for the keyboard (recently used first, type to search, arrows, Enter or Tab)
- message drafts survive closing the app (cleared on logout); the app starts with no tabs open
- new chat ("+" button or Ctrl+N): your contacts, or a phone number
- chat list: unread, pinned, muted, "typing…", people/groups filter, archive, search
- conversation: text with WhatsApp formatting (`*bold*`, `_italic_`, `~strikethrough~`, `` `code` ``), links, link previews, replies (quotes), forwarded, system messages, day separators
- photos (thumbnail → download → full view), videos (QtMultimedia player, streaming playback while downloading, seeking, full screen), GIFs, stickers, albums
- files: sending (paper clip, drag and drop, Ctrl+V of an image from the clipboard), a "send as a file" option, downloading, "Save as…", "Show in folder"
- photo and video quality when sending, as in the mobile app: **Standard** (photos up to 4 MP, videos 720p), **HD** (12 MP, 1080p) or **Original** (files as they are, videos only moved to MP4); the default in the settings, changeable for each send. Photos become JPEG; videos H.264 + AAC in MP4 through FFmpeg's libraries (built into the app, no ffmpeg program needed), with the first hardware encoder that works (NVIDIA NVENC, AMD AMF, Intel Quick Sync, VA-API for Intel and AMD) and x264 otherwise; if one refuses a file, the next one takes it; files already within the limit go untouched. A progress bar with a cancel button shows while a video converts
- voice notes and audio: playback with a waveform, "played" marker
- reactions: quick reactions from the menu, chips under the bubble (clicking your own takes it back)
- forwarding a message to one or more chats; search in a chat (Ctrl+F), stepping through the hits
- voice messages: the microphone button in an empty field records one (Opus) and sends it as a real voice message with its waveform
- message editing (menu, or the up arrow in an empty field), deleting for everyone
- polls and calls show as what they are (question and options, "Incoming call"); voting and answering happen on the phone
- "typing…" both ways, read receipts (✓ / ✓✓ / blue ✓✓)
- KNotification notifications with a reply straight from the notification (muted chats and the one on screen stay quiet)
- tray icon (KStatusNotifierItem) with the unread count, a task manager badge; closing the window hides it to the tray
- a single instance (KDBusService)
- interface in English and Polish, chosen by the system language

## What is missing (so far)

- audio/video calls (the connectors don't support them)
- WhatsApp statuses, stars, deleting a message for me only, voting in polls, managing group members

## Arch Linux package (recommended on Arch)

One package holds everything: `kmessaging-bridged`, TDLib and this frontend.

```fish
cd packaging/arch
makepkg -siC
systemctl --user enable --now kmessaging-bridged   # optional: the app starts it too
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
| `kmessaging_<version>_amd64.deb` | Debian 13+, Ubuntu 25.04+ | Docker, Debian 13 (Qt 6.8, KF 6.13, glibc 2.41) |
| `Kmessaging-<version>-x86_64.AppImage` | other distributions with glibc ≥ 2.41 | Docker, Debian 13; Qt, KF and QML inside |
| `kmessaging-<version>-1-x86_64.pkg.tar.zst` | Arch, CachyOS | `packaging/arch/PKGBUILD`: natively from system packages on Arch/CachyOS, elsewhere Docker `archlinux:latest` |
| `Kmessaging-<version>-windows-x64-setup.exe`, `….zip` | Windows 10/11 x64 | Docker, MinGW and MSYS2 (the image is a few GB and takes about an hour, once) |

```fish
./build-local.sh                 # everything (Docker, or DOCKER=podman)
./build-local.sh deb appimage    # a selection: deb, appimage, arch, windows
./build-local.sh arch            # on Arch/CachyOS without Docker, incremental; ARCH_DOCKER=1 forces the container
./build-local.sh arch-v3         # the same, as …-x86_64_v3.pkg.tar.zst for CachyOS v3 repositories (native only)
git push origin main v0.6.6
./release.sh v0.6.6              # needs gh (gh auth login); notes from docs/release-notes/v0.6.6.md
./release.sh v0.6.6 --niepelne   # without the packages missing from dist/
```

The native Arch package is built for `x86-64-v3` (Intel from Haswell, 4th generation, and
every AMD Zen) whatever `makepkg.conf` says: its `-march` is the builder's own CPU on
CachyOS (znver4/znver5, x86-64-v4 with AVX-512), and a package built that way would not start
on most other machines. The binary is marked as needing v3, and the build stops if anything
in it needs more. The Docker build keeps Arch's generic `x86-64`. `KMESSAGING_NATIVE_FLAGS=1`
keeps the system flags. Missing dependencies are printed as a `pacman` command; the script
installs nothing itself.

Every package also contains `kmessaging-bridged`. The .deb and Arch packages
install it as a systemd user service (`kmessaging-bridged.service`), which the
app starts; the AppImage starts the daemon from itself.

## Updates (Windows and AppImage)

The installed Windows version and the AppImage update themselves from the GitHub releases,
on by default; Settings → Updates turns it off. Stable versions always come; development ones
(pre-releases, the `Kmessaging-dev-…` files) only with “Update to development versions too”
(on by default in the dev app). The newest one is installed; when it is of the other flavour
the app goes over to it (dev → stable, or back): the accounts go with it (that flavour's
earlier ones are kept aside as `….before-<date>`), the settings are shared, and the previous
install is removed. A new version downloads in the background and goes in when the app quits, or at once
with “Restart and update”. The .deb and Arch packages are updated by the system, the
portable zip by hand.

- **Windows**: the installer asks for administrator rights and installs into Program Files
  (moving 0.6's per-user install) with the `kmessaging-update` (`kmessaging-dev-update`)
  service, started on demand like browsers' update services. It runs as SYSTEM, so an update
  asks for no UAC; it checks the signature and the version itself before running the
  installer silently (`/S /UPDATE`). Log: `update-service.log` in the install folder.
- **AppImage**: the new file is downloaded beside the old one and replaces it (the folder
  must be writable).

Every update file has an Ed25519 signature (`<file>.sig`), checked with the public key built
into the app; nothing without a good one is installed. Once:

```fish
./packaging/update-key.sh        # private key in ~/.config/kmessaging/update-ed25519.pem (back it up!),
git add packaging/update-pubkey.txt   # the public one in the repository, built in
```

From then on `./release.sh` signs the AppImage and the installer itself. An update needs a
higher version number, dev pre-releases included.

## Messenger and Instagram

- login in the app: Messenger by login and password (the iOS/Android app's
  way) or cookies from messenger.com / facebook.com; Instagram by the Android
  API, cookies or the web page. Meta may ask to confirm the login. For the
  cookies, "Log in on the website" opens the network's page in a window of its
  own (`kmessaging-weblogin`: QtWebEngine on Linux, WebView2 on Windows) and
  takes them from there; they can also be pasted from a browser
- end-to-end encrypted chats with their history (after the secure storage PIN)
- chats and groups, history, text and files, replies, reactions, editing and
  deleting, read receipts, typing, notifications, link cards
- new chat from your contacts or Facebook's search (Ctrl+N), new groups
- what the connector can't show yet (calls, payments) says so and points to
  the phone app

The daemon runs as a user service, `kmessaging-bridged.service`; the app
starts it when it doesn't answer, and restarts an older one left running
after an update.

## Development version (branch `dev`)

The `dev` branch builds **kmessaging-dev**, which installs beside `kmessaging`:
its own program name, menu entry and icon (DEV badge), and its own daemon,
`kmessaging-dev-bridged` (data in `~/.local/share/kmessaging-dev-bridged`, so
WhatsApp, Messenger and Instagram are logged in separately). Telegram and Session
are separate too, in `~/.local/share/kmessaging-dev` (before 0.7.0 they were shared), so a
newer library in the dev version doesn't touch the stable one's databases. The two apps
share the settings, and don't run at once. Settings → Updates moves the accounts from one to the other.
`./build-local.sh` builds its Arch package; `./build-local.sh deb appimage`
builds `kmessaging-dev_<version>_amd64.deb` and
`Kmessaging-dev-<version>-x86_64.AppImage` in Docker (Debian 13), as for the
stable ones. The flavour is the default of the `KMESSAGING_DEV` option in
`CMakeLists.txt` (ON on `dev`, OFF on `main`); `./build-local.sh` and the
`PKGBUILD` follow it.


## Building by hand

Go (for `kmessaging-bridged`), TDLib (AUR `telegram-tdlib`, or built from source
as in `docker/build-tdlib.sh`) and the KDE/Qt libraries:

```fish
sudo pacman -S --needed qt6-base qt6-declarative qt6-webengine qt6-multimedia qt6-multimedia-ffmpeg qt6-lottie \
    kirigami kiconthemes knotifications kstatusnotifieritem kwindowsystem kdbusaddons prison \
    qqc2-desktop-style sonnet protobuf ffmpeg qt6-tools cmake extra-cmake-modules ninja gperf
paru -S telegram-tdlib
(cd bridged && go build -o ../build/kmessaging-bridged ./cmd/kmessaging-bridged)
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
asks to try again. Downloaded files and the data of WhatsApp, Messenger and Instagram
are not covered. Kmessaging 0.6.4 and older can't open these databases until the
option is turned off.

## Tests

The C++ code that stands on its own (update signatures, link previews, albums,
video conversion, …) has tests in `tests/`, a project apart from the app's:
no TDLib, libsession or KDE needed.

```fish
cmake -S tests -B build/tests -G Ninja -DKMESSAGING_TESTS_SANITIZE=ON
cmake --build build/tests
ctest --test-dir build/tests --output-on-failure
(cd bridged && go test -race ./...)
```

GitHub runs both on every push to `main` and `dev` (`.github/workflows/tests.yml`).

## Translations

The strings in the code are in English; translations live in `translations/`
(Qt Linguist, `.ts`) and are compiled into the program. The language follows
the system settings. Available: English and Polish (`kmessaging_pl.ts`).

- refresh the `.ts` files after code changes:
  `cmake --build build --target update_translations`
- a new language: add `translations/kmessaging_<code>.ts` to `TS_FILES` in
  `CMakeLists.txt`, refresh as above and translate it in `linguist6`
- `kmessaging_en.ts` holds only the English plural forms

## Shortcuts and tabs

| | |
| --- | --- |
| click a chat in the list | opens it in a new tab (or switches to the tab it is already in) |
| Ctrl+click / middle button in the list | opens the chat beside the chats of the current tab |
| drag a tab onto another tab | groups them; near a tab's edge: reorders |
| middle button on a tab | closes the tab |
| right button on a tab | close, close others, split the group, merge with another tab |
| Ctrl+W | closes the active chat of a group (or a tab with one chat) |
| Ctrl+Tab / Ctrl+Shift+Tab, Ctrl+PgDown / Ctrl+PgUp | next / previous tab |
| Ctrl+1 … Ctrl+8, Ctrl+9 | tab by number, last tab |
| Ctrl+B | collapses / expands the chat list |
| Ctrl+N | new chat |
| Ctrl+Shift+1 … 9 | service by its place in the rail |
| Ctrl+, | settings |
| Ctrl + wheel, Ctrl++ / Ctrl+− / Ctrl+0 | interface scale |

## Useful

- `kmessaging --hidden`: start straight in the tray; Settings → Autostart sets this up with the desktop session
- `KMESSAGING_BRIDGED_SOCKET=/path/to/socket`: a different daemon socket
- `kmessaging-bridged --debug`: the daemon's debug log (`journalctl --user -u kmessaging-bridged`)
- `KMESSAGING_VIDEO_ENCODER=nvenc|qsv|vaapi|x264`: keeps only that hardware encoder for sending (software stays the fallback)
- `tools/memprofile.fish`: memory measurement (empty Kirigami vs kmessaging, pmap, heaptrack)
- `tools/update-protocols.sh`: what the pinned protocol libraries (the bridges with whatsmeow, TDLib, libsession) are at and what is newest; `bridges`, `tdlib`, `session` or `all` moves them
- `QT_LOGGING_RULES="kmessaging.*.debug=true;whatevr.*.debug=true"`: protocol and view logs

## Structure

| file | role |
| --- | --- |
| `src/bridge/` | `kmessaging-bridged`: the socket (JSON lines), each network as a service, its rows in the app's format |
| `src/telegram/` | Telegram through TDLib (`telegram_p.h`: what its files share) |
| `src/session/` | Session through libsession-util's client: `session_account` (account, network), `session_callbacks` (libsession's changes), `session_rows` (rows), `session_views`, `session_methods` (one member per method, in a table), `session_media` (files, pictures), `session_jpeg` (HEIC as JPEG through libvips), `session_p.h` (shared, libsession's headers); `session_off.cpp` when built without it |
| `bridged/` | `kmessaging-bridged`, the daemon (Go, AGPL-3.0): mautrix bridgev2 connectors with a local Matrix side |
| `src/workspace.*` | tabs, groups, focus, drafts (saved in `~/.config/kmessaging/workspace.conf`); QML only draws it |
| `src/settings.*` | settings (`~/.config/kmessaging/settings.conf`), font sizes, colour contrast, Ctrl+wheel |
| `src/emojimodel.*` | emoji: categories, search, suggestions, recently used |
| `src/outbox.*` | sending files: scaling photos, converting videos (`media.*`), the queue, progress |
| `src/media.*` | FFmpeg's libraries: probing, remuxing and transcoding (hardware encoders), WebM stickers to WebP, voice waveforms |
| `assets/` | chat backgrounds and emoji data (`emoji.json` from [emojibase](https://emojibase.dev), MIT, `assets/LICENSE.emojibase`), and the icons (`assets/icons`, from [Nordic-Slot](https://github.com/L4ki/Slot-Plasma-Themes) by L4ki, GPL-3.0, made by `tools/make-icons.py`) compiled into the program |
| `src/view.*` | a daemon view as a `QAbstractListModel` (subscription, upsert/remove, sorting by the daemon's key, `extend`) |
| `src/pbconvert.*` | protobuf ↔ `QVariantMap` reflection, so QML reads every row and calls every method without hand-written mapping |
| `src/desktop.*` | KNotification, KStatusNotifierItem, badge, clipboard, files |
| `qml/` | the Kirigami interface |
| `proto/` | the rows the views hold, from whatevr's protocol (BSD-3-Clause, `proto/LICENSE.whatevr`) |
| `translations/` | translations (Qt Linguist) |
| `packaging/`, `docker/` | Arch, Debian and AppImage packaging (packaging/flatpak/ holds the old whatevr-kde manifest, not built) |

The connectors come from Go modules (`bridged/go.mod`); updating them is
`go get go.mau.fi/mautrix-whatsapp@main go.mau.fi/mautrix-meta@main` in `bridged/`.

## Disclaimer

Kmessaging is an unofficial project, not affiliated with, endorsed by or
supported by WhatsApp, Telegram or Meta. WhatsApp, Messenger and Instagram are
reached through reverse-engineered (unofficial) protocols; using unofficial
clients may violate their terms of service and can lead to a temporary or
permanent account ban. Use at your own risk.

## License

GPL-3.0-or-later, see `LICENSE` (releases up to 0.2.0 were BSD-3-Clause). The `kmessaging-bridged` daemon (`bridged/`) is
AGPL-3.0-or-later, like the mautrix-meta connectors it is built with. Emoji data: emojibase (MIT), based on Unicode CLDR.
The `proto/` directory is a copy of the schema from
[whatevr](https://github.com/codelif/whatevr) under the same license
(`proto/LICENSE.whatevr`).

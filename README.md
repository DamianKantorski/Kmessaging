# Kmessaging

**English** | [Polski](README.pl.md)

**WhatsApp, Telegram, Messenger, Instagram, Signal and Session in one native app** for KDE Plasma,
other Linux desktops, Windows and Android. Qt 6 and Kirigami, not a browser in a window; your accounts
talk to the networks straight from your device, with no bridge server in between.

![One person's chats on WhatsApp and Signal linked in one, beside a Messenger group](docs/screenshot.png)

| Light skin, album | Skin editor | Settings |
|---|---|---|
| ![A chat in a light skin](docs/screenshot-chat.png) | ![Skin editor](docs/screenshot-skin.png) | ![Settings](docs/screenshot-settings.png) |

*Made-up chats on test accounts.*

## Features

- **Tabs and groups**: chats from every network as tabs, up to 6 side by side in one
- **Linked chats**: one person's chats on several networks as a single conversation, each message in its network's colour
- **Messages**: replies, reactions, editing, deleting, forwarding, formatting, search in a chat, drafts; a send can be cancelled, and what didn't go out sent again; people can be blocked
- **Media**: photos, videos, files and voice messages; several at once go as an album, in Standard, HD or Original quality
- **Files as a link** through [Gofile](https://gofile.io), for what a network won't take, locked with a password (7z, ZIP) if you want
- **Emoji, stickers, GIFs** and animated 7TV emotes; emoji suggestions while typing
- **Looks**: seven skins and an [editor for your own](docs/skins.md), a chat background for each network, 3D bubbles, interface scale
- **Desktop**: notifications with a reply, own sounds, tray, spell checking, autostart
- **Safety**: database keys in KWallet or GNOME Keyring (optional, Linux), a copy of the Telegram and Session databases before a newer library changes them, signed updates
- **Problem reports** from the app, encrypted for its author, with a preview of all that is sent
- Interface in English and Polish

## Networks

| | login | through |
|---|---|---|
| **WhatsApp** | QR code or phone number | [mautrix-whatsapp](https://github.com/mautrix/whatsapp) |
| **Telegram** | QR code or phone number | [TDLib](https://github.com/tdlib/td) |
| **Messenger, Instagram** | password, the network's page or cookies | [mautrix-meta](https://github.com/mautrix/meta) |
| **Signal** | QR code, beside the phone | [mautrix-signal](https://github.com/mautrix/signal) |
| **Session** | new account or recovery password | [libsession-util](https://github.com/session-foundation/libsession) |

**Not there yet:** calls, WhatsApp statuses, voting in polls, managing group members;
muting and pinning a Signal chat stays in Kmessaging; Session's groups and communities are read-only.

## Install

Packages are on the [releases page](https://github.com/DamianKantorski/Kmessaging/releases/latest):

| system | file | updates |
|---|---|---|
| Arch, CachyOS (x86-64-v3) | `kmessaging-…-x86_64.pkg.tar.zst`: `sudo pacman -U <file>` | from the app, with a password |
| Ubuntu 26.04 LTS and newer | `kmessaging_…_amd64.deb`: `sudo apt install ./<file>` | from the app, with a password |
| other Linux, glibc ≥ 2.43 | `Kmessaging-…-x86_64.AppImage` | by itself |
| Windows 10/11 x64 | `Kmessaging-…-windows-x64-setup.exe` | by itself |
| Windows, portable | `Kmessaging-…-windows-x64.zip` | by itself |
| Android 9 and newer (arm64) | `Kmessaging-…-android-arm64-v8a.apk` | from the app, when you agree |

## Shortcuts

| | |
|---|---|
| Ctrl+click a chat, or drag a tab onto another | chats side by side |
| Ctrl+N / Ctrl+F / Ctrl+, | new chat / search in the chat / settings |
| Ctrl+Tab, Ctrl+1 … 9 | next tab, tab by number |
| Ctrl+Shift+1 … 9 | network by its place in the rail |
| Ctrl+W / Ctrl+B | close the chat / collapse the chat list |
| Right Shift+↑ | emoji picker |
| Ctrl+wheel, Ctrl+0 | interface scale |

## Development

[Building, packages, tests and the code's structure](docs/building.md) ·
[skins](docs/skins.md) · [plan (in Polish)](docs/roadmap.md). The `dev` branch builds
`kmessaging-dev`, which installs beside the stable app with accounts of its own.

## Disclaimer

Kmessaging is unofficial, not affiliated with or endorsed by WhatsApp, Telegram, Meta,
Signal or Session. WhatsApp, Messenger and Instagram are reached through reverse-engineered protocols;
unofficial clients may break their terms and can get an account banned. Use at your own risk.

## License

GPL-3.0-or-later ([LICENSE](LICENSE)); the `bridged/` library in it is AGPL-3.0-or-later. Icons:
[Nordic-Slot](https://github.com/L4ki/Slot-Plasma-Themes) by L4ki (GPL-3.0). Emoji data:
[emojibase](https://emojibase.dev) (MIT). Fluent emoji: [Microsoft](https://github.com/microsoft/fluentui-emoji),
as a [font](https://github.com/tetunori/fluent-emoji-webfont) by Tetsunori Nakayama (MIT). `proto/` comes from
[whatevr](https://github.com/codelif/whatevr) (BSD-3-Clause).

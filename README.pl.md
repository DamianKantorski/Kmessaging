# Kmessaging

[English](README.md) | **Polski**

**WhatsApp, Telegram, Messenger, Instagram, Signal i Session w jednej natywnej aplikacji** dla KDE
Plasma, innych pulpitów Linuksa, Windows i Androida. Qt 6 i Kirigami zamiast przeglądarki w oknie;
konta łączą się z sieciami prosto z Twojego komputera, bez serwera pośredniczącego.

![Czaty jednej osoby z WhatsAppa i Signala połączone w jeden, obok grupa z Messengera](docs/screenshot.png)

| Jasna skórka, album | Edytor skórek | Ustawienia |
|---|---|---|
| ![Czat w jasnej skórce](docs/screenshot-chat.png) | ![Edytor skórek](docs/screenshot-skin.png) | ![Ustawienia](docs/screenshot-settings.png) |

*Zmyślone czaty na kontach testowych.*

## Możliwości

- **Karty i grupy**: czaty ze wszystkich sieci jako karty, do 6 obok siebie w jednej
- **Czaty łączone**: rozmowy tej samej osoby z kilku sieci jako jedna, każda wiadomość w kolorze swojej sieci
- **Wiadomości**: odpowiedzi, reakcje, edycja, usuwanie, przekazywanie, formatowanie, szukanie w czacie, szkice; wysyłanie można anulować, a to, co nie wyszło, wysłać ponownie; osoby można blokować
- **Media**: zdjęcia, filmy, pliki i wiadomości głosowe; kilka naraz idzie jako album, w jakości Standardowa, HD albo Oryginał
- **Pliki jako link** przez [Gofile](https://gofile.io), gdy sieć ich nie przyjmie, na życzenie zabezpieczone hasłem (7z, ZIP)
- **Emoji, naklejki, GIF-y** i animowane emotki z 7TV; podpowiedzi emoji przy pisaniu
- **Wygląd**: siedem skórek i [edytor własnych](docs/skins.md), osobne tło czatu dla każdej sieci, dymki 3D, skala interfejsu
- **Pulpit**: powiadomienia z odpowiedzią, własne dźwięki, zasobnik, sprawdzanie pisowni, autostart
- **Bezpieczeństwo**: klucze baz w KWallet lub GNOME Keyring (opcja, Linux), kopia baz Telegrama i Session, zanim zmieni je nowsza biblioteka, podpisane aktualizacje
- **Zgłaszanie błędów** z aplikacji, zaszyfrowane dla autora, z podglądem całej treści przed wysłaniem
- Interfejs po polsku i angielsku

## Sieci

| | logowanie | przez |
|---|---|---|
| **WhatsApp** | kod QR albo numer telefonu | [mautrix-whatsapp](https://github.com/mautrix/whatsapp) |
| **Telegram** | kod QR albo numer telefonu | [TDLib](https://github.com/tdlib/td) |
| **Messenger, Instagram** | hasło, strona sieci albo ciasteczka | [mautrix-meta](https://github.com/mautrix/meta) |
| **Signal** | kod QR, obok telefonu | [mautrix-signal](https://github.com/mautrix/signal) |
| **Session** | nowe konto albo hasło odzyskiwania | [libsession-util](https://github.com/session-foundation/libsession) |

**Jeszcze nie ma:** połączeń, statusów WhatsAppa, głosowania w ankietach i zarządzania
członkami grup; wyciszenie i przypięcie czatu Signala zostaje w Kmessaging; grupy i społeczności Session są tylko do odczytu.

## Instalacja

Pakiety są na [stronie wydań](https://github.com/DamianKantorski/Kmessaging/releases/latest):

| system | plik | aktualizacje |
|---|---|---|
| Arch, CachyOS (x86-64-v3) | `kmessaging-…-x86_64.pkg.tar.zst`: `sudo pacman -U <plik>` | z aplikacji, z hasłem |
| Ubuntu 26.04 LTS i nowsze | `kmessaging_…_amd64.deb`: `sudo apt install ./<plik>` | z aplikacji, z hasłem |
| inny Linux, glibc ≥ 2.43 | `Kmessaging-…-x86_64.AppImage` | same |
| Windows 10/11 x64 | `Kmessaging-…-windows-x64-setup.exe` | same |
| Windows, przenośna | `Kmessaging-…-windows-x64.zip` | same |
| Android 9 i nowszy (arm64) | `Kmessaging-…-android-arm64-v8a.apk` | z aplikacji, po zgodzie |

## Skróty

| | |
|---|---|
| Ctrl+klik czatu albo przeciągnięcie karty na inną | czaty obok siebie |
| Ctrl+N / Ctrl+F / Ctrl+, | nowy czat / szukanie w czacie / ustawienia |
| Ctrl+Tab, Ctrl+1 … 9 | następna karta, karta o numerze |
| Ctrl+Shift+1 … 9 | sieć według miejsca na pasku |
| Ctrl+W / Ctrl+B | zamknięcie czatu / zwinięcie listy czatów |
| prawy Shift+↑ | wybór emoji |
| Ctrl+kółko, Ctrl+0 | skala interfejsu |

## Rozwój

[Budowanie, pakiety, testy i budowa kodu](docs/building.pl.md) ·
[skórki (po angielsku)](docs/skins.md) · [plan](docs/roadmap.md). Gałąź `dev` buduje `kmessaging-dev`,
który instaluje się obok stabilnej aplikacji i ma własne konta.

## Zastrzeżenie

Kmessaging to nieoficjalny projekt, niezwiązany z WhatsAppem, Telegramem, Metą, Signalem ani Session
i przez nie niewspierany. Z WhatsAppem, Messengerem i Instagramem łączy się przez odtworzone
protokoły; nieoficjalne klienty mogą naruszać regulaminy i grozić blokadą konta. Używasz na
własne ryzyko.

## Licencja

GPL-3.0-or-later ([LICENSE](LICENSE)); zawarta w nim biblioteka `bridged/` na AGPL-3.0-or-later. Ikony:
[Nordic-Slot](https://github.com/L4ki/Slot-Plasma-Themes) autorstwa L4ki (GPL-3.0). Dane emoji:
[emojibase](https://emojibase.dev) (MIT). Emoji Fluent: [Microsoft](https://github.com/microsoft/fluentui-emoji),
jako [czcionka](https://github.com/tetunori/fluent-emoji-webfont) Tetsunoriego Nakayamy (MIT). `proto/` pochodzi z
[whatevr](https://github.com/codelif/whatevr) (BSD-3-Clause).

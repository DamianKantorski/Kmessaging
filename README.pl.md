# Kmessaging

[English](README.md) | **Polski**

![Kmessaging](docs/screenshot.png)

*Dwa czaty obok siebie w jednej karcie, dymki 3D, motyw Breeze Dark. Zrzuty z testowego, fałszywego konta (zmyślone czaty, bez prawdziwej usługi).*

| Pojedynczy czat | Ustawienia | Emotki |
|---|---|---|
| ![Pojedynczy czat](docs/screenshot-chat.png) | ![Ustawienia](docs/screenshot-settings.png) | ![Wybór emotek](docs/screenshot-emoji.png) |

Natywny komunikator dla KDE Plasma obsługujący kilka usług: **WhatsApp,
Telegram, Messenger i Instagram** w jednej aplikacji Qt 6 + Kirigami (C++/QML),
bez silnika przeglądarki i bez serwera pośredniczącego. Każda usługa to
zakładka na lewej krawędzi z własną listą czatów; otwarte czaty ze wszystkich
dzielą karty i grupy po prawej.

- **WhatsApp** działa przez demona [whatevrd](https://github.com/codelif/whatevr)
  (Go, whatsmeow), połączonego z telefonem jako urządzenie towarzyszące;
  aplikacja rozmawia z nim jego protokołem (protobuf na gnieździe uniksowym,
  `PROTOCOL.md` w repozytorium whatevr).
- **Telegram** działa przez [TDLib](https://github.com/tdlib/td), oficjalną
  bibliotekę klienta Telegrama, wewnątrz aplikacji. Konto, baza i pliki leżą w
  `~/.local/share/kmessaging/telegram`.
- **Messenger i Instagram** działają przez demona `kmessaging-bridged` (kod w
  `bridged/`, licencja AGPL-3.0): konektory mostka
  [mautrix-meta](https://github.com/mautrix/meta) (bridgev2) bez serwera
  Matrix; ich „strona Matrix” to lokalna baza, którą aplikacja czyta przez
  gniazdo uniksowe. Dane w `~/.local/share/kmessaging-bridged`.

Kmessaging wyrósł z [whatevr-kde](https://github.com/DamianKantorski/whatevr-kde).

## Telegram (wczesna wersja)

- logowanie kodem QR (Telegram → Ustawienia → Urządzenia → Połącz urządzenie)
  albo numerem telefonu, kodem i hasłem dwuetapowym
- lista czatów z nieprzeczytanymi, przypięte, wyciszone, archiwum, filtr
  osoby/grupy i wyszukiwanie; czaty prywatne, grupy i kanały
- historia z przewijaniem wstecz, tekst z podglądami linków, zdjęcia, filmy,
  GIF-y, wiadomości głosowe (z falą), audio, pliki, naklejki (animowane jako
  nieruchomy obrazek), odpowiedzi, reakcje, edycje, potwierdzenia odczytu,
  „pisze…”
- wysyłanie tekstu i mediów (z tym samym przygotowaniem Standardowa/HD/Oryginał
  co w WhatsAppie), odpowiadanie, reakcje, edycja, usuwanie, oznaczanie jako
  przeczytane
- powiadomienia z odpowiedzią

Telegram wymaga klucza aplikacji: `api_id` i `api_hash` z
[my.telegram.org](https://my.telegram.org/apps). Z wbudowanym kluczem
logowanie to tylko kod QR. Aby go wbudować, zapisz go w `telegram-api.conf` w
katalogu źródeł (git go pomija; budowanie musi móc go czytać: `chmod 644`):

```
api_id=1234567
api_hash=0123456789abcdef0123456789abcdef
```

`./build-local.sh` wbuduje go wtedy w każdy pakiet. Działają też
`-DKMESSAGING_TG_API_ID=… -DKMESSAGING_TG_API_HASH=…` albo te same zmienne
środowiskowe. Wersja bez klucza poprosi o niego na stronie logowania Telegrama
(zostaje w ustawieniach). Wbudowany klucz da się odczytać z pliku programu, jak
w każdym innym kliencie Telegrama.

Dalsza część pliku opisuje stronę WhatsAppa; Telegram korzysta z tego samego
interfejsu wszędzie, gdzie usługi na to pozwalają.

## Co działa

- logowanie kodem QR (KDE Prison), automatyczne przejście do czatów po sparowaniu
- karty jak w przeglądarce: każdy otwarty czat ma swoją kartę; kolejność zmienia się przeciąganiem, a karta upuszczona na środek innej łączy się z nią w grupę
- grupy: kilka czatów obok siebie w jednej karcie (do 6), każdy z własną historią i polem wiadomości; siatka sama dobiera liczbę kolumn do szerokości okna; aktywny czat grupy ma ramkę
- lista czatów zwijana do kolumny awatarów (z licznikami nieprzeczytanych i kropką „pisze…”); w wąskim oknie zwija się sama
- ustawienia (przycisk z zębatką albo Ctrl+,): tło czatu (cztery wzory albo własny obraz – jako kafelki lub wypełnienie – z regulacją intensywności), rozmiar tekstu w czacie, skala całego interfejsu, kolory moich i cudzych dymków (kolor tekstu, godzin i linków dobiera się sam pod kątem czytelności), zdjęcia nadawców przy dymkach jak w Adium (rozmówców albo też moje)
- skala interfejsu w locie: Ctrl + kółko myszy, Ctrl + plus / minus, Ctrl + 0
- sprawdzanie pisowni KDE (Sonnet): podkreślenia, poprawki i wybór języka w menu pod prawym przyciskiem; słowniki to pakiety hunspell (np. `hunspell-pl`, `hunspell-en_us`)
- emotki: okno wyboru z kategoriami i wyszukiwaniem po polsku i angielsku, ostatnio używane, dowolna emotka jako reakcja („+” w menu wiadomości)
- podpowiedzi emotek przy pisaniu: pasek nad polem wiadomości dla pisanego słowa („kocham” → 🥰😍…), a po dwukropku wyszukiwanie („:serce”, „:joy”); Tab wstawia, przy „:” także Enter i strzałki
- szkice wiadomości przetrwają zamknięcie aplikacji (po wylogowaniu są czyszczone); aplikacja startuje bez otwartych kart
- nowy czat po numerze telefonu (przycisk „+” albo Ctrl+N; przy regionie systemu Polska dziewięć cyfr bez kierunkowego = +48)
- lista czatów: nieprzeczytane, przypięte, wyciszone, „pisze…”, filtr osoby/grupy, archiwum, wyszukiwanie
- rozmowa: tekst z formatowaniem WhatsApp (`*pogrubienie*`, `_kursywa_`, `~przekreślenie~`, `` `kod` ``), linki, podgląd linków, odpowiedzi (cytaty), przekazane, wiadomości systemowe, separatory dni
- zdjęcia (miniatura → pobranie → pełny podgląd), filmy (odtwarzacz QtMultimedia, odtwarzanie strumieniowe w trakcie pobierania, przewijanie, pełny ekran), GIF-y, naklejki, albumy
- pliki: wysyłanie (spinacz, przeciągnij i upuść, Ctrl+V obrazka ze schowka), opcja „wyślij jako plik”, pobieranie, „Zapisz jako…”, „Pokaż w folderze”
- jakość wysyłanych zdjęć i filmów, jak w aplikacji na telefon: **Standardowa** (zdjęcia do 4 MP, filmy 720p), **HD** (12 MP, 1080p) albo **Oryginał** (pliki bez zmian, filmy tylko przepakowane do MP4); domyślna w ustawieniach, do zmiany przy każdej wysyłce. Zdjęcia idą jako JPEG, filmy jako H.264 + AAC w MP4 przez ffmpeg, pierwszym działającym koderem sprzętowym (NVIDIA NVENC, Intel Quick Sync, VA-API dla Intela i AMD), a bez nich przez x264; gdy koder odmówi przeliczenia pliku, bierze go następny; pliki mieszczące się w limicie idą bez zmian. Podczas przeliczania filmu widać pasek postępu z przyciskiem anulowania
- wiadomości głosowe i audio: odtwarzanie z falą dźwięku, znacznik „odsłuchano”
- reakcje: szybkie reakcje z menu, chipy pod dymkiem (kliknięcie swojej cofa ją)
- edycja wiadomości (menu albo strzałka w górę w pustym polu), usuwanie u siebie i dla wszystkich, gwiazdki
- „pisze…” w obie strony, potwierdzenia odczytu (✓ / ✓✓ / niebieskie ✓✓)
- powiadomienia KNotification z odpowiedzią bezpośrednio z powiadomienia; demon decyduje, co zasługuje na powiadomienie (wyciszenia, otwarty czat), a jego własne powiadomienia są wtedy wyłączone
- ikona w zasobniku (KStatusNotifierItem) z licznikiem nieprzeczytanych, plakietka na pasku zadań, zamknięcie okna chowa do zasobnika
- jedna instancja (KDBusService), obsługa linków `whatevr://`
- interfejs po angielsku i po polsku, według języka systemu

## Czego (jeszcze) nie ma

- połączeń audio/wideo (whatevrd ich nie obsługuje)
- historii dalej niż 256 wiadomości wstecz w jednym oknie czatu (limit widoku demona; starsze można znaleźć przez wyszukiwanie)
- tworzenia grup, zarządzania członkami, statusów, ankiet (ankiety i inne nieobsługiwane typy pokazują się jako jednolinijkowy opis)

## Pakiet Arch Linux (zalecane na Archu)

Jeden pakiet zawiera wszystko: demona `whatevrd` (i `whattui`), zbudowanego ze
źródeł naszego [forka whatevr](https://github.com/DamianKantorski/whatevr)
(whatevr z dodanym `send_cancel`, czyli cofaniem wysyłki, która jeszcze nie
wyszła), `kmessaging-bridged`, TDLib i ten frontend.
Zastępuje `whatevr-bin`/`whatevr` z AUR (pacman zaproponuje ich usunięcie).

```fish
cd packaging/arch
makepkg -siC
systemctl --user enable --now whatevrd.socket   # tylko za pierwszym razem
```

TDLib kompiluje się długo. Z `KMESSAGING_TDLIB_CACHE=~/.cache/kmessaging-tdlib
makepkg -siC` buduje się raz i potem jest brany z tego katalogu, dopóki nie
zmieni się `_tdcommit`. `./build-local.sh` robi to samo w `build-dist/cache/tdlib`.

Demona wskazują `_whatevrver` i `_whatevrcommit` (commit forka) w `PKGBUILD`,
razem z sumą `sha256sums`.
Budowanie potrzebuje dostępu do sieci (moduły Go).

## Pakiety do wydania

`./build-local.sh` buduje wszystkie formaty do `dist/` (każdy z sumą `.sha256`),
`./release.sh v<wersja>` wysyła je jako wydanie na GitHubie (jak w VideoPipeline):

| plik | dla kogo | jak powstaje |
|---|---|---|
| `kmessaging_<wersja>_amd64.deb` | Debian 13+, Ubuntu 25.04+ | Docker, Debian 13 (Qt 6.8, KF 6.13, glibc 2.41) |
| `Kmessaging-<wersja>-x86_64.AppImage` | inne dystrybucje z glibc ≥ 2.41 | Docker, Debian 13; Qt, KF i QML w środku |
| `kmessaging-<wersja>-1-x86_64.pkg.tar.zst` | Arch, CachyOS | `packaging/arch/PKGBUILD`: na Archu/CachyOS natywnie z pakietów systemowych, gdzie indziej Docker `archlinux:latest` |

```fish
./build-local.sh                 # wszystko (Docker albo DOCKER=podman)
./build-local.sh deb appimage    # wybrane: deb, appimage, arch
./build-local.sh arch            # na Archu/CachyOS bez Dockera, przyrostowo; ARCH_DOCKER=1 wymusza kontener
./build-local.sh arch-v3         # to samo z -march=x86-64-v3: …-x86_64_v3.pkg.tar.zst dla CachyOS v3 (tylko natywnie)
git push origin main v0.6.6
./release.sh v0.6.6              # wymaga gh (gh auth login); opis z docs/release-notes/v0.6.6.md
```

Natywny pakiet Arch powstaje z ogólnymi flagami `-march=x86-64` (nie z `-march=x86-64-v3`
z `makepkg.conf` CachyOS), więc działa na każdym Archu; `KMESSAGING_NATIVE_FLAGS=1` zostawia
flagi systemowe. Brakujące zależności skrypt wypisuje jako polecenie `pacman`, sam nic nie instaluje.

Każdy pakiet zawiera też demona `whatevrd` (wersja: `_whatevrver` w `packaging/arch/PKGBUILD`)
i `kmessaging-bridged`. Pakiety .deb i Arch instalują je jako usługi systemd użytkownika
(`whatevrd.socket`, `kmessaging-bridged.service`); AppImage uruchamia je z aplikacji.

## Messenger i Instagram

- logowanie w aplikacji: Messenger loginem i hasłem (jak aplikacja iOS/Android)
  albo ciasteczkami z messenger.com / facebook.com; Instagram przez API
  Androida, ciasteczka albo stronę WWW. Meta może poprosić o potwierdzenie
  logowania
- czaty szyfrowane end-to-end razem z historią (po podaniu PIN-u
  bezpiecznego przechowywania)
- czaty i grupy, historia, tekst i pliki, odpowiedzi, reakcje, edycja i
  usuwanie, potwierdzenia odczytu, „pisze…”, powiadomienia, karty linków
- nowy czat ze znajomych albo z wyszukiwarki Facebooka (Ctrl+N), nowe grupy
- czego konektor jeszcze nie pokazuje (połączenia, płatności), to aplikacja
  opisuje i odsyła do aplikacji na telefonie

Demon działa jako usługa użytkownika `kmessaging-bridged.service`; aplikacja
uruchamia go, gdy nie odpowiada, i restartuje starszego, który został po
aktualizacji.

## Wersja rozwojowa (gałąź `dev`)

Gałąź `dev` buduje **kmessaging-dev**: ten sam pakiet z własną nazwą programu,
skrótem w menu i ikoną (plakietka DEV). Zastępuje `kmessaging` (te same
demony, dane i konta), więc przejście w jedną i drugą stronę to jedno
`pacman -U`. Odmianę wyznacza domyślna wartość opcji `KMESSAGING_DEV` w
`CMakeLists.txt` (ON na `dev`, OFF na `main`); `./build-local.sh` i `PKGBUILD`
idą za nią.

## Budowanie ręczne

Demon `whatevrd` z osobnego pakietu (AUR `whatevr-bin` albo `whatevr`), TDLib
(AUR `telegram-tdlib` albo ze źródeł jak w `docker/build-tdlib.sh`) i biblioteki KDE/Qt:

```fish
sudo pacman -S --needed qt6-base qt6-declarative qt6-multimedia qt6-multimedia-ffmpeg \
    kirigami knotifications kstatusnotifieritem kwindowsystem kdbusaddons prison \
    qqc2-desktop-style sonnet protobuf qt6-tools cmake extra-cmake-modules ninja gperf
paru -S telegram-tdlib
systemctl --user enable --now whatevrd.socket
```

```fish
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo -DCMAKE_INSTALL_PREFIX=/usr
cmake --build build
./build/bin/kmessaging
```

TDLib w innym miejscu: `-DTd_DIR=<prefiks>/lib/cmake/Td`; statycznie, jak w
pakietach wydania: `-DKMESSAGING_TDLIB_STATIC=ON`.

Bez instalacji wszystko działa poza powiadomieniami (KNotification potrzebuje
zainstalowanego `kmessaging.notifyrc`) i ikoną aplikacji.

## Tłumaczenia

Napisy w kodzie są po angielsku, a tłumaczenia leżą w `translations/` (Qt
Linguist, `.ts`) i są wkompilowane w program. Język wybiera się sam według
ustawień systemu. Dostępne: angielski i polski (`kmessaging_pl.ts`).

- odświeżenie plików `.ts` po zmianach w kodzie:
  `cmake --build build --target update_translations`
- nowy język: dopisz `translations/kmessaging_<kod>.ts` do `TS_FILES` w
  `CMakeLists.txt`, odśwież jak wyżej i przetłumacz w `linguist6`
- `kmessaging_en.ts` zawiera tylko angielskie formy liczby mnogiej

## Skróty i obsługa kart

| | |
| --- | --- |
| kliknięcie czatu na liście | otwiera go w nowej karcie (albo przełącza na kartę, w której już jest) |
| Ctrl+klik / środkowy przycisk na liście | otwiera czat obok czatów bieżącej karty |
| przeciągnięcie karty na inną kartę | łączy je w grupę; przy krawędzi karty: zmienia kolejność |
| środkowy przycisk na karcie | zamyka kartę |
| prawy przycisk na karcie | zamknij, zamknij inne, rozdziel grupę, połącz z inną kartą |
| Ctrl+W | zamyka aktywny czat grupy (albo kartę z jednym czatem) |
| Ctrl+Tab / Ctrl+Shift+Tab, Ctrl+PgDown / Ctrl+PgUp | następna / poprzednia karta |
| Ctrl+1 … Ctrl+8, Ctrl+9 | karta o numerze, ostatnia karta |
| Ctrl+B | zwija / rozwija listę czatów |
| Ctrl+N | nowy czat po numerze |
| Ctrl+, | ustawienia |
| Ctrl + kółko, Ctrl++ / Ctrl+− / Ctrl+0 | skala interfejsu |

## Przydatne

- `kmessaging --hidden`: start od razu w zasobniku (np. w autostarcie Plasmy)
- `whatevrd frontend`: lista frontendów; kmessaging rejestruje się przez wpis
  `X-Whatevr-Frontend=kmessaging` w pliku `.desktop`, więc demon może go
  uruchomić po kliknięciu powiadomienia, kiedy aplikacja jest zamknięta
- `WHATEVR_SOCKET=/ścieżka/do/gniazda`: inne gniazdo demona
- `KMESSAGING_VIDEO_ENCODER=nvenc|qsv|vaapi|x264`: zostawia tylko ten koder sprzętowy (programowy zostaje jako zapasowy)
- `KMESSAGING_START_DAEMON=1`: aplikacja sama uruchamia `whatevrd`, gdy żaden demon nie odpowiada (tak jak w AppImage)
- `tools/memprofile.fish`: pomiar pamięci (pusta Kirigami vs kmessaging, pmap, heaptrack)
- `QT_LOGGING_RULES="whatevr.*.debug=true"`: logi protokołu i widoków

## Budowa

| plik | rola |
| --- | --- |
| `src/client.*` | gniazdo, ramki (varint + protobuf), `hello`, żądania po nazwie, routing zdarzeń, uruchamianie dołączonego demona |
| `src/workspace.*` | karty, grupy, fokus, szkice (zapisywane w `~/.config/kmessaging/workspace.conf`); QML tylko to rysuje |
| `src/settings.*` | ustawienia (`~/.config/kmessaging/settings.conf`), rozmiary czcionek, kontrast kolorów, Ctrl+kółko |
| `src/emojimodel.*` | emotki: kategorie, wyszukiwanie, podpowiedzi, ostatnio używane |
| `src/outbox.*` | wysyłanie plików: zmniejszanie zdjęć, przeliczanie filmów (ffmpeg), kolejka, postęp |
| `assets/` | tła czatu i dane emotek (`emoji.json` z [emojibase](https://emojibase.dev), MIT, `assets/LICENSE.emojibase`) wkompilowane w program |
| `src/view.*` | widok demona jako `QAbstractListModel` (subskrypcja, upsert/remove, sortowanie po kluczu demona, `extend`) |
| `src/pbconvert.*` | refleksja protobuf ↔ `QVariantMap`, dzięki czemu QML czyta każdy wiersz i wywołuje każdą metodę bez ręcznego mapowania |
| `src/desktop.*` | KNotification, KStatusNotifierItem, plakietka, schowek, pliki |
| `qml/` | interfejs Kirigami |
| `proto/` | kopia `proto/` z whatevr (BSD-3-Clause, `proto/LICENSE.whatevr`), protokół 2 |
| `translations/` | tłumaczenia (Qt Linguist) |
| `packaging/`, `docker/` | pakiety Arch, Debian i AppImage (packaging/flatpak/ to stary manifest whatevr-kde, nie jest budowany) |

Przy aktualizacji whatevr do nowszej wersji wystarczy podmienić `proto/whatevr/v2/*.proto`.
W ramach protokołu 2 schemat tylko rośnie, więc stary frontend dalej działa z nowszym demonem.

## Zastrzeżenie

Kmessaging to nieoficjalny projekt, niezwiązany z WhatsApp, Telegramem ani
Meta i przez nie niewspierany. Z WhatsAppem, Messengerem i Instagramem łączy
się przez odtworzone (nieoficjalne) protokoły; używanie nieoficjalnych
klientów może naruszać regulaminy tych usług i grozić czasową lub stałą
blokadą konta.
Używasz na własne ryzyko.

## Licencja

GPL-3.0-or-later, patrz `LICENSE` (wydania do 0.2.0 były na BSD-3-Clause). Demon `kmessaging-bridged` (`bridged/`) jest na
licencji AGPL-3.0-or-later, jak konektory mautrix-meta, z którymi jest budowany. Dane emotek: emojibase (MIT) na bazie Unicode CLDR. Katalog `proto/` to kopia schematu z
[whatevr](https://github.com/codelif/whatevr) na tej samej licencji
(`proto/LICENSE.whatevr`).

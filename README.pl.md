# Kmessaging

[English](README.md) | **Polski**

![Kmessaging](docs/screenshot.png)

*Dwa czaty obok siebie w jednej karcie, dymki 3D, motyw Breeze Dark. Zrzuty z testowego, fałszywego konta (zmyślone czaty, bez prawdziwej usługi).*

| Pojedynczy czat | Ustawienia | Emotki |
|---|---|---|
| ![Pojedynczy czat](docs/screenshot-chat.png) | ![Ustawienia](docs/screenshot-settings.png) | ![Wybór emotek](docs/screenshot-emoji.png) |

Natywny komunikator dla KDE Plasma obsługujący kilka usług: **WhatsApp,
Telegram, Messenger, Instagram i Session** w jednej aplikacji Qt 6 + Kirigami (C++/QML),
bez silnika przeglądarki i bez serwera pośredniczącego. Każda usługa to
zakładka na lewej krawędzi z własną listą czatów; otwarte czaty ze wszystkich
dzielą karty i grupy po prawej.

- **WhatsApp** działa przez `kmessaging-bridged` (niżej), z konektorem
  [mautrix-whatsapp](https://github.com/mautrix/whatsapp) (whatsmeow), jako
  urządzenie połączone z telefonem. Do wersji 0.2 działał przez demona
  [whatevrd](https://github.com/codelif/whatevr).
- **Telegram** działa przez [TDLib](https://github.com/tdlib/td), oficjalną
  bibliotekę klienta Telegrama, wewnątrz aplikacji. Konto, baza i pliki leżą w
  `~/.local/share/kmessaging/telegram`.
- **Messenger i Instagram** też działają przez demona `kmessaging-bridged` (kod w
  `bridged/`, licencja AGPL-3.0): konektory mostka
  [mautrix-meta](https://github.com/mautrix/meta) (bridgev2) bez serwera
  Matrix; ich „strona Matrix” to lokalna baza, którą aplikacja czyta przez
  gniazdo uniksowe. Dane w `~/.local/share/kmessaging-bridged`.
- **Session** działa przez klienta z
  [libsession-util](https://github.com/session-foundation/libsession),
  wbudowanego w aplikację tak jak TDLib: nowe konto albo przywrócone z hasła
  odzyskiwania, rozmowy jeden na jeden z tekstem, zdjęciami, plikami,
  wiadomościami głosowymi, odpowiedziami i reakcjami, nowy czat po Session ID. Grupy i
  społeczności są na razie tylko do odczytu. Dane, zaszyfrowane, w
  `~/.local/share/kmessaging/session`. libsession-util jest budowany z
  przypiętego commita gałęzi `dev` (`packaging/libsession.sh`; CMake pobiera
  go sam) na systemowych libsodium, libvips, libheif, gnutls, ngtcp2 i
  libevent. Sieć to QUIC (UDP) do węzłów Session.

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

Dalsza część pliku opisuje to, co usługi mają wspólne, tak jak ma to WhatsApp.

## Co działa

- logowanie kodem QR (KDE Prison), automatyczne przejście do czatów po sparowaniu
- karty jak w przeglądarce: każdy otwarty czat ma swoją kartę; kolejność zmienia się przeciąganiem, a karta upuszczona na środek innej łączy się z nią w grupę
- grupy: kilka czatów obok siebie w jednej karcie (do 6), każdy z własną historią i polem wiadomości; siatka sama dobiera liczbę kolumn do szerokości okna; aktywny czat grupy ma ramkę
- lista czatów zwijana do kolumny awatarów (z licznikami nieprzeczytanych i kropką „pisze…”); w wąskim oknie zwija się sama
- ustawienia (przycisk z zębatką albo Ctrl+,): tło czatu (cztery wzory albo własny obraz – jako kafelki lub wypełnienie – z regulacją intensywności; wspólne albo osobne dla wybranej sieci), rozmiar tekstu w czacie, skala całego interfejsu, kolory moich i cudzych dymków (kolor tekstu, godzin i linków dobiera się sam pod kątem czytelności), zdjęcia nadawców przy dymkach jak w Adium (rozmówców albo też moje)
- skórki: własne kolory aplikacji niezależnie od kolorów pulpitu (siedem wbudowanych), razem z dymkami, tłem czatu i dźwiękiem; instaluje pliki `.kmskin` i schematy kolorów KDE (`.colors`), ma edytor własnych skórek (mikser każdego koloru, od razu widoczny w aplikacji) i zapisuje Twój wygląd do pliku ([docs/skins.md](docs/skins.md))
- emotki: animowane zbiory z 7TV jako osobna karta obok naklejek – zbiór Gadu-Gadu jednym kliknięciem, każdy inny po adresie; pobierane na Twój komputer, nie są częścią aplikacji. Wielkości emoji, bez dymka. W WhatsAppie i Telegramie idą jako animowana naklejka, w pozostałych sieciach jako GIF
- dźwięki powiadomień: sześć własnych, Twoje pliki, dźwięk systemowy albo żaden, osobno dla każdego komunikatora, jeśli chcesz
- skala interfejsu w locie: Ctrl + kółko myszy, Ctrl + plus / minus, Ctrl + 0
- sprawdzanie pisowni KDE (Sonnet): podkreślenia, poprawki i wybór języka w menu pod prawym przyciskiem; słowniki to pakiety hunspell (np. `hunspell-pl`, `hunspell-en_us`)
- emotki: okno wyboru z kategoriami i wyszukiwaniem po polsku i angielsku, ostatnio używane, dowolna emotka jako reakcja („+” w menu wiadomości)
- podpowiedzi emotek przy pisaniu: pasek nad polem wiadomości dla pisanego słowa („kocham” → 🥰😍…), a po dwukropku wyszukiwanie („:serce”, „:joy”); Tab wstawia, przy „:” także Enter i strzałki
- szkice wiadomości przetrwają zamknięcie aplikacji (po wylogowaniu są czyszczone); aplikacja startuje bez otwartych kart
- nowy czat (przycisk „+” albo Ctrl+N): z kontaktów albo po numerze telefonu
- lista czatów: nieprzeczytane, przypięte, wyciszone, „pisze…”, filtr osoby/grupy, archiwum, wyszukiwanie
- rozmowa: tekst z formatowaniem WhatsApp (`*pogrubienie*`, `_kursywa_`, `~przekreślenie~`, `` `kod` ``), linki, podgląd linków, odpowiedzi (cytaty), przekazane, wiadomości systemowe, separatory dni
- zdjęcia (miniatura → pobranie → pełny podgląd), filmy (odtwarzacz QtMultimedia, odtwarzanie strumieniowe w trakcie pobierania, przewijanie, pełny ekran), GIF-y, naklejki, albumy
- pliki: wysyłanie (spinacz, przeciągnij i upuść, Ctrl+V obrazka ze schowka), opcja „wyślij jako plik”, pobieranie, „Zapisz jako…”, „Pokaż w folderze”
- jakość wysyłanych zdjęć i filmów, jak w aplikacji na telefon: **Standardowa** (zdjęcia do 4 MP, filmy 720p), **HD** (12 MP, 1080p) albo **Oryginał** (pliki bez zmian, filmy tylko przepakowane do MP4); domyślna w ustawieniach, do zmiany przy każdej wysyłce. Zdjęcia idą jako JPEG, filmy jako H.264 + AAC w MP4 przez biblioteki FFmpeg (wbudowane w aplikację, bez programu ffmpeg), pierwszym działającym koderem sprzętowym (NVIDIA NVENC, AMD AMF, Intel Quick Sync, VA-API dla Intela i AMD), a bez nich przez x264; gdy koder odmówi przeliczenia pliku, bierze go następny; pliki mieszczące się w limicie idą bez zmian. Podczas przeliczania filmu widać pasek postępu z przyciskiem anulowania
- wiadomości głosowe i audio: odtwarzanie z falą dźwięku, znacznik „odsłuchano”
- reakcje: szybkie reakcje z menu, chipy pod dymkiem (kliknięcie swojej cofa ją)
- edycja wiadomości (menu albo strzałka w górę w pustym polu), usuwanie dla wszystkich
- ankiety i połączenia widać jako to, czym są (pytanie i odpowiedzi, „Połączenie przychodzące”); głosuje się i odbiera na telefonie
- „pisze…” w obie strony, potwierdzenia odczytu (✓ / ✓✓ / niebieskie ✓✓)
- powiadomienia KNotification z odpowiedzią bezpośrednio z powiadomienia (wyciszone czaty i ten na ekranie milczą)
- ikona w zasobniku (KStatusNotifierItem) z licznikiem nieprzeczytanych, plakietka na pasku zadań, zamknięcie okna chowa do zasobnika
- jedna instancja (KDBusService)
- interfejs po angielsku i po polsku, według języka systemu

## Czego (jeszcze) nie ma

- połączeń audio/wideo (konektory ich nie obsługują)
- statusów WhatsAppa, gwiazdek, usuwania wiadomości tylko u siebie, głosowania w ankietach, zarządzania członkami grup

## Pakiet Arch Linux (zalecane na Archu)

Jeden pakiet zawiera wszystko: `kmessaging-bridged`, TDLib i ten frontend.

```fish
cd packaging/arch
makepkg -siC
systemctl --user enable --now kmessaging-bridged   # opcjonalnie: aplikacja uruchamia go też sama
```

TDLib kompiluje się długo. Z `KMESSAGING_TDLIB_CACHE=~/.cache/kmessaging-tdlib
makepkg -siC` buduje się raz i potem jest brany z tego katalogu, dopóki nie
zmieni się `_tdcommit`. `./build-local.sh` robi to samo w `build-dist/cache/tdlib`.

Budowanie potrzebuje dostępu do sieci (moduły Go).

## Pakiety do wydania

`./build-local.sh` buduje wszystkie formaty do `dist/` (każdy z sumą `.sha256`),
`./release.sh v<wersja>` wysyła je jako wydanie na GitHubie, gdy są wszystkie i zgadzają się ich sumy:

| plik | dla kogo | jak powstaje |
|---|---|---|
| `kmessaging_<wersja>_amd64.deb` | Debian 13+, Ubuntu 25.04+ | Docker, Debian 13 (Qt 6.8, KF 6.13, glibc 2.41) |
| `Kmessaging-<wersja>-x86_64.AppImage` | inne dystrybucje z glibc ≥ 2.41 | Docker, Debian 13; Qt, KF i QML w środku |
| `kmessaging-<wersja>-1-x86_64.pkg.tar.zst` | Arch, CachyOS | `packaging/arch/PKGBUILD`: na Archu/CachyOS natywnie z pakietów systemowych, gdzie indziej Docker `archlinux:latest` |
| `Kmessaging-<wersja>-windows-x64-setup.exe`, `….zip` | Windows 10/11 x64 | Docker, MinGW i MSYS2 (obraz ma kilka GB i powstaje około godziny, raz) |

```fish
./build-local.sh                 # wszystko (Docker albo DOCKER=podman)
./build-local.sh deb appimage    # wybrane: deb, appimage, arch, windows
./build-local.sh arch            # na Archu/CachyOS bez Dockera, przyrostowo; ARCH_DOCKER=1 wymusza kontener
./build-local.sh arch-v3         # to samo jako …-x86_64_v3.pkg.tar.zst dla repozytoriów v3 CachyOS (tylko natywnie)
git push origin main v0.6.6
./release.sh v0.6.6              # wymaga gh (gh auth login); opis z docs/release-notes/v0.6.6.md
./release.sh v0.6.6 --niepelne   # bez pakietów, których brakuje w dist/
```

Natywny pakiet Arch powstaje dla `x86-64-v3` (Intel od Haswella, 4. generacji, i każdy AMD
Zen) niezależnie od `makepkg.conf`: w CachyOS `-march` to procesor budującego (znver4/znver5,
x86-64-v4 z AVX-512), a tak zbudowany pakiet nie ruszyłby na większości innych komputerów.
Plik wykonywalny jest oznaczony jako wymagający v3, a budowanie przerywa się, gdyby coś w nim
wymagało więcej. Budowanie w Dockerze zostaje przy ogólnym `x86-64` Archa.
`KMESSAGING_NATIVE_FLAGS=1` zostawia flagi systemowe. Brakujące zależności skrypt wypisuje jako polecenie `pacman`, sam nic nie instaluje.

Każdy pakiet zawiera też `kmessaging-bridged`. Pakiety .deb i Arch instalują go jako usługę
systemd użytkownika (`kmessaging-bridged.service`), którą uruchamia aplikacja; AppImage uruchamia
demona z siebie.

## Aktualizacje (Windows i AppImage)

Zainstalowana wersja Windows i AppImage aktualizują się same z wydań na GitHubie, domyślnie
włączone; wyłącza się je w Ustawieniach → Aktualizacje. Wersje stabilne przychodzą zawsze,
rozwojowe (wydania próbne, pliki `Kmessaging-dev-…`) tylko z opcją „Aktualizuj także do wersji
rozwojowych” (w wersji dev domyślnie włączoną). Instaluje się najnowsza z nich; gdy jest drugiej
odmiany, aplikacja przechodzi na nią (dev → stabilna albo z powrotem): konta przechodzą z nią
(poprzednie konta tej odmiany zostają obok jako `….before-<data>`), ustawienia są wspólne, a poprzednia instalacja zostaje usunięta. Nowa wersja pobiera się w tle i instaluje przy zamknięciu albo od razu
przyciskiem „Uruchom ponownie i zaktualizuj”. Pakiety .deb/Arch aktualizuje system, wersja
przenośna (zip) — ręcznie.

- **Windows**: instalator prosi o uprawnienia administratora i instaluje do Program Files
  (instalację per-użytkownik z 0.6 przenosi) razem z usługą `kmessaging-update`
  (`kmessaging-dev-update`), uruchamianą na żądanie jak usługi aktualizacji przeglądarek.
  Działa jako SYSTEM, więc aktualizacja nie pyta o UAC; sama sprawdza podpis i wersję,
  zanim uruchomi instalator po cichu (`/S /UPDATE`). Dziennik: `update-service.log` w folderze
  instalacji.
- **AppImage**: nowy plik pobiera się obok starego i podmienia go (folder musi być zapisywalny).

Każdy plik aktualizacji ma podpis Ed25519 (`<plik>.sig`), sprawdzany kluczem publicznym
wbudowanym w aplikację; bez ważnego podpisu nic się nie instaluje. Raz:

```fish
./packaging/update-key.sh        # klucz prywatny w ~/.config/kmessaging/update-ed25519.pem (zrób kopię!),
git add packaging/update-pubkey.txt   # publiczny w repozytorium, wbudowywany przy budowaniu
```

Potem `./release.sh` podpisuje AppImage i instalator sam. Aktualizacja przychodzi tylko
z wyższym numerem wersji, także dla wydań próbnych dev.

## Messenger i Instagram

- logowanie w aplikacji: Messenger loginem i hasłem (jak aplikacja iOS/Android)
  albo ciasteczkami z messenger.com / facebook.com; Instagram przez API
  Androida, ciasteczka albo stronę WWW. Meta może poprosić o potwierdzenie
  logowania. Przy ciasteczkach „Zaloguj się na stronie” otwiera stronę sieci w
  osobnym oknie (`kmessaging-weblogin`: QtWebEngine na Linuksie, WebView2 na
  Windows) i bierze je stamtąd; można je też wkleić z przeglądarki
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

Gałąź `dev` buduje **kmessaging-dev**, który instaluje się obok `kmessaging`:
własna nazwa programu, skrót w menu i ikona (plakietka DEV) oraz własny demon
`kmessaging-dev-bridged` (dane w `~/.local/share/kmessaging-dev-bridged`, więc
WhatsApp, Messenger i Instagram logują się w nim osobno). Telegram i Session też są osobne,
w `~/.local/share/kmessaging-dev` (przed 0.7.0 były wspólne), więc nowsza biblioteka w wersji
dev nie rusza baz stabilnej. Obie aplikacje dzielą ustawienia i nie działają naraz. Konta przenosi
z jednej do drugiej Ustawienia → Aktualizacje.
`./build-local.sh` buduje jej pakiet Arch, a `./build-local.sh appimage`
`Kmessaging-dev-<wersja>-x86_64.AppImage` w Dockerze (Debian 13), tak jak
stabilny AppImage. Odmianę wyznacza domyślna wartość opcji `KMESSAGING_DEV` w
`CMakeLists.txt` (ON na `dev`, OFF na `main`); `./build-local.sh` i `PKGBUILD`
idą za nią.

## Budowanie ręczne

Go (dla `kmessaging-bridged`), TDLib (AUR `telegram-tdlib` albo ze źródeł jak w
`docker/build-tdlib.sh`) i biblioteki KDE/Qt:

```fish
sudo pacman -S --needed qt6-base qt6-declarative qt6-webengine qt6-multimedia qt6-multimedia-ffmpeg \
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

TDLib w innym miejscu: `-DTd_DIR=<prefiks>/lib/cmake/Td`; statycznie, jak w
pakietach wydania: `-DKMESSAGING_TDLIB_STATIC=ON`.

Bez instalacji wszystko działa poza powiadomieniami (KNotification potrzebuje
zainstalowanego `kmessaging.notifyrc`) i ikoną aplikacji.

## Nowsze biblioteki a starsze wersje

Nowszy TDLib albo libsession zmienia postać swojej bazy i starsze już jej nie odczytają. Obok
bazy zapisany jest dzień najnowszej biblioteki, która z niej korzystała (`tdlib-day`,
`libsession-day`); starsza aplikacja takiej bazy nie otwiera. Przed zmianą baza jest kopiowana do
`before-update/<dzień>` (30 dni, dwie najnowsze kopie); zmiana nieudana lub przerwana jest cofana
z kopii, a starsza aplikacja (od 0.7.0) proponuje powrót do niej. Ustawienia → Pamięć → Migracja
baz danych: czy najpierw pytać (domyślnie nie).
Dzień w kodzie zmienia się razem z commitem biblioteki (`tools/update-protocols.sh`); nasza łatka
zmieniająca schemat libsession wymaga ręcznego podniesienia dnia.

Bazy mostków są kopiowane tylko do chwili połączenia: stara kopia stanu szyfrowania WhatsAppa nie
może później wrócić. Sieć, której bazy nie da się otworzyć, zostaje wyłączona, a pozostałe działają.

## Klucze w portfelu systemowym

Domyślnie wyłączone, tylko na Linuksie: Ustawienia → Pamięć → Ochrona trzyma klucze baz
Telegrama i Session w KWallet albo GNOME Keyring (Secret Service). Bez portfela bazy się
nie otworzą; nic wtedy nie jest usuwane, a aplikacja proponuje ponowną próbę. Pobrane pliki
i dane WhatsAppa, Messengera i Instagrama nie są objęte. Kmessaging 0.6.4 i starsze nie
otworzą tych baz, dopóki opcja jest włączona.

## Testy

Kod C++, który działa samodzielnie (podpisy aktualizacji, podglądy linków, albumy,
konwersja wideo…), ma testy w `tests/`: to osobny projekt, bez TDLib, libsession i KDE.

```fish
cmake -S tests -B build/tests -G Ninja -DKMESSAGING_TESTS_SANITIZE=ON
cmake --build build/tests
ctest --test-dir build/tests --output-on-failure
(cd bridged && go test -race ./...)
```

GitHub uruchamia jedne i drugie przy każdym pushu na `main` i `dev` (`.github/workflows/tests.yml`).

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
| Ctrl+N | nowy czat |
| Ctrl+Shift+1 … 9 | usługa według miejsca na pasku |
| Ctrl+, | ustawienia |
| Ctrl + kółko, Ctrl++ / Ctrl+− / Ctrl+0 | skala interfejsu |

## Przydatne

- `kmessaging --hidden`: start od razu w zasobniku (np. w autostarcie Plasmy)
- `KMESSAGING_BRIDGED_SOCKET=/ścieżka/do/gniazda`: inne gniazdo demona
- `kmessaging-bridged --debug`: szczegółowy dziennik demona (`journalctl --user -u kmessaging-bridged`)
- `KMESSAGING_VIDEO_ENCODER=nvenc|qsv|vaapi|x264`: zostawia tylko ten koder sprzętowy (programowy zostaje jako zapasowy)
- `tools/memprofile.fish`: pomiar pamięci (pusta Kirigami vs kmessaging, pmap, heaptrack)
- `tools/update-protocols.sh`: na czym stoją przypięte biblioteki protokołów (mostki z whatsmeow, TDLib, libsession) i co jest najnowsze; `bridges`, `tdlib`, `session` albo `all` je podnosi
- `QT_LOGGING_RULES="kmessaging.*.debug=true;whatevr.*.debug=true"`: logi protokołu i widoków

## Budowa

| plik | rola |
| --- | --- |
| `src/bridge/` | `kmessaging-bridged`: gniazdo (linie JSON), każda sieć jako usługa, jej wiersze w formacie aplikacji |
| `src/telegram/` | Telegram przez TDLib |
| `src/session/` | Session przez klienta libsession-util |
| `bridged/` | `kmessaging-bridged`, demon (Go, AGPL-3.0): konektory mautrix bridgev2 z lokalną stroną Matrix |
| `src/workspace.*` | karty, grupy, fokus, szkice (zapisywane w `~/.config/kmessaging/workspace.conf`); QML tylko to rysuje |
| `src/settings.*` | ustawienia (`~/.config/kmessaging/settings.conf`), rozmiary czcionek, kontrast kolorów, Ctrl+kółko |
| `src/emojimodel.*` | emotki: kategorie, wyszukiwanie, podpowiedzi, ostatnio używane |
| `src/outbox.*` | wysyłanie plików: zmniejszanie zdjęć, przeliczanie filmów (`media.*`), kolejka, postęp |
| `src/media.*` | biblioteki FFmpeg: badanie plików, przepakowanie i przeliczanie (kodery sprzętowe), naklejki WebM na WebP, fale wiadomości głosowych |
| `assets/` | tła czatu i dane emotek (`emoji.json` z [emojibase](https://emojibase.dev), MIT, `assets/LICENSE.emojibase`) oraz ikony (`assets/icons`, z zestawu [Nordic-Slot](https://github.com/L4ki/Slot-Plasma-Themes) autorstwa L4ki, GPL-3.0, przygotowane przez `tools/make-icons.py`) wkompilowane w program |
| `src/view.*` | widok demona jako `QAbstractListModel` (subskrypcja, upsert/remove, sortowanie po kluczu demona, `extend`) |
| `src/pbconvert.*` | refleksja protobuf ↔ `QVariantMap`, dzięki czemu QML czyta każdy wiersz i wywołuje każdą metodę bez ręcznego mapowania |
| `src/desktop.*` | KNotification, KStatusNotifierItem, plakietka, schowek, pliki |
| `qml/` | interfejs Kirigami |
| `proto/` | wiersze, które trzymają widoki, z protokołu whatevr (BSD-3-Clause, `proto/LICENSE.whatevr`) |
| `translations/` | tłumaczenia (Qt Linguist) |
| `packaging/`, `docker/` | pakiety Arch, Debian i AppImage (packaging/flatpak/ to stary manifest whatevr-kde, nie jest budowany) |

Konektory pochodzą z modułów Go (`bridged/go.mod`); aktualizacja to
`go get go.mau.fi/mautrix-whatsapp@main go.mau.fi/mautrix-meta@main` w `bridged/`.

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

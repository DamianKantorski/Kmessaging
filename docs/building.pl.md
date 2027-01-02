# Kmessaging: budowanie, pakiety, wnętrze

[English](building.md) | **Polski** · [README](../README.pl.md)

## Budowanie ręczne

Go (dla mostka, `bridged/`), TDLib (AUR `telegram-tdlib` albo ze źródeł jak w
`docker/build-tdlib.sh`) i biblioteki KDE/Qt:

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

TDLib w innym miejscu: `-DTd_DIR=<prefiks>/lib/cmake/Td`; statycznie, jak w
pakietach wydania: `-DKMESSAGING_TDLIB_STATIC=ON`.

Session (domyślnie włączony) potrzebuje `libsodium libvips libheif gnutls nettle
libngtcp2 libevent zstd` i pobiera libsession-util przy konfiguracji; pobraną wcześniej
kopię wskazuje `-DKMESSAGING_LIBSESSION_SOURCE=<katalog>` (z
`packaging/libsession.sh <katalog>`), a `-DKMESSAGING_SESSION=OFF` buduje bez Session.

Bez instalacji wszystko działa poza powiadomieniami (KNotification potrzebuje
zainstalowanego `kmessaging.notifyrc`) i ikoną aplikacji.

## Klucz aplikacji Telegrama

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

## Pakiet Arch Linux

Jeden pakiet zawiera wszystko: mostek, TDLib i ten frontend.

```fish
cd packaging/arch
makepkg -siC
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
| `kmessaging_<wersja>_amd64.deb` | Ubuntu 26.04 LTS i nowsze | Docker, Ubuntu 26.04 (Qt 6.10, KF 6.24, glibc 2.43) |
| `Kmessaging-<wersja>-x86_64.AppImage` | inne dystrybucje z glibc ≥ 2.43 | Docker, Ubuntu 26.04; Qt, KF i QML w środku |
| `kmessaging-<wersja>-1-x86_64.pkg.tar.zst` | Arch, CachyOS | `packaging/arch/PKGBUILD`: na Archu/CachyOS natywnie z pakietów systemowych, gdzie indziej Docker `archlinux:latest` |
| `Kmessaging-<wersja>-windows-x64-setup.exe`, `….zip` | Windows 10/11 x64 | Docker, MinGW i MSYS2 (obraz ma kilka GB i powstaje około godziny, raz) |

```fish
./build-local.sh                 # wszystko (Docker albo DOCKER=podman)
./build-local.sh deb appimage    # wybrane: deb, appimage, arch, windows
./build-local.sh arch            # na Archu/CachyOS bez Dockera, przyrostowo; ARCH_DOCKER=1 wymusza kontener
./build-local.sh arch-v3         # to samo jako …-x86_64_v3.pkg.tar.zst dla repozytoriów v3 CachyOS (tylko natywnie)
git push origin main v0.7.0
./release.sh v0.7.0              # wymaga gh (gh auth login); opis z docs/release-notes/v0.7.0.md
./release.sh v0.7.0 --niepelne   # bez pakietów, których brakuje w dist/
```

Natywny pakiet Arch powstaje dla `x86-64-v3` (Intel od Haswella, 4. generacji, i każdy AMD
Zen) niezależnie od `makepkg.conf`: w CachyOS `-march` to procesor budującego (znver4/znver5,
x86-64-v4 z AVX-512), a tak zbudowany pakiet nie ruszyłby na większości innych komputerów.
Plik wykonywalny jest oznaczony jako wymagający v3, a budowanie przerywa się, gdyby coś w nim
wymagało więcej. Budowanie w Dockerze zostaje przy ogólnym `x86-64` Archa.
`KMESSAGING_NATIVE_FLAGS=1` zostawia flagi systemowe. Brakujące zależności skrypt wypisuje jako polecenie `pacman`, sam nic nie instaluje.

Każdy pakiet zawiera też mostek do WhatsAppa, Messengera, Instagrama i Signala, bibliotekę, którą
ładuje aplikacja: `/usr/lib/<program>/libkmbridge.so`, na Windows `<program>-bridge.dll` obok
programu. Do 0.9 był osobnym demonem (`kmessaging-bridged`); jeśli jeszcze działa, aplikacja go zatrzyma.

## Aktualizacje

Zainstalowana wersja Windows i AppImage aktualizują się same z wydań na GitHubie, domyślnie
włączone; wyłącza się je w Ustawieniach → Aktualizacje. Wersje stabilne przychodzą zawsze,
rozwojowe (wydania próbne, pliki `Kmessaging-dev-…`) tylko z opcją „Aktualizuj także do wersji
rozwojowych” (w wersji dev domyślnie włączoną). Instaluje się najnowsza z nich; gdy jest drugiej
odmiany, aplikacja przechodzi na nią (dev → stabilna albo z powrotem): konta przechodzą z nią
(poprzednie konta tej odmiany zostają obok jako `….before-<data>`), ustawienia są wspólne, a poprzednia instalacja zostaje usunięta. Nowa wersja pobiera się w tle i instaluje przy zamknięciu albo od razu
przyciskiem „Uruchom ponownie i zaktualizuj”. Pakiety .deb i Arch czekają na kliknięcie i hasło
administratora.

- **Windows**: instalator prosi o uprawnienia administratora i instaluje do Program Files
  (instalację per-użytkownik z 0.6 przenosi) razem z usługą `kmessaging-update`
  (`kmessaging-dev-update`), uruchamianą na żądanie jak usługi aktualizacji przeglądarek.
  Działa jako SYSTEM, więc aktualizacja nie pyta o UAC; sama sprawdza podpis i wersję,
  zanim uruchomi instalator po cichu (`/S /UPDATE`). Dziennik: `update-service.log` w folderze
  instalacji.
- **Windows, przenośna**: zip rozpakowuje się w folderze aplikacji (musi być zapisywalny), a przy
  zamknięciu jego pliki zamieniają się miejscami ze starymi; te znikają przy następnym starcie.
  Gdy któregoś nie da się podmienić, zostają wszystkie stare. Kopie przenośne do 0.7.1 trzeba
  raz podmienić ręcznie.
- **AppImage**: nowy plik pobiera się obok starego i podmienia go (folder musi być zapisywalny).
- **.deb i Arch**: pakiet pobiera się do prywatnego folderu pamięci podręcznej aplikacji.
  „Zainstaluj…” uruchamia `/usr/lib/<program>/package-update` przez `pkexec`, który za każdym
  razem pyta o hasło (`share/polkit-1/actions/io.github.damiankantorski.<program>.policy`).
  Program pomocniczy kopiuje pakiet tam, gdzie pisze tylko root, sam sprawdza nazwę, wersję
  i podpis tej kopii i oddaje ją `apt-get install` albo `pacman -U`. Potem aplikacja uruchamia
  się ponownie. Pakiety stabilny i dev instalują
  się obok siebie, więc każdy trzyma się swojej odmiany. Pierwszą wersję, która to umie
  (0.8.0), trzeba zainstalować ręcznie.
- **Android**: paczka pobiera się do prywatnego folderu aplikacji (sama tylko przez Wi-Fi),
  a „Zainstaluj…” oddaje ją systemowi. System przyjmuje ją tylko z tym samym podpisem i za
  pierwszym razem pyta o zgodę. Stabilna i dev instalują się obok siebie, więc każda trzyma się
  swojej odmiany. Sklep Google Play nie pozwala aplikacjom aktualizować się samym: paczka dla
  niego musiałaby nie mieć tej funkcji i uprawnienia `REQUEST_INSTALL_PACKAGES`.

Każdy plik aktualizacji ma podpis Ed25519 (`<plik>.sig`; dla pakietu Arch `<plik>.ed25519`, bo pacman bierze `.sig` za podpis PGP), sprawdzany kluczem publicznym
wbudowanym w aplikację; bez ważnego podpisu nic się nie instaluje. Raz:

```fish
./packaging/update-key.sh        # klucz prywatny w ~/.config/kmessaging/update-ed25519.pem (zrób kopię!),
git add packaging/update-pubkey.txt   # publiczny w repozytorium, wbudowywany przy budowaniu
```

Paczka Androida ma jeszcze podpis samego Androida, zawsze tym samym kluczem. Raz:

```fish
./packaging/android-key.sh       # klucz w ~/.config/kmessaging/android (zrób kopię całego folderu!),
git add packaging/android-cert.txt    # skrót certyfikatu w repozytorium
```

Bez tego klucza nikt nie dostanie już aktualizacji: trzeba by odinstalować aplikację i zalogować
się od nowa. `./build-local.sh android` buduje paczkę i podpisuje ją (`android/sign.sh`).
Plik `lineage` pozwala telefonom z paczkami sprzed 0.11 przejść na ten klucz bez odinstalowania.

Potem `./release.sh` podpisuje AppImage, instalator, zip, .deb, pakiet Arch i paczkę Androida sam. Aktualizacja przychodzi tylko
z wyższym numerem wersji, także dla wydań próbnych dev.

## Wersja rozwojowa (gałąź `dev`)

Gałąź `dev` buduje **kmessaging-dev**, który instaluje się obok `kmessaging`:
własna nazwa programu, skrót w menu i ikona (plakietka DEV) oraz własne konta
mostka (dane w `~/.local/share/kmessaging-dev-bridged`, więc
WhatsApp, Messenger, Instagram i Signal logują się w nim osobno). Telegram i Session też są osobne,
w `~/.local/share/kmessaging-dev` (przed 0.7.0 były wspólne), więc nowsza biblioteka w wersji
dev nie rusza baz stabilnej. Obie aplikacje dzielą ustawienia i nie działają naraz. Konta przenosi
z jednej do drugiej Ustawienia → Aktualizacje.
`./build-local.sh` buduje jej pakiet Arch, a `./build-local.sh appimage`
`Kmessaging-dev-<wersja>-x86_64.AppImage` w Dockerze (Ubuntu 26.04), tak jak
stabilny AppImage. Odmianę wyznacza domyślna wartość opcji `KMESSAGING_DEV` w
`CMakeLists.txt` (ON na `dev`, OFF na `main`); `./build-local.sh` i `PKGBUILD`
idą za nią.

## Testy

Kod C++, który działa samodzielnie (podpisy aktualizacji, podglądy linków, albumy,
konwersja wideo…), ma testy w `tests/`: to osobny projekt, bez TDLib, libsession i KDE.

```fish
cmake -S tests -B build/tests -G Ninja -DKMESSAGING_TESTS_SANITIZE=ON
cmake --build build/tests
ctest --test-dir build/tests --output-on-failure
(cd bridged && go test -race ./... && go test ./internal/api)
# biblioteka tak, jak widzi ją aplikacja, razem z jej awariami
bridged/build-lib.sh /tmp/kmb/libkmbridge.so
cc -o /tmp/kmb/try bridged/test/library.c -Ibridged/cmd/libkmbridge
/tmp/kmb/try /tmp/kmb/libkmbridge.so /tmp/kmb/data
```

Kod klienta sieci (`src/bridge`, `src/view`) jest testowany z mostkiem, który
odgrywa test (`tests/support/`). Potrzebny jest Protobuf 32 lub nowszy; ze
starszym (Ubuntu 26.04) te testy są pomijane z ostrzeżeniem.

```fish
# linie i gałęzie, przez które przechodzą testy (clang): build/coverage/html
tests/coverage.sh
# losowe dane dla kodu, który czyta cudze treści (libFuzzer), po 60 s
tests/fuzz/run.sh 60
cd bridged && go test ./internal/mx -run '^$' -fuzz FuzzContent -fuzztime 60s
```

GitHub uruchamia to wszystko przy każdym pushu na `main` i `dev` (`.github/workflows/tests.yml`).

## Tłumaczenia

Napisy w kodzie są po angielsku, a tłumaczenia leżą w `translations/` (Qt
Linguist, `.ts`) i są wkompilowane w program. Język wybiera się sam według
ustawień systemu. Dostępne: angielski i polski (`kmessaging_pl.ts`).

- odświeżenie plików `.ts` po zmianach w kodzie:
  `cmake --build build --target update_translations`
- nowy język: dopisz `translations/kmessaging_<kod>.ts` do `TS_FILES` w
  `CMakeLists.txt`, odśwież jak wyżej i przetłumacz w `linguist6`
- `kmessaging_en.ts` zawiera tylko angielskie formy liczby mnogiej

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
i dane WhatsAppa, Messengera, Instagrama i Signala nie są objęte. Kmessaging 0.6.4 i starsze nie
otworzą tych baz, dopóki opcja jest włączona.

## Signal na prawdziwej sieci

`tests/signal-live.py` sprawdza Signala przez mostek dwoma kontami
[signal-cli](https://github.com/AsamK/signal-cli), bez telefonu: wiadomości, odpowiedzi, reakcje,
edycję, usuwanie, pliki, albumy, potwierdzenia, grupę. Potrzebuje dwóch wolnych numerów, które
rejestrujesz sam; skrypt mówi jak. Nie do CI.

## Przełączniki i narzędzia

- `kmessaging --hidden`: start od razu w zasobniku (np. w autostarcie Plasmy)
- `KMESSAGING_BRIDGE=/ścieżka/libkmbridge.so`: inna biblioteka mostka (tylko kmessaging-dev)
- `go run ./cmd/kmessaging-bridged --data <folder> --socket <ścieżka> --debug` w `bridged/`: mostek bez aplikacji, linie JSON na gnieździe
- Logi do zgłoszeń, po 2 MB i tyle samo wcześniejszych (`.1`): aplikacji w `~/.local/state/kmessaging/kmessaging.log`, mostka w jego katalogu danych, `daemon.log` (Windows: oba w `%LOCALAPPDATA%`). Awaria: `kmessaging.crash` obok logu aplikacji, po pokazaniu `.crash.last`
- `packaging/report-key.sh`: raz, para kluczy, dla której szyfruje „Zgłoś problem” w Ustawienia → O aplikacji (prywatny: `~/.config/kmessaging/report-key.pem`, zrób kopię; publiczny: `packaging/report-cert.pem`, zatwierdź go). Bez niego zgłoszenie można tylko zapisać do pliku
- `tools/open-report.sh zgłoszenie.txt`: otwiera zgłoszenie po numerze (z serwera, `report-server/`) albo plik z GitHuba lub e-maila (adres: `kAddress` w `src/bugreport.cpp`)
- `tools/report-viewer.py`: to samo w oknie, z listą zgłoszeń, wyszukiwaniem i filtrem błędów (wymaga `pyside6`); `--menu` dodaje je do menu programów
- `KMESSAGING_VIDEO_ENCODER=nvenc|qsv|vaapi|x264`: zostawia tylko ten koder sprzętowy (programowy zostaje jako zapasowy)
- `tools/memprofile.fish`: pomiar pamięci (pusta Kirigami vs kmessaging, pmap, heaptrack)
- `tools/update-protocols.sh`: na czym stoją przypięte biblioteki protokołów (mostki z whatsmeow, TDLib, libsession) i co jest najnowsze; `bridges`, `tdlib`, `session` albo `all` je podnosi
- `QT_LOGGING_RULES="kmessaging.*.debug=true;whatevr.*.debug=true"`: logi protokołu i widoków

## Budowa

| plik | rola |
| --- | --- |
| `src/bridge/` | biblioteka mostka (ładowana; pytania i odpowiedzi w JSON), każda sieć jako usługa, jej wiersze w formacie aplikacji; `olddaemon`: zatrzymanie demona z 0.9 |
| `src/crashwatch.*` | awarię zapisuje ginący proces, a pokazuje drugi (`qml/CrashWindow.qml`), który czeka na to uśpiony |
| `src/telegram/` | Telegram przez TDLib |
| `src/linked/` | czaty z kilku sieci połączone w jeden: usługa nad pozostałymi (`linkedchats`), ich wiadomości po kolei i bez luk (`merge`), plik z grupami (`groups`). Własnych wiadomości nie trzyma: są w bazach sieci |
| `src/session/` | Session przez klienta libsession-util |
| `bridged/` | mostek (Go, AGPL-3.0): konektory mautrix bridgev2 z lokalną stroną Matrix, jako biblioteka z czterema funkcjami C (`cmd/libkmbridge/kmbridge.h`: bajty i callback, więc użyje jej każdy frontend) |
| `src/workspace.*` | karty, grupy, fokus, szkice (zapisywane w `~/.config/kmessaging/workspace.conf`); QML tylko to rysuje |
| `src/settings.*` | ustawienia (`~/.config/kmessaging/settings.conf`), rozmiary czcionek, kontrast kolorów, Ctrl+kółko |
| `src/emojimodel.*` | emotki: kategorie, wyszukiwanie, podpowiedzi, ostatnio używane |
| `src/outbox.*` | wysyłanie plików: zmniejszanie zdjęć, przeliczanie filmów (`media.*`), kolejka, postęp |
| `src/media.*` | biblioteki FFmpeg: badanie plików, przepakowanie i przeliczanie (kodery sprzętowe), naklejki WebM na WebP, fale wiadomości głosowych |
| `assets/` | tła czatu i dane emotek (`emoji.json` z [emojibase](https://emojibase.dev), MIT, `assets/LICENSE.emojibase`) oraz ikony (`assets/icons`, z zestawu [Nordic-Slot](https://github.com/L4ki/Slot-Plasma-Themes) autorstwa L4ki, GPL-3.0, przygotowane przez `tools/make-icons.py`; ikona aplikacji, `assets/app`, narysowana do kompletu, we wszystkich postaciach z `tools/make-app-icon.py`) i emoji (`assets/emoji-font`, [Fluent UI Emoji](https://github.com/microsoft/fluentui-emoji) Microsoftu jako [czcionka](https://github.com/tetunori/fluent-emoji-webfont), MIT, `assets/LICENSE.fluentemoji`, przygotowane przez `tools/make-emoji-font.py`; od Qt 6.9), a dla Androida ozdobne litery (`assets/letters-font`, z [Noto](https://notofonts.github.io), OFL 1.1, `assets/LICENSE.noto`, przygotowane przez `tools/make-letters-font.sh`) wkompilowane w program |
| `src/links/` | pliki wysyłane jako link: Gofile jako gość (`filelinks`) i zabezpieczone archiwa .7z i .zip (`sealed`); `KMESSAGING_GOFILE_TEST=http://127.0.0.1:<port>`: zamiast niego własny serwer |
| `shaders/` | pył, w który rozsypuje się usuwany dymek (`qml/DustEffect.qml`); po zmianie `tools/bake-shaders.sh` (wymaga Qt Shader Tools), a plik `.qsb` trafia do repozytorium |
| `src/view.*` | widok demona jako `QAbstractListModel` (subskrypcja, upsert/remove, sortowanie po kluczu demona, `extend`) |
| `src/pbconvert.*` | refleksja protobuf ↔ `QVariantMap`, dzięki czemu QML czyta każdy wiersz i wywołuje każdą metodę bez ręcznego mapowania |
| `src/desktop.*` | KNotification, KStatusNotifierItem, plakietka, schowek, pliki |
| `qml/` | interfejs Kirigami |
| `proto/` | wiersze, które trzymają widoki, z protokołu whatevr (BSD-3-Clause, `proto/LICENSE.whatevr`) |
| `translations/` | tłumaczenia (Qt Linguist) |
| `packaging/`, `docker/` | pakiety Arch, Debian i AppImage (packaging/flatpak/ to stary manifest whatevr-kde, nie jest budowany) |

Konektory pochodzą z modułów Go (`bridged/go.mod`); aktualizacja to
`tools/update-protocols.sh bridges`.

Konektor Signala potrzebuje też jego własnej biblioteki, libsignal (Rust): `packaging/libsignal.sh`
buduje wersję, dla której jest napisany, własnym Rustem, raz do `build-dist/cache/libsignal`
(kilka minut; z narzędziami ok. 2 GB na dysku). Pakiety robią to same. Ręcznie mostek z Signalem to:

```fish
set -x SIGNAL_DIR (packaging/libsignal.sh build-dist/cache/libsignal | tail -1)
bridged/build-lib.sh build/bin/libkmbridge.so
```

Bez `SIGNAL_DIR` buduje się bez tej biblioteki i bez Signala.

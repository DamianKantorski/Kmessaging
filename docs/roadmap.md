# Plan

## 0.11: Android

Wersja na telefon z aktualizacjami z aplikacji i stałym kluczem podpisu, blokowanie osób, logowanie do WhatsAppa kodem,
starsze wiadomości przy przewijaniu. Wersja mobilna: [mobile.md](mobile.md).
Do sprawdzenia: cała noc w tle, blokowanie na prawdziwych kontach, kod na jednym telefonie z WhatsAppem.

0.11.1: awaria przy miniaturach zdjęć (`src/thumbnails.cpp`), całe obrazy w dymkach.
0.11.2: animacje na telefonie i w oknach (suwak szybkości), limity rozmiaru plików sieci, miniatury w cytatach,
duży pakiet testów (`tests/`, pokrycie i fuzzing w CI) i poprawki błędów, które znalazł.
Do sprawdzenia: nagranie HD na prawdziwym Instagramie, Gofile z nowego przycisku, głosówka na prawdziwych sieciach.

## 0.10: czaty łączone

Czaty tej samej osoby z różnych sieci jako jedna rozmowa (`src/linked/`), dłuższe przewijanie,
odstępy emotek Fluent, rozmiar ikon nad listą.
Mostek jako biblioteka w aplikacji zamiast demona, z małym API w C (`kmbridge.h`): pierwszy krok do
Androida. Dalej: próba na telefonie (jedna sieć, doba w tle), dopiero potem wydzielenie rdzenia C++.
Do sprawdzenia na prawdziwych kontach: łączenie z Telegramem i Session, wysyłka do każdej z sieci.
0.10.1: usuwany dymek rozpada się na cząsteczki (`shaders/`), ślady po usuniętych można ukryć.
0.10.2: pliki jako link przez Gofile (`src/links/`), wybór urządzeń dźwięku i podążanie za domyślnym (`src/audiodevices.*`).
0.10.3: poprawki dla Windows sprawdzone na prawdziwym Windows 11 (dymki powiadomień, `src/windowsstyle.h`).
0.10.4: aktualizacja na Windows przy zajętych plikach, okienko postępu (`src/update/progresswindow.cpp`).
0.10.5: wiadomość z mostków potwierdzana dopiero po zapisaniu (`PortalEventBuffer: 0` w `bridged/internal/api/network.go`).

## 0.9: Signal

Signal przez mautrix-signal i libsignal: logowanie kodem QR obok telefonu, albumy, głosówki w AAC.
Zgłaszanie błędów z aplikacji, zaszyfrowane, przez własny serwer (`report-server/`).
Do sprawdzenia: głosówki z iPhone'a na Windows, captcha Signala (aplikacja jej nie pokaże).

## 0.8: albumy, emotki, Ubuntu 26.04

Wysyłanie albumów we wszystkich sieciach, anulowanie wysyłania, kopiowanie zdjęć, emotki Fluent,
pakiety .deb i AppImage na Ubuntu 26.04 LTS, aktualizacje z aplikacji dla .deb, Archa i przenośnej
wersji Windows, strona „O aplikacji” i nowa ikona.
Do sprawdzenia: albumy u odbiorcy w WhatsAppie i Messengerze, aktualizacja wersji przenośnej
na prawdziwym Windows.

## 0.7: wygląd i bezpieczeństwo danych

Edytor skórek, tła dla sieci, nowe ikony, ponowne wysyłanie, klucze w portfelu systemowym, kopie
baz przed aktualizacją bibliotek, osobne konta wersji dev, testy C++ i CI.
Do sprawdzenia: portfel i ponowne wysyłanie na prawdziwym koncie
Telegrama i Session.

## 0.6 — wydana jako 0.6.1 (gałąź `main`): Windows, aktualizacje

Port na Windows 10 i 11 (x64, jeden statyczny .exe), aktualizacje Windows i AppImage z wydań na
GitHubie (podpisy Ed25519, usługa aktualizacji na Windows, przechodzenie między stabilną a dev),
wiadomości głosowe jak w Messengerze.

## 0.5 — wydana (gałąź `main`): albumy, reakcje w Session

Albumy i galeria we wszystkich usługach, reakcje i „usuń u wszystkich” na własnych urządzeniach
w Session (łatki libsession 0002 i 0003, do zgłoszenia jako PR), pakiet Arch zawsze x86-64-v3.

Session dalej (stan po 0.4: libsession-util z gałęzi `dev` ma cały klient, Kmessaging tłumaczy
jego rozmowy i wiadomości na wiersze widoków w `src/session/`):

- dalej: grupy i społeczności (gdy libsession je doda: `Group`/`Community` są jeszcze puste),
  „pisze…”, wiadomości znikające w interfejsie, prośby o wiadomość jako osobna lista
- reakcje: po przyjęciu łatki upstream znika; jeśli upstream zrobi je inaczej, trzeba
  przenieść tabelę `reactions`
- do pilnowania: libsession `dev` nie ma jeszcze wydania; commit przypięty w
  `packaging/libsession.sh`, aktualizacje świadomie
- sieć libsession to QUIC (UDP) do węzłów: zapora blokująca UDP albo jądro bez IPv6 może ją
  zatrzymać

## 0.4 — wydana (gałąź `main`): Session

Session przez klienta libsession-util, strona ustawień Pamięć, wybór emotek z klawiatury.
Do sprawdzenia: Session w pakietach .deb i AppImage (zbudowane, nie testowane na prawdziwej sieci),
HEIC na Debianie (dekoder HEVC dla libheif).

## 0.3 — wydana

WhatsApp przez `kmessaging-bridged` zamiast whatevrd, pakiet `kmessaging-dev` obok stabilnego,
„pisze…” w szyfrowanych czatach Messengera. Do sprawdzenia na prawdziwych kontach: WhatsApp
przez mostek, gwiazdki, „usuń u mnie”, obecność.

### Pierwotny plan

- **Session** ([libsession](https://github.com/session-foundation/libsession)): biblioteka w
  aplikacji, jak TDLib dla Telegrama (klasa usługi na wzór `TelegramClient`, własny wątek), jako
  kolejna usługa na pasku. Mniej kodu niż osobny demon: bez protokołu na gnieździe, usługi systemd
  i pilnowania wersji. Kmessaging jest już na GPL-3.0-or-later, więc libsession
  (GPL-3.0) można dołączyć wprost (mostek na AGPL zostaje osobnym programem).
  Najpierw rozpoznanie, ile sieci i logiki rozmów ma już libsession; potem pierwszy etap:
  konto z frazy odzyskiwania, rozmowy jeden na jeden, tekst i zdjęcia. Dalej grupy i społeczności.
  Wzorzec: oficjalny [session-desktop](https://github.com/session-foundation/session-desktop)
  (TypeScript, GPL-3.0; libsession przez `libsession_util_nodejs`). Libsession trzyma stan
  i kryptografię, a sieć jest w kliencie, i tę część przepisujemy na C++ według niego:
  - `ts/session/onions/`: ścieżki onion i wysyłanie przez nie (`onionPath.ts`, `onionSend.ts`, `onionv4.ts`)
  - `ts/session/apis/snode_api/`: rój konta (`getSwarmFor.ts`), odpytywanie (`swarmPolling.ts`),
    zapytania zbiorcze, wygasanie wiadomości
  - `ts/session/apis/seed_node_api/`: węzły startowe
  - `ts/session/apis/open_group_api/sogsv3/`: społeczności (SOGS v3)
  - `ts/receiver/`: odbiór i rozpakowanie wiadomości, konfiguracja do libsession

  Wersja klienta przypięta razem z odpowiadającą jej wersją libsession (jak commit TDLib).
  Najpierw sprawdzić, ile sieci ma już sama libsession-util (np. szyfrowanie zapytań onion),
  żeby nie przepisywać tego z TypeScriptu. Kod przeniesiony z session-desktop zachowuje ich
  informację o prawach autorskich.

## Do decyzji

- osoby aktywne (zielona kropka, filtr „Aktywni”): Telegram i WhatsApp bez przeszkód;
  Messenger i Instagram tylko przez poprawioną kopię mautrix-meta

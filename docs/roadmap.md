# Plan

## 0.5 (gałąź `dev`): Session dalej

Stan po 0.4: pierwszy etap działa na prawdziwej sieci (konto, rozmowy, zdjęcia, GIF-y). libsession-util z gałęzi `dev`
ma już cały klient (`session::client::Client`: baza SQLite, rozmowy, wiadomości, załączniki,
sieć przez onion requests), więc warstwy sieciowej z session-desktop nie trzeba przepisywać.
Kmessaging tylko tłumaczy jego rozmowy i wiadomości na wiersze widoków (`src/session/`).

- zrobione w 0.4: konto (nowe, z hasła odzyskiwania), rozmowy 1:1, tekst, zdjęcia (też HEIC), GIF-y, pliki, zdjęcia profilowe, odpowiedzi, usuwanie,
  przekazywanie, przypinanie, wyciszanie, powiadomienia, nowy czat po Session ID
- dalej: grupy i społeczności (gdy libsession je doda: `Group`/`Community` są jeszcze puste),
  „pisze…”, wiadomości znikające w interfejsie, prośby o wiadomość
  jako osobna lista
- reakcje: łatka `packaging/libsession/0002-reactions.patch` (opis PR obok); po przyjęciu upstream
  łatka znika, a jeśli upstream zrobi je inaczej, trzeba przenieść tabelę `reactions`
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

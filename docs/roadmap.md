# Plan

## 0.3 — wydana (gałąź `main`)

WhatsApp przez `kmessaging-bridged` zamiast whatevrd, pakiet `kmessaging-dev` obok stabilnego,
„pisze…” w szyfrowanych czatach Messengera. Do sprawdzenia na prawdziwych kontach: WhatsApp
przez mostek, gwiazdki, „usuń u mnie”, obecność.

## 0.4 (gałąź `dev`): Session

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

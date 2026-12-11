# Plan

## 0.3 (gałąź `dev`)

- WhatsApp przez `kmessaging-bridged` (mautrix-whatsapp) zamiast whatevrd — zrobione, do sprawdzenia na koncie
- pakiet `kmessaging-dev` obok `kmessaging`, z własnym demonem — zrobione
- „pisze…” w szyfrowanych czatach Messengera — zrobione, do sprawdzenia

## Po 0.3

- **Session** ([libsession](https://github.com/session-foundation/libsession)): biblioteka w
  aplikacji, jak TDLib dla Telegrama (klasa usługi na wzór `TelegramClient`, własny wątek), jako
  kolejna usługa na pasku. Mniej kodu niż osobny demon: bez protokołu na gnieździe, usługi systemd
  i pilnowania wersji. Jeśli libsession jest na GPL-3.0, Kmessaging przechodzi na GPL-3.0
  (mostek na AGPL zostaje osobnym programem).
  Najpierw rozpoznanie, ile sieci i logiki rozmów ma już libsession; potem pierwszy etap:
  konto z frazy odzyskiwania, rozmowy jeden na jeden, tekst i zdjęcia. Dalej grupy i społeczności.

## Do decyzji

- osoby aktywne (zielona kropka, filtr „Aktywni”): Telegram i WhatsApp bez przeszkód;
  Messenger i Instagram tylko przez poprawioną kopię mautrix-meta

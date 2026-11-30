# whatevr-kde

![whatevr-kde](docs/screenshot.png)

*Zrzut z testowego, fałszywego konta (mock demona whatevrd).*

Natywny klient WhatsApp dla KDE Plasma: Qt 6 + Kirigami (C++/QML), bez
przeglądarki. Cała komunikacja z WhatsApp to demon
[whatevrd](https://github.com/codelif/whatevr) (Go, whatsmeow), a to jest
tylko frontend łączący się z nim przez jego protokół (protobuf na gnieździe
uniksowym, `PROTOCOL.md` w repozytorium whatevr).

## Co działa

- logowanie kodem QR (KDE Prison), automatyczne przejście do czatów po sparowaniu
- nowy czat po numerze telefonu (przycisk „+” albo Ctrl+N; dziewięć cyfr bez kierunkowego = +48)
- lista czatów: nieprzeczytane, przypięte, wyciszone, „pisze…”, filtr osoby/grupy, archiwum, wyszukiwanie
- rozmowa: tekst z formatowaniem WhatsApp (`*pogrubienie*`, `_kursywa_`, `~przekreślenie~`, `` `kod` ``), linki, podgląd linków, odpowiedzi (cytaty), przekazane, wiadomości systemowe, separatory dni
- zdjęcia (miniatura → pobranie → pełny podgląd), filmy (odtwarzacz QtMultimedia, odtwarzanie strumieniowe w trakcie pobierania, przewijanie, pełny ekran), GIF-y, naklejki, albumy
- pliki: wysyłanie (spinacz, przeciągnij i upuść, Ctrl+V obrazka ze schowka), opcja „wyślij jako plik”, pobieranie, „Zapisz jako…”, „Pokaż w folderze”
- wiadomości głosowe i audio: odtwarzanie z falą dźwięku, znacznik „odsłuchano”
- reakcje: szybkie reakcje z menu, chipy pod dymkiem (kliknięcie swojej cofa ją)
- edycja wiadomości (menu albo strzałka w górę w pustym polu), usuwanie u siebie i dla wszystkich, gwiazdki
- „pisze…” w obie strony, potwierdzenia odczytu (✓ / ✓✓ / niebieskie ✓✓)
- powiadomienia KNotification z odpowiedzią bezpośrednio z powiadomienia; demon decyduje, co zasługuje na powiadomienie (wyciszenia, otwarty czat), a jego własne powiadomienia są wtedy wyłączone
- ikona w zasobniku (KStatusNotifierItem) z licznikiem nieprzeczytanych, plakietka na pasku zadań, zamknięcie okna chowa do zasobnika
- jedna instancja (KDBusService), obsługa linków `whatevr://`

## Czego (jeszcze) nie ma

- połączeń audio/wideo (whatevrd ich nie obsługuje)
- historii dalej niż 256 wiadomości wstecz w jednym oknie czatu (limit widoku demona; starsze można znaleźć przez wyszukiwanie)
- tworzenia grup, zarządzania członkami, statusów, ankiet (ankiety i inne nieobsługiwane typy pokazują się jako jednolinijkowy opis)
- tłumaczeń: interfejs jest po polsku, napisy są wpisane bezpośrednio

## Wymagania

Demon `whatevrd` (pakiet AUR `whatevr-bin` albo `whatevr`) i biblioteki KDE/Qt:

```fish
sudo pacman -S --needed qt6-base qt6-declarative qt6-multimedia qt6-multimedia-ffmpeg \
    kirigami knotifications kstatusnotifieritem kwindowsystem kdbusaddons prison \
    qqc2-desktop-style protobuf cmake extra-cmake-modules ninja
systemctl --user enable --now whatevrd.socket
```

## Instalacja jako pakiet (zalecane)

```fish
cd packaging/arch
makepkg -si
```

## Budowanie ręczne

```fish
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo -DCMAKE_INSTALL_PREFIX=/usr
cmake --build build
./build/bin/whatevr-kde
```

Bez instalacji wszystko działa poza powiadomieniami (KNotification potrzebuje
zainstalowanego `whatevr-kde.notifyrc`) i ikoną aplikacji.

## Przydatne

- `whatevr-kde --hidden`: start od razu w zasobniku (np. w autostarcie Plasmy)
- `whatevrd frontend`: lista frontendów; whatevr-kde rejestruje się przez wpis
  `X-Whatevr-Frontend=whatevr-kde` w pliku `.desktop`, więc demon może go
  uruchomić po kliknięciu powiadomienia, kiedy aplikacja jest zamknięta
- `WHATEVR_SOCKET=/ścieżka/do/gniazda`: inne gniazdo demona
- `QT_LOGGING_RULES="whatevr.*.debug=true"`: logi protokołu i widoków

## Budowa

| plik | rola |
| --- | --- |
| `src/client.*` | gniazdo, ramki (varint + protobuf), `hello`, żądania po nazwie, routing zdarzeń |
| `src/view.*` | widok demona jako `QAbstractListModel` (subskrypcja, upsert/remove, sortowanie po kluczu demona, `extend`) |
| `src/pbconvert.*` | refleksja protobuf ↔ `QVariantMap`, dzięki czemu QML czyta każdy wiersz i wywołuje każdą metodę bez ręcznego mapowania |
| `src/desktop.*` | KNotification, KStatusNotifierItem, plakietka, schowek, pliki |
| `qml/` | interfejs Kirigami |
| `proto/` | kopia `proto/` z whatevr (BSD-3-Clause, `proto/LICENSE.whatevr`), protokół 2 |

Przy aktualizacji whatevr do nowszej wersji wystarczy podmienić `proto/whatevr/v2/*.proto`.
W ramach protokołu 2 schemat tylko rośnie, więc stary frontend dalej działa z nowszym demonem.

## Zastrzeżenie

whatevr-kde to nieoficjalny projekt, niezwiązany z WhatsApp ani Meta i przez
nie niewspierany. Korzysta z niego demon whatevrd, który łączy się z WhatsApp
przez odtworzony (nieoficjalny) protokół; używanie nieoficjalnych klientów może
naruszać regulamin WhatsApp i grozić czasową lub stałą blokadą konta.
Używasz na własne ryzyko.

## Licencja

BSD-3-Clause, patrz `LICENSE`. Katalog `proto/` to kopia schematu z
[whatevr](https://github.com/codelif/whatevr) na tej samej licencji
(`proto/LICENSE.whatevr`).

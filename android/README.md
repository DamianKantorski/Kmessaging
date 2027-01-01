# Kmessaging na Androidzie

Pełna aplikacja z `src/` i `qml/`, z częścią w Javie (`app/java`) i z mostkiem jako biblioteką. Po co i co dalej:
[docs/mobile.md](../docs/mobile.md). Wszystko, co pobrane i zbudowane, trafia do `build-dist/android`, poza repozytorium
(ok. 31 GB; narzędzia Google na ich licencjach).

```bash
docker build -t kmessaging-build:android -f docker/Dockerfile.android docker
android/in.sh android/sdk.sh                        # raz: SDK, NDK, emulator, obraz systemu
for p in qt openssl protobuf kde ffmpeg tdlib signal; do android/in.sh android/deps.sh x86_64 $p; done   # raz, ok. 10 minut
android/in.sh android/build.sh x86_64               # dla emulatora; arm64-v8a: dla telefonów (i dla nich deps.sh); za pierwszym razem dłużej, przez biblioteki Session
```

Wynik: `build-dist/android/kmessaging-<procesor>.apk`, podpisany kluczem tego komputera, do prób, nie do rozdawania.
Paczka do wydania: `./build-local.sh android` (`build.sh` i `sign.sh --dist`), podpisana stałym kluczem z `packaging/android-key.sh`.
Telefon, który ma już paczkę z tym kluczem, przyjmie tylko takie: próbną też trzeba podpisać (`android/sign.sh arm64-v8a`).

## Emulator

```bash
KM_DEBUGGABLE=1 android/in.sh android/build.sh x86_64
android/emulator.sh start
android/emulator.sh adb install -r "$PWD/build-dist/android/kmessaging-x86_64.apk"
android/emulator.sh adb shell am start -n io.github.damiankantorski.kmessaging.dev/io.github.damiankantorski.kmessaging.KmActivity \
    -e extraenvvars "$(printf 'KMESSAGING_BRIDGED_DEMO=1\tQSG_RHI_BACKEND=vulkan' | base64 -w0)"
android/emulator.sh shot ekran.png
android/emulator.sh stop
```

- `KM_DEBUGGABLE=1`: bez tego Qt nie przyjmuje zmiennych, więc nie ma sieci Demo.
- `QSG_RHI_BACKEND=vulkan`: programowy OpenGL emulatora rysuje połowę każdego prostokąta. To jego błąd, nie aplikacji.

## Co jest gdzie

| Plik | Rola |
|---|---|
| `app/java/…/KmActivity.java` | okno Qt; czat z powiadomienia |
| `app/java/…/KmService.java` | usługa w tle; gdy aplikacji nie ma, uruchamia jej rdzeń bez okna |
| `app/java/…/CoreService.java` | ten rdzeń (`--hidden`): wszystkie sieci i powiadomienia |
| `app/java/…/Parts.java`, `HandoverActivity.java` | otwarcie aplikacji, gdy rdzeń bez okna działa: kończy go i zaczyna od nowa |
| `app/java/…/UpdateReceiver.java` | aktualizacja pobrana przez aplikację, oddana systemowi |
| `app/java/…/BootReceiver.java` | start po włączeniu telefonu i po aktualizacji |
| `app/java/…/Native.java` | to, o co prosi C++ (`src/androidplatform.cpp`): klucze w Keystore, pliki, powiadomienia |
| `app/java/…/LoginActivity.java` | strona logowania sieci w systemowym WebView |
| `app/java/…/RestartActivity.java` | uruchamia aplikację od nowa, gdy system zabrał jej okno |
| `check-libs.py` | sprawdza, czy po usunięciu nieużywanych bibliotek pakiet jest kompletny (woła go `build.sh`) |
| `own-names.sh` | osobne nazwy funkcji w GnuTLS (Session), które ma też OpenSSL |
| `qml/Phone/` | wygląd telefonu: styl Qt Quick Controls `Kmessaging.Phone`, kontrolki Material w kolorach skórki, rozmiary pod palec; `Theme.qml` to kolory i czcionka Kirigami |
| `trial/` | próba z etapu 1: sam mostek (`android/in.sh android/trial/build.sh`), z serwerem `push-server.py` |

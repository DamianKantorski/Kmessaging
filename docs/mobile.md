# Wersja mobilna: Android i Ubuntu Touch

Stan na 1.01.2027: etapy 1–4 zrobione, sprawdzone na prawdziwych telefonach (Samsung, Oppo); Android wychodzi z 0.11.0. Zostaje snap.

## Co się przenosi

| Część | Rozmiar | Na telefonie |
|---|---|---|
| Mostek w Go (WhatsApp, Messenger, Instagram, Signal) | 7 tys. linii | bez zmian w kodzie; potrzebne kompilatory C i Rusta dla arm64 (sqlite, webp, libsignal) |
| Rdzeń w C++ (sieci, czaty łączone, wysyłanie, media) | ok. 10 tys. z 29 tys. linii | tak; do wydzielenia z tego, co należy do pulpitu |
| Dymki, czat, listy w QML | większość z 12,6 tys. linii | tak, po dopasowaniu do dotyku |
| Okno główne, ustawienia, edytor skórek | 7 plików z osobnymi oknami | nowy układ: jedna kolumna, strony zamiast okien |
| Zasobnik, powiadomienia, portfel, autostart, aktualizacje, logowanie w przeglądarce | 9 plików C++ | osobna wersja dla każdego systemu |

## Android

- Qt 6 z Androidem od wersji 9; do budowania SDK, NDK i JDK 21.
- **Praca w tle to największe ryzyko.** Nie mamy serwera, który budziłby telefon, więc połączenia musi
  trzymać usługa pierwszoplanowa ze stałym powiadomieniem. Typ `dataSync` ma limit 6 godzin na dobę;
  zostają `remoteMessaging` (opisany jako przenoszenie wiadomości między urządzeniami) i `specialUse`
  (w Google Play oceniany ręcznie). Producenci telefonów i tak ubijają takie usługi.
- **Telegram** (TDLib) może dostawać powiadomienia push, ale przez Google; pozostałe sieci muszą być połączone.
- **Instalowanie spoza Play:** Google zapowiada na 2027 na całym świecie wymóg rejestracji autora.
  Jest darmowe konto o ograniczonym zasięgu, droga dla zaawansowanych i `adb`, bez zmian.
- Logowanie do Messengera i Instagrama: systemowy WebView zamiast QtWebEngine.

## Ubuntu Touch

- Paczki **click** z Qt 6 odpadają na razie: w 24.04-2 Qt 6 jest eksperymentalne i bez gwarancji,
  że aplikacja ruszy na następnej wersji. Stabilne ma być w 26.04-1.0.
- **Snap, postanowione:** wersje dla Ubuntu będą rozprowadzane przez snap. Niesie własne Qt i Kirigami,
  a OpenStore dostaje obsługę snapów. Na telefon ten sam pakiet, tylko dla arm64. Do sprawdzenia: przyspieszenie grafiki
  (sterowniki hybris), klawiatura ekranowa, schowek w Waylandzie.
- System usypia aplikacje w tle. Czy usługa w snapie temu umknie, pokaże dopiero telefon.

## Etapy

1. **Mostek na telefonie z Androidem.** Mała aplikacja bez wyglądu: sam mostek, sieć demo, potem jedna
   prawdziwa, doba w tle. Mierzymy pamięć, baterię i czy wiadomości przychodzą po nocy.
   *Koniec etapu: decyzja, czy Android ma sens bez powiadomień push.*
   W emulatorze zrobione (niżej), zostaje prawdziwy telefon.
2. **Wygląd mobilny na komputerze.** *(zrobione)* Uruchamiany przełącznikiem `--mobile` w oknie wielkości telefonu:
   lista czatów, czat, ustawienia jako strony; przytrzymanie zamiast prawego przycisku.
   Wspólny dla obu systemów, nie wymaga telefonu.
3. *(zrobione)* **Wydzielenie rdzenia** do biblioteki bez Qt Widgets i bez bibliotek KDE; za interfejsami
   powiadomienia, klucze, logowanie w przeglądarce, aktualizacje. Wersje na komputer działają jak dotąd.
4. *(zrobione bez aparatu, wyniki niżej)* **Android:** pełna aplikacja (TDLib, libsession, FFmpeg, libsignal dla arm64), powiadomienia,
   klucze w Keystore, wybór plików i aparat, podpisany APK.
5. **Snap:** najpierw Ubuntu na komputerze (maszyna testowa), potem arm64 i Ubuntu Touch.

Etapy 1 i 2 są niezależne. Etap 3 ma sens dopiero po nich.

## Wyniki etapu 1 w emulatorze (31.12.2026)

Android 16 bez usług Google, `android/trial`, sieć demo i serwer udający sieć:

- Mostek buduje się dla x86_64 i arm64 **bez zmian w kodzie** (44–47 MB, bez Signala) i startuje w 0,2 s.
  WhatsApp odpowiada aż do kodu QR.
- Usługa typu `specialUse`, ekran zgaszony, głęboki sen: połączenie żyje, wiadomości przychodzą od razu,
  ok. 50 MB pamięci.
- Przetrwała zamknięcie z listy ostatnich i najgorszy koszyk uśpienia z oszczędzaniem baterii.
  Zabity proces system wznowił sam w kilka sekund, konto zostało.
- Po utracie Wi-Fi w głębokim śnie system nie szuka sieci, dopóki się nie obudzi; potem połączenie wraca
  w kilkanaście sekund. To dotyczy każdej aplikacji.

Czego emulator nie pokaże: baterii, usypiania procesora, ubijania aplikacji przez producentów telefonów
ani pełnej doby. Wersja arm64 tylko się buduje, nie była uruchomiona. Do zrobienia: Signal
(libsignal dla Androida), start po włączeniu telefonu.

## Wyniki etapu 4 w emulatorze (31.12.2026)

Android 16, sieć demo, `android/build.sh`:

- Aplikacja uruchamia się z Telegramem, WhatsAppem, Messengerem, Instagramem i Signalem. Lista, czat, wysyłanie tekstu
  i zdjęć z systemowego wyboru plików, menu po przytrzymaniu, ustawienia, skórki oraz jasny i ciemny motyw działają.
- Telegram łączy się i pokazuje kod QR, strona logowania Messengera otwiera się w WebView. Na żadne prawdziwe konto
  nikt się nie logował.
- Powiadomienia z odpowiadaniem przychodzą, gdy aplikacja jest schowana; stuknięcie otwiera czat, także przy starcie od zera.
- Po zamknięciu z listy ostatnich zostaje ten sam proces z rdzeniem, tylko bez okna (`KmActivity.onDestroy`); wcześniej Qt
  go kończyło, system brał to za awarię i wznawiał usługę coraz później, a otwarcie w tej chwili zawieszało się.
  Gdy proces zabije system, a także po włączeniu telefonu i po aktualizacji, usługa po 3 s uruchamia rdzeń aplikacji bez okna
  (jak `--hidden` na komputerze): wszystkie sieci, także Telegram i Session, powiadamiają i przyjmują odpowiedzi.
- Aplikacja raz prosi o zgodę na działanie w tle bez ograniczeń baterii; potem jest to w Ustawieniach, Wiadomości.
- Bez okna aplikacja zajmuje ok. 120 MB (sieć demo).
- Qt startuje w procesie tylko raz, więc otwarcie aplikacji kończy rdzeń bez okna (bazy zamknięte) i zaczyna proces
  od nowa; samo przejęcie to ok. 0,1 s. Dwa rdzenie nigdy nie mają tych samych baz.
- Nagranie głosu: Qt na Androidzie nie ma Opusa i zapisuje FLAC; przekodowujemy je sami. Demo głosu nie przyjmuje,
  więc samo wysłanie nie jest sprawdzone.

- Session: libsession buduje na Androida wszystkie swoje biblioteki sama. W emulatorze konto zakłada się i zostaje
  po ponownym uruchomieniu (bez sieci), a osobna próba bez konta pobrała listę węzłów z prawdziwej sieci.
- Wygląd: jedna wielkość tekstu, 16 sp, czyli taka jak w systemie (`AndroidPlatform::followTextSize`), i z niej odstępy; zmieniona w ustawieniach telefonu
  działa od razu. Przyciski nie zabierają polu fokusu, więc klawiatura zostaje po „Wyślij”. Ustawienia i edytor skórek mają układ telefonu.
- Próba na Galaxy A34 (Android 16, 120 Hz, 01.01.2027): 93–95% klatek na czas; otwarcie czatu ok. 0,2 s. Wolne było tworzenie
  wszystkiego naraz (menu i okna czatu: `OnDemand.qml`, strony ustawień: `PageLoader`), dekodowanie naklejek w głównym wątku
  (`src/movingpicture.cpp`) i kolory skórki rozsyłane po jednym (`Theme.qml`).
- libvpx musi pytać procesor o możliwości (`--enable-runtime-cpu-detect`), inaczej na telefonach bez i8mm pada przy naklejkach WebM.
- Paczka wydania zachowuje się inaczej niż debugowalna: system ukrywa przed nią `/proc` jej drugiego procesu.
- Filmy przed wysłaniem koduje koder telefonu (MediaCodec przez FFmpeg), a gdy odmówi, x264.
- Zdjęcia HEIC (z iPhone'a i wielu aparatów) czyta dekoder Androida, przez wtyczkę obrazów Qt (`src/androidheif.cpp`),
  więc działają w każdej sieci, a przy wysyłaniu zamieniają się na JPEG. Własnego dekodera HEVC nie niesiemy: patenty.

- Po zalogowaniu mostek pobiera ok. 250 ostatnich wiadomości z każdego czatu; starsze dociąga po 50, gdy przewinąć czat
  do początku (`bridged/internal/api/older.go`). WhatsApp prosi o nie telefon, więc musi on być włączony.

- Nazwy i zdjęcia osób z Instagrama i Messengera mostek odświeża po otwarciu czatu, raz na dobę (`fresh.go`);
  WhatsApp i Signal same mówią o zmianach.

Czego nie ma: robienia zdjęć aparatem,
sprawdzania pisowni, podpisu wydania i aktualizacji.
Pakiet ma 255 MB, bo biblioteki są w nim nieskompresowane (system ładuje je prosto z pliku); nieużywane części Qt
zostają poza nim (`android/app/build.gradle.in`). Wersja arm64 się buduje,
ale nie była uruchomiona.

## Źródła

- [UBports: zmiany dla twórców aplikacji w 24.04-2.0](https://forums.ubports.com/topic/12474/changes-in-ubuntu-touch-24.04-2.0-for-app-developers)
- [UBports: Q&A 191, snapy w OpenStore](https://ubports.com/blog/ubports-news-1/ubuntu-touch-q-a-191-3999)
- [Qt: przygotowanie środowiska dla Androida](https://doc.qt.io/qt-6/android-configure-dev-environment.html)
- [Android: typy usług pierwszoplanowych](https://developer.android.com/develop/background-work/services/fgs/service-types) i [ich limity](https://developer.android.com/develop/background-work/services/fgs/timeout)
- [Android: weryfikacja twórców](https://developer.android.com/developer-verification/guides)

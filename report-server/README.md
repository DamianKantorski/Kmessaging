# Serwer zgłoszeń

Aplikacja (Ustawienia → O aplikacji → „Zgłoś problem”) wysyła tu zgłoszenie jednym kliknięciem.
`worker.js` to mała funkcja w Cloudflare Workers: sprawdza rozmiar i limity, a potem zapisuje
zgłoszenie w prywatnym repozytorium na GitHubie. Nie może go przeczytać, bo jest zaszyfrowane
kluczem z `packaging/report-key.sh`. Token do repozytorium zna tylko serwer, nie aplikacja.

Limity: 2 MB na zgłoszenie, 3 na minutę z jednego adresu (w przybliżeniu), 50 dziennie łącznie.

## Uruchomienie (raz)

Potrzebne: `gh` (zalogowane), Node.js z npm i darmowe konto na cloudflare.com.

1. Prywatne repozytorium na zgłoszenia:

       report-server/setup-repo.sh

2. Token GitHuba: Settings → Developer settings → Fine-grained tokens → Generate new token.
   Tylko repozytorium `kmessaging-reports`, uprawnienie **Contents: Read and write**, nic więcej.
   Token z datą ważności trzeba przed nią wymienić (krok 3), inaczej wysyłanie przestanie działać.

3. Serwer. Skrypt otworzy logowanie do Cloudflare, za pierwszym razem zapyta o nazwę adresu
   `….workers.dev`, a na końcu o token (wkleja się go w terminalu, nie zapisuje w pliku):

       report-server/deploy.sh

   Wymiana tokenu: `report-server/deploy.sh --token`.

4. Adres z kroku 3, z `/report` na końcu, do `packaging/report-server.txt`, na przykład
   `https://kmessaging-reports.NAZWA.workers.dev/report`. Potem commit i nowe pakiety.
   Bez tego pliku aplikacja ma tylko GitHuba i e-mail.

## Odbieranie

Każde zgłoszenie zakłada w prywatnym repozytorium issue z numerem, a GitHub przysyła o nim e-mail
(gdy repozytorium jest obserwowane). Otwarcie:

    tools/open-report.sh 20261226-1a2b3c4d

## Testy

    node --test report-server/

Wyłączenie wszystkiego naraz, na przykład przy nadużyciach: `npx wrangler@4 delete --cwd report-server`.
Aplikacja powie wtedy, że się nie udało, i podpowie GitHuba albo e-mail.

# Flatpak / Flathub

| plik | co to |
|---|---|
| `io.github.damiankantorski.whatevr-kde.yml` | manifest (KDE 6.11): protobuf, demon `whatevrd`, słowniki hunspell, aplikacja |
| `whatevrd-go-sources.json` | moduły Go demona z sumami kontrolnymi; Flathub buduje bez sieci |
| `go-sources.py` | generuje powyższą listę |
| `build-local.sh` | buduje i instaluje paczkę z tego katalogu roboczego zamiast z tagu |

Identyfikator `io.github.damiankantorski.whatevr-kde` odpowiada repozytorium
`github.com/damiankantorski/whatevr-kde` (Flathub sprawdza, czy istnieje).
Opis do sklepu: `packaging/io.github.damiankantorski.whatevr-kde.metainfo.xml`.

## Lokalnie

```fish
flatpak install --user flathub org.kde.Sdk//6.11 org.kde.Platform//6.11 \
    org.freedesktop.Sdk.Extension.golang//25.08 org.flatpak.Builder
packaging/flatpak/build-local.sh
flatpak run io.github.damiankantorski.whatevr-kde
```

Sprawdzenie zgodnie z regułami Flathuba:

```fish
cd packaging/flatpak
flatpak run --command=flatpak-builder-lint org.flatpak.Builder manifest io.github.damiankantorski.whatevr-kde.yml
flatpak run --command=flatpak-builder-lint org.flatpak.Builder repo .build/repo   # po build-local.sh z --repo
```

## Zgłoszenie na Flathub

1. Wypchnij kod i tag wydania (manifest buduje z tagu `v<wersja>` i jego commita):
   `git push origin main v0.5.0`
2. Zrób fork https://github.com/flathub/flathub i sklonuj gałąź `new-pr`:
   `git clone --branch=new-pr git@github.com:<ty>/flathub.git`
3. W nowej gałęzi skopiuj do głównego katalogu `io.github.damiankantorski.whatevr-kde.yml`
   i `whatevrd-go-sources.json`, zrób commit i push.
4. Otwórz pull request do gałęzi **`new-pr`** (nie `master`) w `flathub/flathub`,
   tytuł: `Add io.github.damiankantorski.whatevr-kde`, i wypełnij listę kontrolną z opisu PR.
5. Recenzenci uruchamiają testowe budowanie komentarzem `bot, build`. Po akceptacji
   Flathub tworzy repozytorium `flathub/io.github.damiankantorski.whatevr-kde`,
   w którym utrzymujesz manifest dalej; kolejne wydania to PR-y do niego.
6. Po publikacji zweryfikuj aplikację na flathub.org (logowanie przez GitHub),
   żeby dostała znaczek „zweryfikowana”.

## Nowa wersja demona

1. Zmień w manifeście adres i `sha256` archiwum whatevr oraz `main.version`.
2. Zbuduj demona raz z pustym `GOMODCACHE` i wygeneruj listę modułów:

   ```fish
   set -x GOMODCACHE /tmp/gomc
   go -C whatevr-<wersja>/whatevrd build -tags sqlite_fts5 ./cmd/whatevrd
   packaging/flatpak/go-sources.py /tmp/gomc > packaging/flatpak/whatevrd-go-sources.json
   ```

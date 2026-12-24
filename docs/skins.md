# Skins

A skin gives Kmessaging its own colours, whatever the desktop's colour scheme
is, and may bring bubble colours, a chat background and a notification sound.
Settings → Skins: pick one, install a file, or save the current look as a
skin.

"Make a skin from this one…" opens an editor: a mixer for each colour, a
picture of the app where a click chooses the colour of a part, and the app
itself in the new colours at once. Nothing is kept until it is saved under a
name; the new skin keeps the background and the sound of the one it began
with. A skin of your own can be changed the same way ("Edit this skin…"), and
"Save my look as a skin…" makes a file of the one worn, to give to others.

Two kinds of files can be installed:

- **`.colors`**, a KDE colour scheme as it is (System Settings → Colours, or
  store.kde.org);
- **`.kmskin`**, a ZIP with `skin.json` and the files it names.

A skin is data only. Files other than JSON, `.colors`, pictures (PNG, JPEG,
WebP), sounds (OGG, Opus, MP3, WAV, FLAC, M4A) and TXT/MD are left out when it
is installed, so are those in subfolders; at most 40 files and 40 MB.

## skin.json

```json
{
  "format": 1,
  "name": "Ocean",
  "author": "Somebody",
  "version": "1.0",
  "description": "Shown when the pointer rests on the skin",
  "colors": {
    "window": "#10202c",
    "view": "#0b1720",
    "text": "#e4eef4",
    "accent": "#2fa8c9"
  },
  "bubbles": { "own": "#1d5a70", "other": "#1a2c38", "style": "flat", "rounding": 1.25, "tilt": 0 },
  "background": { "image": "waves.jpg", "tile": false, "opacity": 0.6 },
  "sound": "wave.ogg"
}
```

Only `format`, `name` and `colors` are needed. A skin whose name (or `id`, if
given) matches an installed one replaces it.

| Key | Meaning |
|---|---|
| `colors` | the colours below, or the name of a `.colors` file in the ZIP for full control |
| `bubbles.own`, `.other` | bubble colours; left out: worked out from the scheme. Text on them turns black or white by itself |
| `bubbles.style` | `flat` or `3d` |
| `bubbles.rounding` | 0.2 (square) to 1.25 (round) |
| `bubbles.tilt` | scattered bubbles, up to so many degrees (0–30) |
| `background.image` | a picture in the ZIP; or `background.builtin`: `none`, `blekitny`, `mietowy`, `grafitowy`, `gory` |
| `background.tile`, `.opacity` | repeat the picture; 0.1 to 1 |
| `sound` | a file in the ZIP, or one of the app's: `drop`, `bell`, `chord`, `knock`, `glass`, `spark` |

What `bubbles`, `background` and `sound` leave out stays as the user has it.
A skin's background is the common one: a network given a background of its own
(Settings → Appearance) keeps it.

`colors` needs `window` (panels and chats), `view` (text fields, lists in menus), `text` and
`accent` (selection, buttons in use). The rest is worked out from these unless
given: `button`, `header`, `dim` (less important text), `accentText` (on the
accent), `link`, `positive`, `neutral`, `negative`. All as `#rrggbb`.

## Packing

```sh
zip ocean.kmskin skin.json waves.jpg wave.ogg
```

Installed skins are in `~/.local/share/kmessaging/skins/` (on Windows
`%APPDATA%\kmessaging\skins`).

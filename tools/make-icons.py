#!/usr/bin/env python3
"""The app's own icons (assets/icons), taken from the Nordic-Slot-Dark-Icons theme.

  tools/make-icons.py <unpacked Nordic-Slot-Dark-Icons folder> [Breeze folder]

Only what the app, Kirigami and the desktop style ask for, in two themes built
into the program (CMakeLists.txt): kmessaging-dark, light lines for dark
colours, as the theme is, and kmessaging-light, the same with dark lines. What
the theme has under another name is named below; the few it lacks altogether
are taken from Breeze (/usr/share/icons/breeze), which is not in the Windows
program: a name in neither is an icon missing there, said at the end. Run
again after using a new icon name.
"""
import glob, os, re, shutil, sys

SRC = sys.argv[1] if len(sys.argv) > 1 else sys.exit(__doc__)
BREEZE = sys.argv[2] if len(sys.argv) > 2 else "/usr/share/icons/breeze"
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, "assets", "icons")
TEXT = {"kmessaging-dark": "#eeeeec", "kmessaging-light": "#232629"}

# asked for -> the theme's own name
ALIAS = {
    "animal-symbolic": "emoji-nature-symbolic",
    "audio-input-microphone": "audio-input-microphone-symbolic",
    "flag-symbolic": "emoji-flags-symbolic",
    "food-symbolic": "emoji-food-symbolic",
    "games-highscores-symbolic": "emoji-activities-symbolic",
    "headphones-symbolic": "emoji-objects-symbolic",
    "love-symbolic": "emoji-symbols-symbolic",
    "preferences-desktop-emoticons-symbolic": "emoji-people-symbolic",
    "system-log-in": "user-identity",
    "user-symbolic": "emoji-body-symbolic",
    "view-list-icons-symbolic": "view-list-icons",
    "data-error": "emblem-error",
    "data-information": "emblem-information",
    "data-success": "emblem-success",
    "data-warning": "emblem-warning",
    "edit-delete-remove-symbolic": "edit-delete-remove",
    "help-contextual-symbolic": "help-contextual",
    "open-link-symbolic": "open-link",
    "overflow-menu-symbolic": "overflow-menu",
}
# the theme has these, but not as the app means them (its update-none is a
# tray icon at rest, greyed out)
INSTEAD = {"update-none": "system-software-update", "preferences-system-users": "system-users"}
# the coloured drawings are for the settings' categories (and the rail's About) only: a small button
# asks for one too on a scaled screen (22 px at 150%), and would turn from a
# line drawing into a picture there
COLOURED = {"help-about", "tools-check-spelling", "system-run", "preferences-system-users", "update-none"}
# asked for by the frameworks (Kirigami, qqc2-desktop-style, Sonnet, Qt's menus)
FRAMEWORKS = """
application-exit application-exit-symbolic application-menu application-menu-symbolic arrow-down arrow-left
arrow-right arrow-up checkmark collapse-all configure dialog-cancel dialog-close dialog-error dialog-information
dialog-ok dialog-ok-apply dialog-password dialog-positive dialog-question dialog-warning document-open
document-open-folder document-revert document-save document-save-all document-save-as edit-clear edit-clear-all
edit-clear-locationbar-ltr edit-clear-locationbar-rtl edit-copy edit-copy-symbolic edit-cut edit-cut-symbolic
edit-delete edit-delete-symbolic edit-find edit-paste edit-paste-symbolic edit-redo edit-redo-symbolic
edit-select-all edit-select-all-symbolic edit-undo edit-undo-symbolic emblem-error emblem-information
emblem-success emblem-warning expand-all go-down go-down-symbolic go-home go-next go-next-symbolic
go-next-symbolic-rtl go-previous go-previous-symbolic go-previous-symbolic-rtl go-up go-up-symbolic handle-sort
help-contents help-contextual link-symbolic list-add list-add-symbolic list-remove list-remove-symbolic open-link
overflow-menu overflow-menu-left overflow-menu-right password-show-off password-show-on process-working-symbolic
sidebar-collapse-right sidebar-expand-right group data-error data-information data-success data-warning
edit-delete-remove-symbolic folder-sync go-next-rtl-symbolic help-contextual-symbolic open-link-symbolic
open-link-symbolic-rtl overflow-menu-symbolic system-search-symbolic tag-symbolic tools-check-spelling view-hidden view-visible view-list-details
view-list-icons window-close window-close-symbolic window-minimize window-maximize window-restore folder user-home
""".split()

# the networks' own marks, for the rail (assets/networks, :/networks)
NETWORKS = {"whatsapp": "whatsapp", "telegram": "telegram", "messenger": "fbmessenger", "instagram": "instagram",
            "signal": "org.signal.Signal", "session": "session-messenger"}

# folder in ours -> the theme's folders it is filled from, in this order
SIZES = {
    "22": ["actions/22", "panel/22", "status/scalable/32", "emblems/scalable", "places/16", "devices/symbolic"],
    "16": ["actions/16", "panel/16", "status/scalable/16", "places/16"],
    "symbolic": ["actions/symbolic", "status/symbolic", "devices/symbolic", "places/symbolic", "categories/symbolic",
                 "emblems/symbolic", "apps/symbolic", "mimetypes/symbolic"],
    "scalable": ["apps/scalable", "emblems/scalable", "places/scalable", "devices/scalable", "mimetypes/scalable",
                 "categories/scalable", "status/scalable/512"],
}
BIG = 40_000   # a drawing with pictures or filters inside: only when there is no other


def used():
    """names in the app's own code: any quoted word that is one of the theme's or an alias"""
    known = set(ALIAS) | set(INSTEAD)
    for _, _, files in os.walk(SRC):
        known.update(f[:-4] for f in files if f.endswith(".svg"))
    text = "".join(open(f, encoding="utf-8").read()
                   for pattern in ("qml/*.qml", "qml/*.js", "src/*.cpp", "src/*/*.cpp", "src/*.h")
                   for f in glob.glob(os.path.join(ROOT, pattern)))
    one_word = {"download", "configure", "search", "favorite", "help", "group", "notifications", "pin", "smartphone", "user"}
    names = {w for w in re.findall(r'"([a-z][a-z0-9]*(?:-[a-z0-9]+)*)"', text) if w in known and ("-" in w or w in one_word)}
    # a button's icon by any name, so that one nobody has is noticed
    for line in re.findall(r"(?:icon\.name|iconName|fromTheme)\W[^\n]*", text):
        names.update(re.findall(r'"([a-z][a-z0-9]*(?:-[a-z0-9]+)+)"', line))
    return names


def find(name, folders):
    for d in folders:
        p = os.path.join(SRC, d, name + ".svg")
        # (never out of the theme, whatever a link says)
        if os.path.isfile(p) and os.path.realpath(p).startswith(os.path.realpath(SRC) + os.sep):
            return p


def from_breeze(name):
    """the size a button takes, else the nearest"""
    for d in ("actions/22", "actions/16", "status/22", "status/16", "actions/symbolic", "actions/24", "places/22"):
        p = os.path.join(BREEZE, d, name + ".svg")
        if os.path.isfile(p):
            return {"22": clean(open(p, encoding="utf-8").read())}
    return {}


def clean(svg):
    if re.search(r"<script|<foreignObject|\son\w+=|href=\"(?!#|data:image)", svg, re.I):
        return None
    svg = re.sub(r"<!--.*?-->|<\?xml.*?\?>|<!DOCTYPE.*?>|<metadata.*?</metadata>", "", svg, flags=re.S)
    svg = re.sub(r">\s+<", "><", svg).strip() + "\n"
    return re.sub(r"[ \t]+$", "", svg, flags=re.M)


def coloured(svg, text):
    svg = re.sub(r"(\.ColorScheme-Text\s*\{\s*color:\s*)#[0-9a-fA-F]{3,6}", r"\g<1>" + text, svg)
    if text != TEXT["kmessaging-dark"] and "ColorScheme-Text" not in svg:
        # drawn in the light line colour outright
        svg = re.sub(r"#(eeeeec|dfdfdf|eff0f1|fcfcfc|d3dae3|e5e9f0)\b", text, svg, flags=re.I)
    return svg


shutil.rmtree(OUT, ignore_errors=True)
missing, borrowed, total = [], [], 0
for name in sorted(used() | set(FRAMEWORKS)):
    files = {}
    for size, folders in SIZES.items():
        p = find(INSTEAD.get(name, name), folders) or (find(ALIAS[name], folders) if name in ALIAS else None)
        if p and (svg := clean(open(p, encoding="utf-8").read())):
            files[size] = svg
    if name == "preferences-system-users":
        files = {"scalable": files["scalable"]}
    elif "22" in files and name not in COLOURED:
        files.pop("scalable", None)
    if len(files) > 1:
        small = {k: v for k, v in files.items() if len(v) < BIG}
        files = small or files
    if files.get("16") and files.get("16") == files.get("22"):
        del files["16"]
    if not files:
        files = from_breeze(name)
        (borrowed if files else missing).append(name)
    for size, svg in files.items():
        for theme, text in TEXT.items():
            path = os.path.join(OUT, theme, size, name + ".svg")
            os.makedirs(os.path.dirname(path), exist_ok=True)
            out = coloured(svg, text)
            total += len(out)
            with open(path, "w", encoding="utf-8") as f:
                f.write(out)

for theme in TEXT:
    dirs = [s for s in SIZES if os.path.isdir(os.path.join(OUT, theme, s))]
    with open(os.path.join(OUT, theme, "index.theme"), "w") as f:
        f.write(f"[Icon Theme]\nName={theme}\nComment=Kmessaging's icons, from Nordic-Slot-Dark-Icons\n"
                f"Inherits={'breeze-dark' if theme.endswith('dark') else 'breeze'},hicolor\nFollowsColorScheme=true\n"
                f"Directories={','.join(dirs)}\n")
        for s in dirs:
            f.write(f"\n[{s}]\nContext=Actions\n")
            # (ranges without gaps: Qt and KDE then choose alike for sizes
            # in between)
            size, low, high = {"16": (16, 8, 18), "22": (22, 19, 31), "symbolic": (16, 8, 512),
                               "scalable": (48, 32, 512)}[s]
            f.write(f"Size={size}\nMinSize={low}\nMaxSize={high}\nType=Scalable\n")
networks = os.path.join(ROOT, "assets", "networks")
os.makedirs(networks, exist_ok=True)
# (linked.svg, for chats linked across networks, is our own: it stays)
for name, theirs in NETWORKS.items():
    svg = clean(open(find(theirs, ["apps/scalable"]), encoding="utf-8").read())
    with open(os.path.join(networks, name + ".svg"), "w", encoding="utf-8") as f:
        f.write(svg)

print(f"{total // 1024} KB; from Breeze: {' '.join(borrowed) or 'none'}; "
      f"nowhere: {' '.join(missing) or 'none'}")

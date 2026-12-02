#!/bin/sh
# Builds and installs the Flatpak (user installation) from this working tree
# instead of the release tag the manifest names:
#
#   packaging/flatpak/build-local.sh
#   flatpak run io.github.damiankantorski.whatevr-kde
#
# Needs flatpak-builder and, once: flatpak install --user flathub
#   org.kde.Sdk//6.11 org.kde.Platform//6.11 org.freedesktop.Sdk.Extension.golang//25.08
set -eu
here=$(cd "$(dirname "$0")" && pwd)
id=io.github.damiankantorski.whatevr-kde
work=${WORK:-$here/.build}
mkdir -p "$work"
# the app's source: this tree, not the tag
python3 - "$here/$id.yml" "$work/$id.yml" "$here/../.." <<'PY'
import sys, re
src, dst, tree = sys.argv[1:]
text = open(src).read()
text = re.sub(r"      - type: git\n        url: https://github.com/DamianKantorski/whatevr-kde.git\n(        .*\n)*",
              f"      - type: dir\n        path: {tree}\n        skip: [build, .git, packaging/flatpak/.build, packaging/arch/src, packaging/arch/pkg]\n",
              text)
open(dst, "w").write(text)
PY
cp "$here/whatevrd-go-sources.json" "$work/"
cd "$work"
# FLATPAK_INSTALL=0: only build into repo/ (build-local.sh in the root bundles it)
install=--install
[ "${FLATPAK_INSTALL:-1}" = 0 ] && install=
flatpak-builder --user $install --repo=repo --force-clean --ccache --install-deps-from=flathub build "$id.yml"

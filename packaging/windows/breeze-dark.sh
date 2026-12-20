#!/usr/bin/env bash
# Breeze Dark again, with the names that are links dark too (mail-message,
# edit-undo-symbolic, edit-copy-symbolic... which Kirigami and the text
# context menu ask for): build-static.sh's list took, for such a name, the
# light file the link points to (qrcAlias resolves links to their target).
# Here each one gets the dark copy of its target instead, where there is one.
#
# A layer of its own after build-static.sh's (docker/Dockerfile.windows), so
# that fixing this did not rebuild FFmpeg, Qt Multimedia and the rest; with
# the next change to build-static.sh this goes into it.
#
#   packaging/windows/breeze-dark.sh [prefix]
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
# build-static.sh's functions and settings (each of its parts is already
# stamped done in the image: nothing is built again)
# shellcheck source=build-static.sh
source "$HERE/build-static.sh" "${1:-/opt/kmstatic}"
done_ breeze-dark-links && exit 0

breeze_dark_resource() { # <breeze-icons source>
    local src=$1
    cat > "$src/icons/dark-qrc.awk" <<'AWK'
# each name once, the dark copy where there is one; a name that is a link is
# resolved by qrcAlias to the light file it points to: the dark copy of that
# file instead, when there is one
/<file alias=/ {
    match($0, /alias="[^"]*"/); a = substr($0, RSTART + 7, RLENGTH - 8)
    match($0, />[^<]*</); p = substr($0, RSTART + 1, RLENGTH - 2)
    if (p ~ /\/icons-dark\//) {
        dark[a] = p
        r = p; sub(/.*\/icons-dark\//, "", r); darkRel[r] = p
    } else if (!(a in light)) {
        light[a] = p
    }
    next
}
END {
    print "<!DOCTYPE RCC><RCC version=\"1.0\">"; print "<qresource>"
    for (a in light) if (!(a in dark)) {
        r = light[a]; sub(/.*\/icons\//, "", r)
        printf "<file alias=\"%s\">%s</file>\n", a, ((r in darkRel) ? darkRel[r] : light[a])
    }
    for (a in dark) printf "<file alias=\"%s\">%s</file>\n", a, dark[a]
    print "</qresource>"; print "</RCC>"
}
AWK
    cat >> "$src/icons/CMakeLists.txt" <<'CMAKE'

# Kmessaging (static Windows build): breeze-dark in the library as well
if(WITH_ICONS_LIBRARY)
    set(RESOURCE_FILE_DARK ${CMAKE_CURRENT_BINARY_DIR}/breeze-icons-dark.qrc)
    add_custom_command(OUTPUT ${RESOURCE_FILE_DARK}
        COMMAND awk -f ${CMAKE_CURRENT_SOURCE_DIR}/dark-qrc.awk ${RESOURCE_FILE}.dark.dummy > ${RESOURCE_FILE_DARK}
        DEPENDS ${RESOURCE_FILE} ${CMAKE_CURRENT_SOURCE_DIR}/dark-qrc.awk)
    qt_add_big_resources(kbreezeicons_dark_SRCS ${RESOURCE_FILE_DARK} OPTIONS --root /icons/breeze-dark)
    target_sources(KF6BreezeIcons PRIVATE ${kbreezeicons_dark_SRCS})
endif()
CMAKE
    sed -i 's/^\(\s*\)Q_INIT_RESOURCE(breeze_icons);/&\n\1Q_INIT_RESOURCE(breeze_icons_dark);/' "$src/icons/breezeicons.cpp"
    grep -q 'Q_INIT_RESOURCE(breeze_icons_dark)' "$src/icons/breezeicons.cpp"
}

rm -f "$PREFIX/.done-kf-breeze-icons"
build_kf breeze-icons e1e6d57c1d6c0552c6fff61caff02af857ea46d65c37e9c370b68e6c6dbe15e3 \
    -DWITH_ICON_GENERATION=OFF -DSKIP_INSTALL_ICONS=ON -DWITH_ICONS_LIBRARY=ON \
    -DKF6_HOST_TOOLING="$PREFIX/host/bin"
stamp breeze-dark-links
log "Breeze Dark: gotowe"

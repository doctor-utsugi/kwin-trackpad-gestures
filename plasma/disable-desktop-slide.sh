#!/usr/bin/env bash
# Plasma's desktop view slides the new activity's desktop in on its own, which
# plays a second slide after the effect's. Plasma loads a shell package from the
# user's data dir before the system one, so this keeps a copy of the system shell
# with that animation switched off. Run again after Plasma upgrades (the upgrade hook does).
# Pass --remove to delete the copy and go back to the stock shell.
set -euo pipefail

name=org.kde.plasma.desktop
src=/usr/share/plasma/shells/$name
dst="${XDG_DATA_HOME:-$HOME/.local/share}/plasma/shells/$name"
stamp="$dst/.activityslide-built-for"
# Bump when the patch changes, so existing copies get redone.
patch_revision=2

if [[ "${1:-}" == "--remove" ]]; then
    rm -rf "$dst"
    echo "Removed $dst; restart plasmashell to use the stock shell."
    exit 0
fi

# The copy is redone whenever any file of the system shell changes.
version="$(cd "$src" && find . -type f -print0 | sort -z | xargs -0 sha256sum | sha256sum | cut -d' ' -f1) r$patch_revision"
if [[ -f "$stamp" && "$(cat "$stamp")" == "$version" ]]; then
    exit 0
fi

rm -rf "$dst"
mkdir -p "$(dirname "$dst")"
cp -r "$src" "$dst"

# Take the branch Plasma uses for the first containment: anchored in place, no slide.
qml="$dst/contents/views/Desktop.qml"
old='if (internal.oldContainment !== null && internal.oldContainment !== containment) {'
if [[ "$(grep -cF "$old" "$qml")" -ne 1 ]]; then
    rm -rf "$dst"
    echo "The containment switch in Desktop.qml changed; not patching it" >&2
    exit 1
fi
text="$(cat "$qml"; echo .)"
text="${text%.}"
printf '%s' "${text/"$old"/'if (false) { // activityslide: the KWin effect does the slide'}" > "$qml"

echo "$version" > "$stamp"
echo "Plasma's desktop switch animation disabled; restart plasmashell to apply."

#!/usr/bin/env bash
# Run by the package manager after it changes packages. KWin refuses or crashes
# on effects built against another version, so rebuild whenever KWin changes.
# Also refreshes the user's copy of the Plasma desktop shell when Plasma changes.
set -uo pipefail

dir=/usr/local/lib/kwin-trackpad-gestures
repo="$(cat "$dir/repo" 2>/dev/null)" || exit 0
source "$dir/distro.sh"

owner="$(stat -c %U "$repo")"
owner_home="$(getent passwd "$owner" | cut -d: -f6)"
if [[ -x "$repo/plasma/disable-desktop-slide.sh" && -d "$owner_home/.local/share/plasma/shells/org.kde.plasma.desktop" ]]; then
    runuser -u "$owner" -- env HOME="$owner_home" "$repo/plasma/disable-desktop-slide.sh" || true
fi

built_for="$(cat "$dir/built-for" 2>/dev/null)"
current="$(kwin_version "$(detect_pm)" 2>/dev/null)" || exit 0

[[ "$current" == "$built_for" ]] && exit 0
[[ -x "$repo/install.sh" ]] || exit 0

echo "kwin-trackpad-gestures: KWin changed ($built_for -> $current), rebuilding"
if ! "$repo/install.sh"; then
    echo "kwin-trackpad-gestures: rebuild failed, removing the plugin so KWin doesn't load a stale build" >&2
    xargs -r rm -f < "$dir/plugin"
fi
exit 0

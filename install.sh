#!/usr/bin/env bash
# Builds the effects against the installed KWin, installs it system-wide and
# reloads it in the running session. Run as your user; it asks for sudo.
# Pass --uninstall to remove it again.
set -euo pipefail

name=kwin-trackpad-gestures
effects=(trackpadexpose trackpadshowdesktop activityslide trackpadactions)
repo="$(cd "$(dirname "$0")" && pwd)"
owner="$(stat -c %U "$repo")"
state=/usr/local/lib/$name
source "$repo/distro.sh"

pm="$(detect_pm)"
sudo=(sudo)
[[ "$(id -u)" -eq 0 ]] && sudo=()

if [[ "${1:-}" == "--uninstall" ]]; then
    q="$(qdbus_command)" || q=""
    for effect in "${effects[@]}"; do
        [[ -n "$q" ]] && "$q" org.kde.KWin /Effects org.kde.kwin.Effects.unloadEffect "$effect" >/dev/null || true
        kwriteconfig6 --file kwinrc --group Plugins --key "${effect}Enabled" false
    done
    # Give show desktop back its stock animation.
    kwriteconfig6 --file kwinrc --group Plugins --key windowapertureEnabled --delete
    [[ -n "$q" ]] && "$q" org.kde.KWin /Effects org.kde.kwin.Effects.loadEffect windowaperture >/dev/null || true
    [[ -f "$state/plugin" ]] && xargs -r "${sudo[@]}" rm -f < "$state/plugin"
    remove_upgrade_hook "$name"
    "${sudo[@]}" rm -rf "$state"
    "$repo/plasma/disable-desktop-slide.sh" --remove
    echo "Uninstalled. Log out and back in to finish."
    exit 0
fi

version="$(kwin_version "$pm")"
if ! build_deps_ok "$pm" "$version"; then
    # Inside a package manager hook its lock is held, so nothing can be installed from here.
    if [[ "$(id -u)" -eq 0 ]]; then
        echo "$name: build dependencies don't match KWin $version" >&2
        exit 1
    fi
    install_build_deps "$pm" "$version"
fi

# The distribution's cmake, not one from pip or ~/.local that may not find its modules.
cmake=/usr/bin/cmake
[[ -x "$cmake" ]] || cmake=cmake

build() {
    rm -rf "$repo/build"
    "$cmake" -S "$repo" -B "$repo/build" -DCMAKE_BUILD_TYPE=RelWithDebInfo \
        -DCMAKE_INSTALL_PREFIX=/usr -DBUILD_TESTING=OFF >/dev/null
    "$cmake" --build "$repo/build" -j"$(nproc)"
}

if [[ "$(id -u)" -eq 0 ]]; then
    runuser -u "$owner" -- bash -c "$(declare -f build); repo='$repo'; cmake='$cmake'; build"
else
    build
fi

"${sudo[@]}" "$cmake" --install "$repo/build" >/dev/null
# These effects used to come from two repos, each with its own hook; this one replaces both.
for old in kwin-activity-slide kwin-trackpad-expose; do
    if [[ -d "/usr/local/lib/$old" ]]; then
        remove_upgrade_hook "$old"
        "${sudo[@]}" rm -rf "/usr/local/lib/$old"
    fi
done
"${sudo[@]}" install -Dm755 "$repo/rebuild-if-needed.sh" "$state/rebuild-if-needed"
"${sudo[@]}" install -Dm644 "$repo/distro.sh" "$state/distro.sh"
echo "$repo" | "${sudo[@]}" tee "$state/repo" >/dev/null
echo "$version" | "${sudo[@]}" tee "$state/built-for" >/dev/null
grep '\.so$' "$repo/build/install_manifest.txt" | "${sudo[@]}" tee "$state/plugin" >/dev/null
install_upgrade_hook "$pm" "$name" "$state/rebuild-if-needed" plasma-desktop

echo "Installed ${effects[*]} for KWin $version"

# The rest needs the user's session, which a package manager hook running as root doesn't have.
[[ "$(id -u)" -eq 0 ]] && exit 0

# Plasma slides the desktop in on its own after the activity slide; turn that off.
"$repo/plasma/disable-desktop-slide.sh"

# Window Aperture animates show desktop too, and would play after the swipe's movement.
kwriteconfig6 --file kwinrc --group Plugins --key windowapertureEnabled false
q="$(qdbus_command)" || q=""
[[ -n "$q" ]] && "$q" org.kde.KWin /Effects org.kde.kwin.Effects.unloadEffect windowaperture >/dev/null || true
for effect in "${effects[@]}"; do
    kwriteconfig6 --file kwinrc --group Plugins --key "${effect}Enabled" true
    if [[ -n "$q" ]]; then
        "$q" org.kde.KWin /Effects org.kde.kwin.Effects.unloadEffect "$effect" >/dev/null || true
        "$q" org.kde.KWin /Effects org.kde.kwin.Effects.loadEffect "$effect" >/dev/null
        echo "$effect loaded: $("$q" org.kde.KWin /Effects org.kde.kwin.Effects.isEffectLoaded "$effect")"
    fi
done
# A plugin library stays mapped in KWin after the effect is unloaded, so a reload
# keeps running the previous build until KWin restarts.
echo "If KWin had loaded an earlier build of this effect, log out and back in to run the new one."

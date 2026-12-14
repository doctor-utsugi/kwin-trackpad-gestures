# Package manager specifics for install.sh and rebuild-if-needed.sh, sourced by both.
# Supports apt (Debian, Ubuntu, KDE neon), dnf (Fedora), pacman (Arch) and zypper (openSUSE).

detect_pm() {
    local pm
    for pm in apt-get dnf pacman zypper; do
        if command -v "$pm" >/dev/null; then
            echo "${pm%-get}"
            return
        fi
    done
    echo unknown
}

# Version of the package that ships kwin_wayland. Effects only load into the KWin
# they were built against, so this is what a build is tied to.
kwin_version() {
    local bin
    bin="$(command -v kwin_wayland)" || return 1
    case "$1" in
        apt) dpkg-query -W -f='${Version}' "$(dpkg -S "$bin" | cut -d: -f1)" ;;
        dnf | zypper) rpm -qf --qf '%{VERSION}-%{RELEASE}' "$bin" ;;
        pacman) pacman -Qo "$bin" | awk '{print $NF}' ;;
        *) kwin_wayland --version | awk '{print $NF}' ;;
    esac
}

# Development package holding KWin's headers, which must match KWin exactly.
# Arch ships the headers in the kwin package itself.
kwin_dev_package() {
    case "$1" in
        apt) echo kwin-dev ;;
        dnf) echo kwin-devel ;;
        zypper) echo kwin6-devel ;;
    esac
}

installed_version() {
    case "$1" in
        apt) dpkg-query -W -f='${Version}' "$2" 2>/dev/null ;;
        dnf | zypper) rpm -q --qf '%{VERSION}-%{RELEASE}' "$2" 2>/dev/null ;;
        pacman) pacman -Q "$2" 2>/dev/null | awk '{print $2}' ;;
    esac
}

build_deps_ok() {
    local pm="$1" version="$2" dev
    [[ -x /usr/bin/cmake ]] && command -v c++ >/dev/null || return 1
    [[ -n "$(find /usr/share -maxdepth 3 -name ECMConfig.cmake -print -quit 2>/dev/null)" ]] || return 1
    dev="$(kwin_dev_package "$pm")"
    [[ -z "$dev" || "$(installed_version "$pm" "$dev")" == "$version" ]]
}

install_build_deps() {
    local pm="$1" version="$2"
    case "$pm" in
        apt)
            sudo apt-get install -y cmake extra-cmake-modules g++ "kwin-dev=$version" libkf6globalaccel-dev
            ;;
        dnf)
            sudo dnf install -y cmake extra-cmake-modules gcc-c++ "kwin-devel-$version" \
                kf6-kconfig-devel kf6-kcoreaddons-devel kf6-kglobalaccel-devel qt6-qtbase-devel
            ;;
        pacman)
            sudo pacman -S --needed --noconfirm cmake extra-cmake-modules gcc make
            ;;
        zypper)
            sudo zypper --non-interactive install cmake kf6-extra-cmake-modules gcc-c++ "kwin6-devel = $version" \
                kf6-kconfig-devel kf6-kcoreaddons-devel kf6-kglobalaccel-devel qt6-base-devel
            ;;
        *)
            echo "Unknown package manager: install KWin's development files, cmake, extra-cmake-modules and a C++ compiler, then run this again." >&2
            return 1
            ;;
    esac
}

# Installs a hook that runs $1 after the package manager upgrades KWin (and, with
# more names, those packages too). Prints why when the system has no way to do it.
install_upgrade_hook() {
    local pm="$1" name="$2" command="$3"
    shift 3
    local packages=(kwin "$@")
    case "$pm" in
        apt)
            printf '// Rebuild %s when KWin is upgraded.\nDPkg::Post-Invoke { "[ -x %s ] && %s || true"; };\n' \
                "$name" "$command" "$command" | sudo tee "/etc/apt/apt.conf.d/99$name" >/dev/null
            ;;
        pacman)
            {
                printf '[Trigger]\nOperation = Install\nOperation = Upgrade\nType = Package\n'
                printf 'Target = %s\n' "${packages[@]}"
                printf '\n[Action]\nDescription = Rebuilding %s for the new KWin...\nWhen = PostTransaction\nExec = %s\n' "$name" "$command"
            } | sudo install -Dm644 /dev/stdin "/etc/pacman.d/hooks/$name.hook"
            ;;
        dnf)
            if dnf --version 2>/dev/null | grep -q dnf5; then
                sudo dnf install -y libdnf5-plugin-actions >/dev/null
                printf 'post_transaction::::%s\n' "$command" | sudo install -Dm644 /dev/stdin "/etc/dnf/libdnf5-plugins/actions.d/$name.actions"
            else
                sudo dnf install -y python3-dnf-plugin-post-transaction-actions >/dev/null
                local package
                for package in "${packages[@]}"; do
                    printf '%s:in:%s\n' "$package" "$command"
                done | sudo install -Dm644 /dev/stdin "/etc/dnf/plugins/post-transaction-actions.d/$name.action"
            fi
            ;;
        *)
            echo "No upgrade hook for this system: run ./install.sh again after every KWin upgrade."
            ;;
    esac
}

remove_upgrade_hook() {
    sudo rm -f "/etc/apt/apt.conf.d/99$1" "/etc/pacman.d/hooks/$1.hook" \
        "/etc/dnf/libdnf5-plugins/actions.d/$1.actions" "/etc/dnf/plugins/post-transaction-actions.d/$1.action"
}

qdbus_command() {
    local q
    for q in qdbus6 qdbus-qt6 qdbus; do
        if command -v "$q" >/dev/null; then
            echo "$q"
            return
        fi
    done
    return 1
}

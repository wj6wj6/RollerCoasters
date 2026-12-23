#!/bin/sh
# Installs what the Linux checks (tests/linux/check.sh) need on Ubuntu 24.04:
# clang, GLU, xvfb, the Vulkan loader with lavapipe (Vulkan drawn by the
# processor) and the validation layer, the X11 headers GLFW is built with,
# MinGW-w64, clang-format at the version pinned in tools.json (through
# pipx), and PowerShell for scripts/check.ps1 when it is missing (GitHub's
# runners have it; a plain Ubuntu container does not).
#
#   tests/linux/install-packages.sh [--only core|mingw|format] [deb-directory]
#
# --only core: what the build, the CTest checks and check.ps1 need (no
# MinGW; glslang-tools for SeaParityCheck's strict GLSL 1.20 check); --only mingw: just MinGW-w64, for win32-syntax.sh; --only format:
# just clang-format and PowerShell, for check.ps1 -Stage quick (a PR that
# changes only documentation). Without it, everything. CI installs them in
# separate jobs, so the main checks do not wait for MinGW (most of the
# download).
#
# With a directory, .deb files already there are installed without going to
# the network, and freshly downloaded ones are kept there. CI caches that
# directory: a slow Ubuntu mirror once took 15 minutes over these downloads.
set -eu
cd "$(dirname "$0")/../.."
CORE="clang ninja-build libglu1-mesa-dev xvfb xauth libvulkan1 mesa-vulkan-drivers
vulkan-validationlayers libx11-dev libxrandr-dev libxinerama-dev libxcursor-dev libxi-dev libpulse-dev
glslang-tools"
MINGW="g++-mingw-w64-x86-64-posix"
ONLY=
if [ "${1:-}" = "--only" ]; then
    ONLY=${2:-}
    shift 2
fi
case "$ONLY" in
    core) PACKAGES=$CORE ;;
    mingw) PACKAGES=$MINGW ;;
    format) PACKAGES= ;;
    "") PACKAGES="$CORE $MINGW" ;;
    *) echo "--only takes core, mingw or format" >&2; exit 2 ;;
esac
DEBS=${1:-}
SUDO=
[ "$(id -u)" -eq 0 ] || SUDO=sudo
APT="$SUDO apt-get -y -q --no-install-recommends -o Acquire::Retries=3 -o Acquire::http::Timeout=30"

installed() {
    # shellcheck disable=SC2086
    dpkg-query -W -f '${Status}\n' $PACKAGES 2>/dev/null | grep -vqx 'install ok installed' && return 1
    [ "$(dpkg-query -W -f '${Status}\n' $PACKAGES 2>/dev/null | wc -l)" -eq "$(echo $PACKAGES | wc -w)" ]
}

if [ -n "$PACKAGES" ] && ! installed; then
    # dpkg, not apt: apt would still go to the network (and a slow mirror)
    # to look at the dependencies; the cache holds every package the first
    # run downloaded, so dpkg needs nothing else
    if [ -n "$DEBS" ] && ls "$DEBS"/*.deb >/dev/null 2>&1 &&
        $SUDO dpkg -i "$DEBS"/*.deb >/dev/null && installed; then
        echo "Installed from cached packages in $DEBS"
    else
        $SUDO apt-get update -q
        if [ -n "$DEBS" ]; then
            mkdir -p "$DEBS/partial"
            # shellcheck disable=SC2086
            $APT -o Dir::Cache::archives="$(cd "$DEBS" && pwd)" install -f $PACKAGES
            $SUDO rm -rf "$DEBS/partial" "$DEBS/lock"
        else
            # shellcheck disable=SC2086
            $APT install -f $PACKAGES
        fi
    fi
fi

[ "$ONLY" = mingw ] && exit 0 # clang-format and PowerShell are for the core checks

# pipx (clang-format below) puts its commands in ~/.local/bin, which a fresh
# account or container may not have on PATH yet; tests/linux/check.sh and
# the hooks add it the same way.
[ -d "$HOME/.local/bin" ] && PATH=$HOME/.local/bin:$PATH

# PowerShell 7.4 or newer (scripts/check.ps1 #Requires -Version 7.4), from
# Microsoft's x64 release with its published SHA256, when there is none.
PWSH_VERSION=7.4.6
PWSH_SHA256=6f6015203c47806c5cc444c19d8ed019695e610fbd948154264bf9ca8e157561
pwsh_ok() {
    command -v pwsh >/dev/null &&
        pwsh -NoProfile -Command 'exit [int]($PSVersionTable.PSVersion -lt [version]"7.4")'
}
if ! pwsh_ok; then
    if [ "$(uname -m)" != x86_64 ]; then
        echo "Install PowerShell 7.4 or newer yourself: the pinned download is for x86_64 only." >&2
        exit 1
    fi
    tarball=$(mktemp)
    trap 'rm -f "$tarball"' EXIT
    curl -fsSL --retry 3 -o "$tarball" \
        "https://github.com/PowerShell/PowerShell/releases/download/v$PWSH_VERSION/powershell-$PWSH_VERSION-linux-x64.tar.gz"
    echo "$PWSH_SHA256  $tarball" | sha256sum -c --quiet
    $SUDO mkdir -p /opt/microsoft/powershell/7
    $SUDO tar -xzf "$tarball" -C /opt/microsoft/powershell/7
    $SUDO chmod +x /opt/microsoft/powershell/7/pwsh
    $SUDO ln -sf /opt/microsoft/powershell/7/pwsh /usr/local/bin/pwsh
    hash -r
fi
pwsh -NoProfile -Command '$PSVersionTable.PSVersion.ToString()'

# clang-format through pipx: Ubuntu 24.04's own Python refuses pip install
# --user (PEP 668, externally-managed-environment).
version=$(sed -n '/"clang-format"/,/}/s/.*"version": *"\([^"]*\)".*/\1/p' tools.json)
if ! clang-format --version 2>/dev/null | grep -q "version $version\$"; then
    if ! command -v pipx >/dev/null; then
        $SUDO apt-get update -q
        $APT install pipx
    fi
    pipx install --force "clang-format==$version"
    PATH=$HOME/.local/bin:$PATH # where pipx puts it
fi
clang-format --version

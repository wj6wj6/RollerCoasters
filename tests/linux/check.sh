#!/bin/sh
# The Linux CI checks in one command: the same steps ci.yml runs, for a cloud
# environment or a Linux computer without Windows. Install what they need
# first with tests/linux/install-packages.sh (win32 needs MinGW, so not
# --only core).
#
#   tests/linux/check.sh [quick] [build] [test] [win32]
#
# Without arguments, all four in that order:
#   quick  format, repository policy and script syntax (scripts/check.ps1 -Stage quick)
#   build  tests/linux with clang, warnings as errors, into out/build/linux
#   test   every CTest check under Xvfb (JUnit in out/build/linux/results-linux.xml)
#   win32  the MinGW syntax pass against the Windows SDK headers (win32-syntax.sh)
#
# VulkanPreviewCheck requires the validation layer, as in CI; set
# ROLLERCOASTERS_REQUIRE_VALIDATION=OFF where it is not installed.
set -eu
cd "$(dirname "$0")/../.."
# install-packages.sh puts clang-format there (pipx).
[ -d "$HOME/.local/bin" ] && PATH=$HOME/.local/bin:$PATH
[ $# -gt 0 ] || set -- quick build test win32
BUILD=out/build/linux
for stage in "$@"; do
    echo "== $stage"
    case $stage in
        quick)
            command -v pwsh >/dev/null ||
                { echo "pwsh not found: run tests/linux/install-packages.sh" >&2; exit 1; }
            pwsh -NoProfile -File scripts/check.ps1 -Stage quick
            ;;
        build)
            CC=${CC:-clang} CXX=${CXX:-clang++} cmake -S tests/linux -B "$BUILD" -G Ninja \
                -DCMAKE_BUILD_TYPE=RelWithDebInfo \
                "-DROLLERCOASTERS_REQUIRE_VALIDATION=${ROLLERCOASTERS_REQUIRE_VALIDATION:-ON}"
            cmake --build "$BUILD"
            ;;
        test)
            xvfb-run -a ctest --test-dir "$BUILD" --output-on-failure --no-tests=error \
                --output-junit results-linux.xml
            ;;
        win32) tests/linux/win32-syntax.sh ;;
        *) echo "unknown stage $stage: quick, build, test or win32" >&2; exit 2 ;;
    esac
done

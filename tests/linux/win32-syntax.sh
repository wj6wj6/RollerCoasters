#!/bin/sh
# Syntax-check every first-party C++ file against the real Windows SDK headers
# with MinGW-w64, for the Linux CI job. It catches what the stub <windows.h>
# cannot (Win32 calls, SDK macros such as far/near/DUPLICATE in every header)
# without a Windows runner. It is not an MSVC build: warnings, /analyze and
# linking stay with scripts/check.ps1 and the Windows workflow. The one
# warning kept here is a local hiding another (MSVC /analyze C6246), since
# the Windows branches of the front end (TouchpadGestures.cpp, WindowsKey.cpp
# and the _WIN32 parts of main.cpp, TrainView.cpp and TrainWindow.cpp) are
# checked nowhere else on Linux.
#
#   sudo apt-get install g++-mingw-w64-x86-64-posix
#   tests/linux/win32-syntax.sh
set -eu
cd "$(dirname "$0")/../.."
CXX=${MINGW_CXX:-x86_64-w64-mingw32-g++-posix}
export CXX
# The folders of src/IncludeFolders.cmake, read from its foreach line, and
# src/Utilities (the Utilities target's own, CMakeLists.txt): no others, so
# an include that CMake would not find fails here too.
FOLDERS=$(sed -n 's/^foreach(folder \(.*\))$/\1/p' src/IncludeFolders.cmake)
[ -n "$FOLDERS" ] || { echo "FAIL: no foreach(folder ...) line in src/IncludeFolders.cmake"; exit 1; }
FOLDERS="-Isrc -Isrc/Utilities $(printf -- '-Isrc/%s ' $FOLDERS)"
export FOLDERS
find src tests -name '*.cpp' -not -path 'tests/linux/*' | sort |
    xargs -P "$(nproc)" -I{} sh -c '
        "$CXX" -std=c++17 -fsyntax-only -Wshadow=local -Werror=shadow=local -D_XKEYCHECK_H "-DROLLERCOASTERS_VERSION=\"0\"" \
            -D__STDC_WANT_SECURE_LIB__=1 -include stdio.h \
            -Iinclude -Iinclude/glad4.6/include -isystem include/glm-0.9.8.5/glm \
            -isystem include/glfw-3.4/include -isystem include/stb-2.30 \
            -isystem include/volk-1.4.341 -isystem include/vulkan-headers-1.4.341/include \
            -DVK_NO_PROTOTYPES \
            $FOLDERS "{}" || { echo "FAIL: {}"; exit 255; }'
echo "PASS: Win32 syntax of src/ and tests/ with MinGW-w64"

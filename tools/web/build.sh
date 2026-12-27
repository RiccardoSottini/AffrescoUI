#!/bin/sh
# Builds the browser site (web/README.md) into build-web/site/: the Launcher and a page for every app it lists. Run it
# with emsdk active (source emsdk_env.sh); it prints what each page weighs.
#
#   tools/web/build.sh
#
# The site is static: serve build-web/site/ from any web server (web/README.md); tools/web/serve.py does on this computer.
set -eu

root=$(cd "$(dirname "$0")/../.." && pwd)
build="$root/build-web"
site="$build/site"
version=$(sed -n 's/^set(AFFRESCOUI_EMSDK_VERSION \(.*\))$/\1/p' "$root/cmake/AffrescoUIWeb.cmake")

if ! command -v emcmake >/dev/null 2>&1; then
	echo "tools/web/build.sh: emsdk isn't active: install emsdk $version and source its emsdk_env.sh (web/README.md)" >&2
	exit 1
fi
if ! emcc --version | head -n 1 | grep -q " $version "; then
	echo "tools/web/build.sh: warning: the site is checked with emsdk $version, and this is: $(emcc --version | head -n 1)" >&2
fi

# Without warnings as errors: the desktop builds hold the library to them, and a few of its files warn on wasm32 (a
# 32-bit long) or with emsdk's newer clang, which is theirs to fix (web/README.md)
emcmake cmake -S "$root" -B "$build" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_COMPILE_WARNING_AS_ERROR=OFF
cmake --build "$build" --target affrescoui_launcher affrescoui_cli

python3 "$root/tools/web/site.py" --build "$build" --site "$site"

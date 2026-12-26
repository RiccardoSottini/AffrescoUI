#!/bin/sh
# Builds the browser site (web/README.md) into build-web/site/: the host with every template, and the pages that
# start them. Run it with emsdk active (source emsdk_env.sh); it prints the program's size, gzipped.
#
#   tools/web/build.sh
#
# The site is static: serve build-web/site/ from any web server (web/README.md says how to publish it).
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

rm -rf "$site"
mkdir -p "$site"
cp "$root/web/index.html" "$root/web/site.css" "$root/web/site.js" "$site/"
cp "$root/web/device.html" "$root/web/device.css" "$root/web/device.js" "$site/" # the page a phone opens
cp "$root/brand/favicon.ico" "$root/brand/favicon.svg" "$root/brand/apple-touch-icon.png" "$root/brand/affrescoui-mark.svg" "$site/"
cp "$build/affrescoui_launcher.js" "$build/affrescoui_launcher.wasm" "$build/affrescoui_launcher.data" "$site/"

# Text for an HTML page: &, <, >, " and ' as entities (Python's html.escape, as the titles are).
html_text() {
	python3 -I -c 'import html, sys; print(html.escape(sys.argv[1]))' "$1"
}

# Text for the replacement of a sed s|...|...| command: sed's own characters (&, | and \) escaped.
sed_text() {
	printf '%s' "$1" | sed 's/[&|\\]/\\&/g'
}

# A page per template, and its link in the picker. The templates are listed into a file first, so that a failure to
# read them stops the build (a pipe into the loop would hide it).
links="$build/site-links.html"
templates="$build/site-templates.txt"
: >"$links"
python3 -I -c 'import json, sys; [print(name, folder) for name, folder in json.load(open(sys.argv[1], encoding="utf-8"))["templates"].items()]' \
	"$root/examples/templates.json" >"$templates"
while read -r name folder; do
	# The app's entry screen, named by its app.json or app.lisp (index.screen.json in a folder without one), gives the
	# title
	entry=$(python3 -I -c 'import json, pathlib, re, sys; app = pathlib.Path(sys.argv[1], "app.json"); program = pathlib.Path(sys.argv[1], "app.lisp"); entry = re.search(r":entry\s+\"?([^\s\"}]+)", program.read_text(encoding="utf-8")) if program.exists() else None; print(json.loads(app.read_text(encoding="utf-8")).get("entry", "index.screen.json") if app.exists() else (entry.group(1) if entry else "index.screen.lisp") if program.exists() else "index.screen.json")' \
		"$root/examples/$folder")
	file="$root/examples/$folder/$entry"
	# An app written as a program (RFC 0005) has its title in its window's Lisp
	title=$(python3 -I -c 'import html, json, re, sys; text = open(sys.argv[1], encoding="utf-8").read(); found = re.search(r":window \{:title \"([^\"]*)\"", text); print(html.escape((found.group(1) if found else sys.argv[2]) if sys.argv[1].endswith(".lisp") else json.loads(text).get("window", {}).get("title", sys.argv[2])).split(":")[0])' "$file" "$name")
	name_html=$(html_text "$name")
	sed -e "s|@FOLDER@|$(sed_text "$(html_text "$folder")")|g" -e "s|@SCREEN@|$(sed_text "$name_html")|g" \
		-e "s|@TITLE@|$(sed_text "$title")|g" "$root/web/template.html" >"$site/$name.html"
	echo "<li><a href=\"$name_html.html\"><strong>$title</strong><br>$name_html</a></li>" >>"$links"
done <"$templates"
awk -v links="$links" '/<!-- templates -->/ { while ((getline line < links) > 0) print line; next } { print }' \
	"$root/web/index.html" >"$site/index.html"
rm "$links" "$templates"

echo "Site: $site"
# Compressed copies: the computer that gives the page to a phone sends these, a third of the size
for file in affrescoui_launcher.js affrescoui_launcher.wasm affrescoui_launcher.data; do gzip -9 -c "$site/$file" >"$site/$file.gz"; done

echo "affrescoui_launcher.wasm: $(wc -c <"$site/affrescoui_launcher.wasm" | tr -d ' ') bytes, $(wc -c <"$site/affrescoui_launcher.wasm.gz" | tr -d ' ') gzipped"
echo "assets (affrescoui_launcher.data): $(wc -c <"$site/affrescoui_launcher.data" | tr -d ' ') bytes, $(wc -c <"$site/affrescoui_launcher.data.gz" | tr -d ' ') gzipped"

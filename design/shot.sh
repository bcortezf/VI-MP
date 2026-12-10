#!/bin/sh
# shot.sh <page.html> <width> <height> [name]  ->  screenshots/<name>.png
d=$(cd "$(dirname "$0")" && pwd -W)
n=${4:-$(basename "${1%.html}")}
"/c/Program Files/Google/Chrome/Application/chrome.exe" --headless=new --disable-gpu --hide-scrollbars --allow-file-access-from-files   --user-data-dir="$TEMP/vimp-shot" --window-size=$2,$3 --virtual-time-budget=3000 --screenshot="$d/screenshots/$n.png" "file:///$d/$1" 2>/dev/null

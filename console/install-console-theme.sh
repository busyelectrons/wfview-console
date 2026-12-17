#!/usr/bin/env bash
# Installs the Console theme for wfview, or restores the original theme.
#
#   ./install-console-theme.sh            install Console and switch to it
#   ./install-console-theme.sh --revert   switch back to wfview's original theme
#
# Close wfview first: it saves its settings on exit and would undo the change.

set -euo pipefail

CONF="${WFVIEW_CONF:-$HOME/.config/wfview/wfview.conf}"
HERE="$(cd "$(dirname "$0")" && pwd)"
QSS="$HERE/style.qss"

if pgrep -x wfview >/dev/null || pgrep -f 'wfview.*AppImage' >/dev/null; then
    echo "wfview is running. Close it, then run this again."
    exit 1
fi

if [[ ! -f "$CONF" ]]; then
    echo "Settings file not found: $CONF"
    echo "Run wfview once, or set WFVIEW_CONF=/path/to/wfview.conf"
    exit 1
fi

if [[ "${1:-}" == "--revert" ]]; then
    TARGET="qdarkstyle/style.qss"
else
    [[ -f "$QSS" ]] || { echo "style.qss must be next to this script."; exit 1; }
    # wfview reads the theme from <install prefix>/share/wfview/.
    # Source builds use /usr/local, packages and most AppImages use /usr,
    # so install to both. Needs sudo.
    for prefix in /usr /usr/local; do
        sudo install -D -m 644 "$QSS" "$prefix/share/wfview/console/style.qss"
        echo "Installed $prefix/share/wfview/console/style.qss"
    done
    TARGET="console/style.qss"
fi

cp "$CONF" "$CONF.bak"
echo "Backed up settings to $CONF.bak"

# Set StylesheetPath and UseSystemTheme=false inside the [Interface] section,
# adding the section or keys if they're missing.
awk -v target="$TARGET" '
    function flush() {
        if (inIface) {
            if (!sawPath)  print "StylesheetPath=" target
            if (!sawTheme) print "UseSystemTheme=false"
        }
    }
    /^\[/ {
        flush()
        inIface = ($0 == "[Interface]")
        if (inIface) { foundIface = 1; sawPath = 0; sawTheme = 0 }
        print; next
    }
    inIface && /^StylesheetPath=/  { print "StylesheetPath=" target; sawPath = 1; next }
    inIface && /^UseSystemTheme=/  { print "UseSystemTheme=false";   sawTheme = 1; next }
    { print }
    END {
        flush()
        if (!foundIface) {
            print ""
            print "[Interface]"
            print "StylesheetPath=" target
            print "UseSystemTheme=false"
        }
    }
' "$CONF.bak" > "$CONF"

echo "wfview will use: $TARGET"
echo "Start wfview to see it."

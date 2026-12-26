#!/bin/sh
# Installs target/release/napkin for this user of a Linux desktop: the command `napkin` in ~/.local/bin, and an entry
# in the menu of applications. Build it first with scripts/build.sh.
set -eu
cd "$(dirname "$0")/.."
[ "$(uname -s)" = Linux ] || {
	echo "error: this is for Linux. On a Mac run install.sh." >&2
	exit 1
}
[ -x target/release/napkin ] || {
	echo "error: target/release/napkin is not there. Run scripts/build.sh first." >&2
	exit 1
}
bin=${NAPKIN_BIN_DIR:-$HOME/.local/bin}
share=${XDG_DATA_HOME:-$HOME/.local/share}
install -Dm755 target/release/napkin "$bin/napkin"
install -Dm644 packaging/macos/icon.svg "$share/icons/hicolor/scalable/apps/napkin-canvas.svg"
mkdir -p "$share/applications"
# With its whole path: a desktop does not always have ~/.local/bin on its PATH.
sed "s|^Exec=napkin |Exec=\"$bin/napkin\" |" packaging/linux/napkin-canvas.desktop >"$share/applications/napkin-canvas.desktop"
command -v update-desktop-database >/dev/null && update-desktop-database -q "$share/applications" || true
echo "Installed $bin/napkin and an entry in the menu of applications."
case ":$PATH:" in
*":$bin:"*) ;;
*) echo "$bin is not on your PATH yet: add it to use the command napkin." ;;
esac

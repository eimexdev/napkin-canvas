#!/bin/sh
# The window on Linux, on a screen of its own: real wheel, clicks and keys through X, copying and pasting cards, and
# closing. Needs Xvfb, xdotool, ImageMagick for the picture, python3 and target/release/napkin (scripts/build.sh). A picture goes to the path given.
set -eu
cd "$(dirname "$0")/.."
napkin=$PWD/target/release/napkin
picture=${1:-}
dir=$(mktemp -d)
xvfb="" app=""
trap 'kill $app $xvfb 2>/dev/null || true; wait 2>/dev/null || true; rm -rf "$dir"' EXIT
cp -R examples/demo-deck "$dir/deck"
# It picks a free number itself and writes it to descriptor 3.
Xvfb -displayfd 3 -screen 0 1600x1000x24 3>"$dir/display" 2>/dev/null &
xvfb=$!
for _ in $(seq 100); do [ -s "$dir/display" ] && break; sleep 0.1; done
DISPLAY=":$(cat "$dir/display")"
export DISPLAY
HOME=$dir NAPKIN_HOME=$dir/home NAPKIN_NO_UPDATE_CHECK=1 NAPKIN_QA_SOCK=$dir/qa "$napkin" open "$dir/deck" --port 0 2>"$dir/log" &
app=$!
cat >"$dir/state.py" <<'PY'
"""Waits until an expression about the state of the window is true."""
import json, socket, sys, time
until = time.time() + 20
while True:
    try:
        s = socket.socket(socket.AF_UNIX); s.settimeout(10); s.connect(sys.argv[1]); s.sendall(b'{"op":"state"}\n')
        said = b""
        while not said.endswith(b"\n"): said += s.recv(1 << 16) or b"\n"
        state = json.loads(said)
        if eval(sys.argv[2], {"s": state, "cards": state["cards"], "zoom": state["camera"]["z"]}): sys.exit(0)
    except (OSError, ValueError, KeyError) as why: state = repr(why)
    if time.time() > until: sys.exit(f"not so: {sys.argv[2]}\n{str(state)[:3000]}")
    time.sleep(0.1)
PY
is() { python3 -I "$dir/state.py" "$dir/qa" "$1" || { cat "$dir/log" >&2; exit 1; }; }
is 'len(cards) == 4 and s["viewport"][0] == 1440'
window=$(xdotool search --onlyvisible --name '^deck$')
xdotool windowfocus "$window" mousemove 640 560 click 1
is 'len(s["selected_cards"]) == 1'
xdotool key ctrl+c key ctrl+v
is 'len(cards) == 5'
# The watcher has seen the new file by then, and must not take it for somebody else's.
sleep 1
is 'len(cards) == 5'
xdotool key ctrl+z
is 'len(cards) == 4'
xdotool keydown ctrl click 4 click 4 keyup ctrl
is 'zoom > 0.7'
xdotool key shift+1
is 'zoom < 0.6'
xdotool key n
is 's["tool"] == "Note"'
xdotool mousemove 500 750 click 1
is 's["card_editor"]'
xdotool type --delay 60 'one two three'
xdotool key ctrl+BackSpace
is 's["card_editor"]["text"] == "one two "'
xdotool key Escape windowsize "$window" 1100 700
is 's["viewport"] == [1100, 660]'
[ -z "$picture" ] || import -window root "$picture"
# As the button of a window manager asks for it.
xdotool windowquit "$window" 2>/dev/null || kill "$app"
code=0
wait "$app" || code=$?
app=""
[ "$code" = 0 ] || { echo "the app ended with code $code" >&2; cat "$dir/log" >&2; exit 1; }
echo "ok: the window works"

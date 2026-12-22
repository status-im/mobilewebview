#!/bin/bash
# usage: desktop.sh plain|gnome COMMAND...
# Runs a command on a virtual desktop: Xvfb with openbox, or GNOME's Mutter with XWayland.
kind=$1
shift
export QT_QPA_PLATFORM=xcb LIBGL_ALWAYS_SOFTWARE=1
case $kind in
plain)
    exec dbus-run-session -- xvfb-run -a -s "-screen 0 1280x900x24" bash -c 'openbox & sleep 1; "$@"' _ "$@"
    ;;
gnome)
    XDG_RUNTIME_DIR=$(mktemp -d)
    export XDG_RUNTIME_DIR
    dbus-run-session -- mutter --headless --virtual-monitor 1280x900 -- \
        bash -c '"$@"; echo $? > "$XDG_RUNTIME_DIR/status"' _ "$@"
    exit "$(cat "$XDG_RUNTIME_DIR/status")"
    ;;
esac

#!/bin/bash
# Runs a command on a virtual screen with a window manager.
export QT_QPA_PLATFORM=xcb LIBGL_ALWAYS_SOFTWARE=1
exec dbus-run-session -- xvfb-run -a -s "-screen 0 1280x900x24" bash -c 'openbox & sleep 1; "$@"' _ "$@"

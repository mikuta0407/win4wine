#!/bin/sh
library=/usr/local/lib/win4wine/xorg-scanout.so
if [ -r "$library" ]; then
    export LD_PRELOAD="$library"
fi
exec /usr/bin/X "$@"

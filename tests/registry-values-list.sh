#!/bin/sh
# registry-values-list.sh WINE registry-values-list.exe
# In a shell session's environment: lists of values have to give what single ones do.
dir=$(mktemp -d) || exit 1
"$1" "$2" > "$dir/lists" 2>/dev/null
env -u WIN4WINE_EXTERNAL_SHELL "$1" "$2" > "$dir/single" 2>/dev/null
echo "$(wc -l < "$dir/lists") lines"
[ -s "$dir/lists" ] && cmp "$dir/lists" "$dir/single" && echo "the same"
ret=$?
[ $ret = 0 ] || diff "$dir/single" "$dir/lists" | head -20
rm -rf "$dir"
exit $ret

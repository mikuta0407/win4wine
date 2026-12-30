#!/bin/sh
# time-zone-lookup.sh WINE time-zone-lookup.exe
# In a shell session's environment (WIN4WINE_EXTERNAL_SHELL set) Wine tries the
# zone of the last search first, if it was for the same thing. That has to find
# the zone that a search of all of them finds, after another zone and again.
wine=$1 exe=$2 bad=0 n=0
for tz in Asia/Tokyo Asia/Seoul Asia/Pyongyang Asia/Tokyo Asia/Yakutsk Europe/Berlin Europe/Paris Europe/London \
          Africa/Lagos Europe/Moscow Asia/Kolkata Asia/Kathmandu America/New_York America/Chicago America/Denver \
          America/Phoenix America/Los_Angeles America/Sao_Paulo Australia/Sydney Australia/Brisbane \
          Australia/Adelaide Pacific/Auckland Asia/Shanghai Asia/Singapore UTC Europe/Lisbon Africa/Cairo Asia/Tehran; do
    one=$(TZ=$tz "$wine" "$exe" 2>/dev/null | tr -d '\r')
    two=$(TZ=$tz "$wine" "$exe" 2>/dev/null | tr -d '\r')
    TZ=$tz "$wine" "$exe" forget 2>/dev/null || { echo "cannot forget"; exit 1; }
    all=$(TZ=$tz "$wine" "$exe" 2>/dev/null | tr -d '\r')
    n=$((n + 1))
    [ -n "$all" ] && [ "$all" = "$one" ] && [ "$all" = "$two" ] ||
        { bad=$((bad + 1)); printf 'FAIL %s\n  all: %s\n  one: %s\n  two: %s\n' "$tz" "$all" "$one" "$two"; }
done
echo "$n zones, $bad failures"
[ $bad = 0 ]

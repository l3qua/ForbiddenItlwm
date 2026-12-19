#!/bin/bash
# ForbiddenItlwm's per-second AirDrop data-path record, with wall-clock times. Read-only: it changes nothing,
# needs no sudo and sends nothing anywhere.
#
#   bash awdl_timeline.sh          the last 20 seconds, and each saved stall
#   bash awdl_timeline.sh --live   only the last 20 seconds
#
# A stall is saved when a second with traffic (100 or more data frames) is followed within 5 s by a quiet one
# (fewer than 5); it holds 40 seconds ending 4 s after the first quiet one. The end of a normal transfer looks
# the same, so compare the times with airdrop_measure.sh. The last three are kept.
#
# Columns, per second: tx data frames handed to the card, ok and f unicast completions OK and failed, rx unicast
# data frames received, rr of those retried, ba frames sent under the block-ack agreement, aw gate ticks with
# the peer away from the listener's channel, ska block-ack asks skipped while it was away, ses radio sessions
# booked on the listener's channel, del DELBAs, n block-ack reports for the aggregation queue, n80 of those sent
# at VHT 80 MHz on two streams (the rest went narrower or on one stream), air frames those reports say went on
# air (retries included), ack of them acknowledged, full sends deferred because the aggregation queue was full.
# sy sync frames sent on the listener's channel, syp of those while the peer's own schedule had it there, ka of
# those keepalives sent outside a radio session (see -itlschedkeepalive), a149 our frames on the listener's channel
# completed OK, a6 our channel-6 frames completed OK, r80 unicast data heard at 80 MHz, tlc the firmware's
# rate-control update notices for the peer; tw and tr the width (MHz) and rate (streams*100+MCS) of the second's last
# block-ack report, 0 without one (up to 0.8.0-alpha.1 they came from those notices and could be out of date).
# Then states at the sample: st block-ack TX state, q frames on the listener's queue, aq frames on the
# aggregation queue, pl slots of macOS's 16-slot plan on the listener's channel, v macOS's plan version, p 1 while
# the peer's station is added.

set -u
export LC_ALL=C
LIVE=0
[ "${1:-}" = "--live" ] && LIVE=1
BOOT=$(sysctl -n kern.boottime | sed -E 's/^\{ sec = ([0-9]+),.*/\1/')
DUMP=$(ioreg -l -w0 -d1 2>/dev/null)
show() {   # $1 title, $2 the property's text
    echo "== $1"
    printf '%s\n' "$2" | tr ';' '\n' | sed 's/^ //' | while IFS= read -r line; do
        [ -z "$line" ] && continue
        sec=${line%%:*}
        printf '%s %s\n' "$(date -r $((BOOT + sec)) +%H:%M:%S)" "${line#*: }"
    done
}
value() { printf '%s\n' "$DUMP" | grep -m1 "\"$1\" = " | sed -E "s/.*\"$1\" = \"?//; s/\"$//"; }
LIVETEXT=$(value ITLAWDLTimeline)
if [ -z "$LIVETEXT" ]; then
    echo "No ITLAWDLTimeline: this needs ForbiddenItlwm's AirDrop build with AirDrop's listener up."
    exit 1
fi
show "last seconds" "$LIVETEXT"
[ "$LIVE" = 1 ] && exit 0
s=$(value ITLAWDLTimelineStalls); echo "stalls saved: ${s:-0}"
for i in 1 2 3; do
    text=$(value ITLAWDLTimelineStall$i)
    at=$(value ITLAWDLTimelineStall${i}At)
    [ -z "$text" ] && continue
    show "stall $i, first quiet second $(date -r $((BOOT + at)) +%H:%M:%S)" "$text"
done

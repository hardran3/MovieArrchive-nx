#!/usr/bin/env bash
# Copies the built .nro to the console over its FTP server, then reads the file
# back from the card and compares the two, so "the card holds this build" is a
# fact and not a hope.
#
# One attempt only. A console that is not in FTP mode is reported at once, so you
# can put it in FTP mode and run this again; nothing waits and nothing retries.
#
#   ./upload.sh                 # 192.168.0.78:5000
#   ./upload.sh 192.168.0.79    # another address
#   SKIP_CHECK=1 ./upload.sh    # no read back, quicker
set -euo pipefail
cd "$(dirname "$0")"

HOST=${1:-192.168.0.78}
PORT=${2:-5000}
LOCAL=build_switch/MovieArchive.nro
# sdmc:/switch/MovieArchive/MovieArchive.nro, with the colon URL coded.
REMOTE_DIR="sdmc%3A/switch/MovieArchive"
REMOTE_FILE="$REMOTE_DIR/MovieArchive.nro"
BASE="ftp://$HOST:$PORT"

# Short on purpose: a console that is asleep or in a game does not answer a
# connect at all, and five seconds is long enough to tell that.
CONNECT_TIMEOUT=3

if [ ! -f "$LOCAL" ]; then
    printf 'There is no %s. Run ./build.sh first.\n' "$LOCAL" >&2
    exit 1
fi

LOCAL_SIZE=$(stat -c %s "$LOCAL")
LOCAL_HASH=$(sha256sum "$LOCAL" | cut -d' ' -f1)
printf 'Build here: %s bytes, sha256 %s\n' "$LOCAL_SIZE" "${LOCAL_HASH:0:16}"

# The one reachability test. A failure here is the whole answer: the console is
# not in FTP mode, and no upload can work until it is.
if ! curl -sS --connect-timeout "$CONNECT_TIMEOUT" --max-time 10 --list-only \
    "$BASE/$REMOTE_DIR/" > /dev/null; then
    printf '\n' >&2
    printf 'The console did not answer at %s:%s.\n' "$HOST" "$PORT" >&2
    printf 'Put the Switch in FTP mode (hbmenu, then the FTP server), then run this again.\n' >&2
    exit 2
fi
printf 'The console answered at %s:%s\n' "$HOST" "$PORT"

if ! curl -sS --connect-timeout "$CONNECT_TIMEOUT" --max-time 180 -T "$LOCAL" \
    "$BASE/$REMOTE_FILE"; then
    printf '\nThe upload stopped part of the way. The old .nro is still on the card.\n' >&2
    exit 3
fi
printf 'Copied %s to sdmc:/switch/MovieArchive/\n' "$LOCAL"

if [ "${SKIP_CHECK:-0}" = "1" ]; then
    printf 'No read back (SKIP_CHECK=1). The card was not checked.\n'
    exit 0
fi

# Read it back and compare. This is the check that the card really holds this
# build, with this date and time in its Settings screen.
REMOTE=$(mktemp)
trap 'rm -f "$REMOTE"' EXIT
if ! curl -sS --connect-timeout "$CONNECT_TIMEOUT" --max-time 240 \
    "$BASE/$REMOTE_FILE" -o "$REMOTE"; then
    printf '\nThe file was copied, but it could not be read back to check it.\n' >&2
    exit 4
fi

REMOTE_SIZE=$(stat -c %s "$REMOTE")
REMOTE_HASH=$(sha256sum "$REMOTE" | cut -d' ' -f1)
if [ "$REMOTE_SIZE" != "$LOCAL_SIZE" ] || [ "$REMOTE_HASH" != "$LOCAL_HASH" ]; then
    printf '\nThe card does not hold this build:\n' >&2
    printf '  build: %s bytes, sha256 %s\n' "$LOCAL_SIZE" "$LOCAL_HASH" >&2
    printf '  card:  %s bytes, sha256 %s\n' "$REMOTE_SIZE" "$REMOTE_HASH" >&2
    printf 'Run this again; if it happens twice, copy the file by hand.\n' >&2
    exit 5
fi

printf 'The card holds this build: %s bytes, sha256 %s\n' "$REMOTE_SIZE" "${REMOTE_HASH:0:16}"
printf 'The .nro was written at %s. Settings shows the time it was compiled, which is a minute or two earlier.\n' \
    "$(date -r "$LOCAL" '+%b %e %Y %H:%M')"

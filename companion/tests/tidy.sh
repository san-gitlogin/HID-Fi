#!/bin/sh
# cargo's runner (.cargo/config.toml): the program after it, in a temporary folder that is gone afterwards, whatever happened.
d=$(mktemp -d "${TMPDIR:-/tmp}/hf.XXXXXX") || exec "$@"
trap 'chmod -R u+w "$d" 2>/dev/null; rm -rf "$d"' EXIT
trap 'exit 130' INT TERM HUP
TMPDIR="$d" "$@"

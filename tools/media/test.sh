#!/bin/bash
set -eu
cd "$(dirname "$0")/../.."
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
ffmpeg -v error -f lavfi -i 'sine=frequency=440:duration=1' -ar 44100 -ac 2 -b:a 128k "$tmp/tone.mp3"
ffmpeg -v error -f lavfi -i 'testsrc2=size=160x120:rate=10:duration=1' -c:v ffv1 "$tmp/test.mkv"
python3 tools/media/convert.py "$tmp/test.mkv" "$tmp/test.smj"
cc -std=c11 -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -Ipicocalc/src -Ipicocalc/src/media tools/media/test.c picocalc/src/media/tjpgd.c -o "$tmp/test"
"$tmp/test" "$tmp/tone.mp3" "$tmp/test.smj"

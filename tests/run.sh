#!/bin/sh
# builds & runs the host tests of the DS18B20 core against a simulated sensor, needs only a C compiler
# usage: tests/run.sh

set -e
here=$(cd "$(dirname "$0")" && pwd)
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT

${CC:-cc} -std=c11 -Wall -Wextra -Wpedantic -Werror -O1 -fsanitize=address,undefined \
    -I"$here/../include" "$here/test_ds18b20.c" "$here/../src/temp_ds18b20.c" -o "$out/test_ds18b20"
"$out/test_ds18b20"

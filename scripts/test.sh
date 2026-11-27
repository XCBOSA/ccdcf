#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
build=$(mktemp -d "${TMPDIR:-/tmp}/relay-test.XXXXXX")
trap 'rm -f "$build/arena-test"; rmdir "$build"' EXIT
"${CC:-clang}" -O1 -std=c11 -Wall -Wextra -Werror -fsanitize=address,undefined \
    Contents/arena.c Contents/art.c Contents/mesh.c Contents/motion.c Tests/arena_test.c -lm -o "$build/arena-test"
"$build/arena-test"

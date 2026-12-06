#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 vadmyro
#
# Builds the reference tools that the comparison tests run beside our own code:
# the partition tool and the database tool. Nothing of it is stored in this
# repository: the sources are read at the commit pinned in firmware/base.lock,
# and the result goes outside the tree.
#
# Usage: build-reference-tools.sh [--sources DIR] [--out DIR]
#   --sources DIR  a checkout of the base sources (local use). Without it the
#                  directories the tools need are fetched at the pinned commit
#                  (CI), as one sparse checkout of those directories only.
#   --out DIR      where the tool is built (default: $TACETOS_REFERENCE_TOOLS_DIR,
#                  else ~/.cache/tacetos/reference-tools). The tools are
#                  DIR/partition-tool and DIR/database-tool (the second one is
#                  built on Linux only, in DIR/database-build).
#
# Then configure CMake with -DTACETOS_REFERENCE_TOOLS_DIR=DIR.
set -euo pipefail

here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
lock="$here/../../firmware/base.lock"
sources=""
out="${TACETOS_REFERENCE_TOOLS_DIR:-${XDG_CACHE_HOME:-$HOME/.cache}/tacetos/reference-tools}"

while [ $# -gt 0 ]; do
    case "$1" in
        --sources) sources="${2:?--sources needs a directory}"; shift 2 ;;
        --out) out="${2:?--out needs a directory}"; shift 2 ;;
        -h|--help) sed -n '2,/^set /p' "$0" | sed -e '$d' -e 's/^# \{0,1\}//'; exit 0 ;;
        *) echo "build-reference-tools.sh: unknown option: $1" >&2; exit 2 ;;
    esac
done

# shellcheck source=../../firmware/base.lock
source "$lock"

mkdir -p "$out"
out="$(cd "$out" && pwd)"

# A build directory inside the repository would end up in a commit.
repo="$(cd "$here/../.." && pwd)"
case "$out/" in
    "$repo"/*) echo "build-reference-tools.sh: $out is inside the repository" >&2; exit 2 ;;
esac

if [ -z "$sources" ]; then
    sources="$out/sources"
    echo "== fetching $REF_PARTITION_TOOL_DIR, $REF_DFU_TOOL_DIR and $REF_DATABASE_FETCH_DIRS at $BASE_COMMIT"
    rm -rf "$sources"
    mkdir -p "$sources"
    git -C "$sources" init -q
    git -C "$sources" remote add origin "$BASE_URL"
    patterns=("/$REF_PARTITION_TOOL_DIR/" "/$REF_DFU_TOOL_DIR/")
    for d in $REF_DATABASE_FETCH_DIRS; do
        patterns+=("/$d/")
    done
    git -C "$sources" sparse-checkout set --no-cone "${patterns[@]}"
    git -C "$sources" fetch -q --depth 1 --filter=blob:none origin "$BASE_COMMIT"
    git -C "$sources" checkout -q --detach FETCH_HEAD
    actual="$(git -C "$sources" rev-parse HEAD)"
    if [ "$actual" != "$BASE_COMMIT" ]; then
        echo "build-reference-tools.sh: expected $BASE_COMMIT, got $actual" >&2
        exit 1
    fi
fi

tool_src="$sources/$REF_PARTITION_TOOL_DIR"
if [ ! -d "$tool_src" ]; then
    echo "build-reference-tools.sh: no $REF_PARTITION_TOOL_DIR in $sources" >&2
    exit 1
fi

cc="${CC:-cc}"
# The source prints a version string that its own build passes in.
flags=(-O1 -w -DVERSION=\"reference\")
libs=()
if [ "$(uname -s)" = "Darwin" ]; then
    libs+=(-framework CoreFoundation -framework IOKit)
fi

files=()
for f in $REF_PARTITION_TOOL_SOURCES; do
    files+=("$tool_src/$f")
done

echo "== building the partition tool in $out"
"$cc" "${flags[@]}" -I"$tool_src" -o "$out/partition-tool" "${files[@]}" "${libs[@]}"
echo "== ready: $out/partition-tool"

# The database tool: the build type of the base that makes a program for the computer.
# Only on Linux, as the partition tool is the only one built elsewhere.
if [ "$(uname -s)" != "Linux" ]; then
    echo "== the database tool is built on Linux only: skipped"
    exit 0
fi

build="$out/database-build"
echo "== building the database tool in $build"
rm -rf "$build"
mkdir -p "$build/bin"
# The configure script asks for sdl2-config for this build type, though the tool never
# uses SDL: a stub that gives a version keeps the SDL packages out of the way.
cat > "$build/bin/sdl2-config" <<'STUB'
#!/bin/sh
case "$1" in
    --version) echo 2.0.0 ;;
esac
exit 0
STUB
chmod +x "$build/bin/sdl2-config"

(
    cd "$build"
    export PATH="$build/bin:$PATH"
    "$sources/$CONFIGURE_SCRIPT" --target="$REF_DATABASE_TARGET" --type="$REF_DATABASE_BUILD_TYPE" >"$build/configure.log" 2>&1 \
        || { tail -n 30 "$build/configure.log" >&2; echo "build-reference-tools.sh: configure failed" >&2; exit 1; }
    make -j"$(nproc)" >"$build/make.log" 2>&1 \
        || { tail -n 30 "$build/make.log" >&2; echo "build-reference-tools.sh: make failed" >&2; exit 1; }
)

if [ ! -f "$build/$REF_DATABASE_OUTPUT" ]; then
    echo "build-reference-tools.sh: the build did not make $REF_DATABASE_OUTPUT" >&2
    exit 1
fi
cp "$build/$REF_DATABASE_OUTPUT" "$out/database-tool"
chmod +x "$out/database-tool"

# It must run on an empty folder, with its output folder present, and end with 0.
trial="$(mktemp -d "${TMPDIR:-/tmp}/database-tool-trial.XXXXXX")"
mkdir -p "$trial/$REF_DATABASE_FOLDER"
if ! (cd "$trial" && TZ=UTC "$out/database-tool" >/dev/null 2>&1); then
    rm -rf "$trial"
    echo "build-reference-tools.sh: the database tool does not run on an empty folder" >&2
    exit 1
fi
rm -rf "$trial"
echo "== ready: $out/database-tool"

#!/bin/sh
# Tests of the Ipe XML file format.
#
# Usage: tests/fileformat/run-tests.sh [BINDIR]
#
# BINDIR is the directory containing ipetoipe and iperender (default:
# build/bin; set LD_LIBRARY_PATH to the matching lib directory).
# Needs xmlstarlet.
#
#   valid/       must validate against doc/ipe.dtd, must be read by ipetoipe
#                and iperender, and the XML written by ipetoipe must again
#                validate and must be stable when read and written again.
#   parse-only/  must be read by ipetoipe and iperender, but use features
#                that a DTD cannot express (such as x- elements).
#   invalid/     must be rejected by ipetoipe.
#
# The stylesheets in styles/ must validate against doc/ipe.dtd.

root=$(cd "$(dirname "$0")/../.." && pwd)
here="$root/tests/fileformat"
dtd="$root/doc/ipe.dtd"
bindir=$(cd "${1:-$root/build/bin}" && pwd) || exit 1
ipetoipe="$bindir/ipetoipe"
iperender="$bindir/iperender"

work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
cd "$work" || exit 1

failures=0
fail() {
    echo "FAIL: $*"
    failures=$((failures + 1))
}

# Number of occurrences of an element start tag
count() {
    grep -o "<$1\([[:space:]/>]\|\$\)" "$2" | wc -l
}

dtdvalid() {
    xmlstarlet val -d "$dtd" -e "$1" >val.log 2>&1 || {
        # xmlstarlet cannot resolve the DOCTYPE line, but that is not an error
        grep -v 'failed to load external entity\|^<!DOCTYPE\|^ *\^ *$' val.log
        return 1
    }
}

# LaTeX is not needed to parse a document, and CI machines do not have it.
# But iperender runs LaTeX for every document with text objects, page titles,
# page numbers, or section titles.  So a failure of iperender is accepted if
# and only if it was caused by LaTeX not being installed.
render() {
    f=$1
    for format in svg png; do
        if ! "$iperender" -$format "$f" render.$format >render.log 2>&1; then
            if grep -q 'error trying to run Pdflatex' render.log; then
                echo "  (LaTeX not available: $format rendering skipped)"
            else
                cat render.log
                fail "$f: iperender -$format"
            fi
        fi
    done
}

readable() {
    f=$1
    name=$(basename "$f" .ipe)
    "$ipetoipe" -xml "$f" "$work/$name.out1.ipe" >conv.log 2>&1 || {
        cat conv.log
        fail "$f: ipetoipe cannot read file"
        return 1
    }
    "$ipetoipe" -xml "$work/$name.out1.ipe" "$work/$name.out2.ipe" >conv.log 2>&1 || {
        cat conv.log
        fail "$f: ipetoipe cannot read its own output"
        return 1
    }
    cmp -s "$work/$name.out1.ipe" "$work/$name.out2.ipe" || {
        diff "$work/$name.out1.ipe" "$work/$name.out2.ipe" | head -20
        fail "$f: ipetoipe output is not stable"
    }
    for element in page group path text use image; do
        before=$(count "$element" "$f")
        after=$(count "$element" "$work/$name.out1.ipe")
        [ "$before" = "$after" ] ||
            fail "$f: $before <$element> elements, but $after in ipetoipe output"
    done
    render "$f"
    return 0
}

for f in "$here"/valid/*.ipe; do
    [ -e "$f" ] || continue
    echo "valid: ${f#$root/}"
    dtdvalid "$f" || fail "$f: not valid according to ipe.dtd"
    if readable "$f"; then
        name=$(basename "$f" .ipe)
        dtdvalid "$work/$name.out1.ipe" ||
            fail "$f: output of ipetoipe is not valid according to ipe.dtd"
        # a bitmap without ColorSpace attribute is RGB
        if [ "$name" = bitmap-default-colorspace ] &&
            ! grep -q 'ColorSpace="DeviceRGB"' "$work/$name.out1.ipe"; then
            fail "$f: bitmap without ColorSpace is not RGB"
        fi
    fi
done

for f in "$here"/parse-only/*.ipe; do
    [ -e "$f" ] || continue
    echo "parse-only: ${f#$root/}"
    readable "$f"
done

for f in "$here"/invalid/*.ipe; do
    [ -e "$f" ] || continue
    echo "invalid: ${f#$root/}"
    if "$ipetoipe" -xml "$f" "$work/invalid.ipe" >conv.log 2>&1; then
        fail "$f: ipetoipe accepts invalid file"
    fi
done

for f in "$root"/styles/*.isy "$root"/manual/samples/*.isy; do
    echo "stylesheet: ${f#$root/}"
    dtdvalid "$f" || fail "$f: not valid according to ipe.dtd"
done

if [ $failures -ne 0 ]; then
    echo "$failures failure(s)"
    exit 1
fi
echo "All file format tests passed"

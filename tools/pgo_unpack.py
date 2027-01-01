#!/usr/bin/env python3
"""Split uae3DSng.pgo, written by a training build (make release PGO=generate), into the .gcda files for PGO=use.

usage: pgo_unpack.py uae3DSng.pgo [output directory, default: pgo]
"""
import os
import sys

MAGIC = b"UAEPGO1\n"


def split(data):
    if not data.startswith(MAGIC):
        raise ValueError("not a uae3DSng profile")
    pos, files = len(MAGIC), []
    while True:
        end = data.find(b"\n", pos)
        if end < 0:
            raise ValueError("truncated: the END line is missing")
        name, number = data[pos:end].decode("ascii").split(" ")
        pos, number = end + 1, int(number)
        if name == "END":
            if number != len(files):
                raise ValueError("END says %d files, found %d" % (number, len(files)))
            return files
        if os.path.basename(name) != name or not name.endswith(".gcda"):
            raise ValueError("unexpected file name %r" % name)
        if pos + number > len(data):
            raise ValueError("truncated inside " + name)
        files.append((name, data[pos:pos + number]))
        pos += number


def main():
    if len(sys.argv) not in (2, 3):
        sys.exit(__doc__)
    out = sys.argv[2] if len(sys.argv) == 3 else "pgo"
    with open(sys.argv[1], "rb") as f:
        data = f.read()
    try:
        files = split(data)
    except ValueError as e:
        sys.exit("%s: %s" % (sys.argv[1], e))
    os.makedirs(out, exist_ok=True)
    for name, blob in files:
        with open(os.path.join(out, name), "wb") as f:
            f.write(blob)
    print("%d files written to %s/" % (len(files), out))


if __name__ == "__main__":
    main()

#!/usr/bin/env python3
"""Evict the given files from the page cache, without root.

`echo 3 > /proc/sys/vm/drop_caches` needs root and is a blunt instrument: it
throws away the whole system's cache, including the binaries and the LLVM
shared libraries, so a "cold" query then also pays to reload the process image.

posix_fadvise(POSIX_FADV_DONTNEED) drops the cached pages of one file and needs
no privileges at all. Cold then means what it should mean: the database has to
come off disk, while everything that is not under measurement stays warm.

Only clean pages are dropped, so the file is synced first. The databases are
read-only during a benchmark, so in practice there is nothing dirty anyway.
"""
import os
import sys


def drop(path: str) -> int:
    """Evict one file. Returns the number of bytes it covered."""
    fd = os.open(path, os.O_RDONLY)
    try:
        size = os.fstat(fd).st_size
        os.posix_fadvise(fd, 0, 0, os.POSIX_FADV_DONTNEED)
        return size
    finally:
        os.close(fd)


def walk(path: str):
    """A database may be a single file or a directory of them."""
    if os.path.isdir(path):
        for root, _dirs, files in os.walk(path):
            for name in files:
                yield os.path.join(root, name)
    else:
        yield path


def main(argv):
    if len(argv) < 2:
        sys.exit("usage: drop-cache.py <file-or-directory> ...")
    # Sync first: POSIX_FADV_DONTNEED silently keeps dirty pages.
    os.sync()
    total = 0
    for target in argv[1:]:
        for path in walk(target):
            try:
                total += drop(path)
            except OSError as e:
                print(f"drop-cache: {path}: {e}", file=sys.stderr)
                return 1
    if os.environ.get("BENCH_VERBOSE"):
        print(f"dropped {total/(1<<20):.0f} MiB", file=sys.stderr)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))

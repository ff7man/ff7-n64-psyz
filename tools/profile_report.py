#!/usr/bin/env python3
"""Summarise the PROFF/PROFS lines of a -DFF7_PROFILE=ON build.

usage: profile_report.py log ff7.elf [addr2line]
"""
import collections
import subprocess
import sys


def main():
    log, elf = sys.argv[1], sys.argv[2]
    addr2line = sys.argv[3] if len(sys.argv) > 3 else "mips64-elf-addr2line"
    pcs, tot = collections.Counter(), [0] * 7
    for line in open(log, errors="replace"):
        f = line.split()
        if "PROFS" in f:
            pcs.update(f[f.index("PROFS") + 1:])
        elif "PROFF" in f:
            v = f[f.index("PROFF") + 1:][:7]
            tot = [a + int(b) for a, b in zip(tot, v)]
    n = sum(pcs.values())
    if not n or not tot[0]:
        sys.exit("no profile lines")
    frames, us = tot[0], tot[1]
    print("%d frames, %.1f fps, %d samples, %.0f primitives and %.1f texture misses per frame"
          % (frames, frames * 1e6 / us, n, tot[5] / frames, tot[6] / frames))

    addrs = list(pcs)
    out = subprocess.run([addr2line, "-f", "-e", elf] + addrs, capture_output=True, text=True,
                         check=True).stdout.split("\n")
    funcs, files = collections.Counter(), collections.Counter()
    for i, a in enumerate(addrs):
        name, path = out[2 * i], out[2 * i + 1].rsplit(":", 1)[0]
        path = "/".join(path.split("/")[-2:])
        funcs["%s (%s)" % (name, path)] += pcs[a]
        files[path] += pcs[a]
    for title, c in (("by source file", files), ("by function", funcs)):
        print("\n%s" % title)
        for k, v in c.most_common(22):
            print("%5.1f%%  %s" % (100 * v / n, k))


if __name__ == "__main__":
    main()

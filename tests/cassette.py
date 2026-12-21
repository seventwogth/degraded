"""Exercise independent CLI runs, including replay after the source disappears."""
from pathlib import Path
import struct
import subprocess
import sys
import tempfile

import numpy as np


def check(root, exe):
    def run(*args, fail=False):
        result = subprocess.run([exe, *map(str, args)], cwd=root, capture_output=True)
        if (result.returncode != 0) != fail or result.returncode < 0:
            raise AssertionError((args, result.returncode, result.stderr))

    def samples(name):
        return np.fromfile(root/name, "<f4")

    rate = 48000
    n = rate//8
    t = np.arange(n)/rate
    np.sin(2*np.pi*1000*t).astype("<f4").tofile(root/"source")
    np.sin(2*np.pi*1700*t[:1500]).astype("<f4").tofile(root/"patch")
    drive = [48, 0, 0, 0, 0]
    record = ["source", rate, "--record", *drive, "--write", 1.6, 2, 16]
    marks = ["--drop", 4, .1, 1, "--tape-noise", 72, .002]
    erase = ["--at", 1.5, "--erase-mm", 1.5, 1.3, 16]
    write = ["--at", 1.5, "--overdub", "patch", .6, .7, 16]
    run(*record, *marks, "--save", "original", "--play", "a", *drive)
    original = (root/"original").read_bytes()
    run(*record, *erase, *write, *marks, "--save", "continuous")
    (root/"source").unlink()
    run("--load", "original", *erase, "--save", "erased")
    run("--load", "erased", *write, "--save", "edited")
    assert (root/"continuous").read_bytes() == (root/"edited").read_bytes()
    run("--load", "edited", "--play", "b", *drive, "--play", "fast", 96, 0, 0, 0, 0)
    a, b = samples("a"), samples("b")
    np.testing.assert_array_equal(a[:1500], b[:1500])
    np.testing.assert_array_equal(a[3000:], b[3000:])
    assert np.std(a[1500:3000]-b[1500:3000]) > .1
    np.testing.assert_array_equal(b[::2], samples("fast"))
    assert a[4000] == b[4000] == 0
    run("--load", "original", "--save", "original", fail=True)
    assert (root/"original").read_bytes() == original
    for flags in (["--at", 5, *write[2:]], ["--at", 4, "--erase-mm", 3, 1, 8],
                  ["--overdub", "patch", 1, 0, 1], ["--at", 1], ["--drop", 4, 1, .5]):
        run("--load", "original", *flags, "--save", "invalid", fail=True)
        assert not (root/"invalid").exists()

    # Preserve the nonuniform recording grid, including its last interval.
    motor = [47.625, 1.3, .8, .4, 20]
    run("patch", rate, "--record", *motor, "--write", 1, 1, 8, "--save", "grid",
        "--play", "before", *motor)
    run("--load", "grid", "--play", "after", *motor)
    np.testing.assert_array_equal(samples("before"), samples("after"))
    assert len(samples("after")) == 1500

    for data in (original[:-1], original+b"\0", b""):
        (root/"broken").write_bytes(data)
        run("--load", "broken", "--save", "invalid", fail=True)
    for offset, fmt, value in [(6, "B", 2), (8, "I", 0), (12, "I", 0),
                               (16, "Q", 2**64-1), (24, "Q", 2**64-1),
                               (40, "d", -1), (48, "d", 1), (56, "d", np.nan),
                               (80, "d", 1), (88, "d", np.inf), (280, "d", 0)]:
        data = bytearray(original)
        struct.pack_into("<"+fmt, data, offset, value)
        (root/"broken").write_bytes(data)
        run("--load", "broken", "--save", "invalid", fail=True)
    assert not (root/"invalid").exists()
    print("Partial erase and overwrite: identical tape images across three processes.")


with tempfile.TemporaryDirectory() as folder:
    check(Path(folder), Path(sys.argv[1]).resolve())

"""Saved VHS samples, fixed damage, header and timing validation."""
from pathlib import Path
import struct
import subprocess
import sys
import tempfile

import numpy as np


def check(exe, root):
    def run(folder, *flags, fail=False):
        result = subprocess.run([exe, "--out", folder, "--pal03", *map(str, flags)],
                                cwd=root, capture_output=True)
        if result.returncode not in ((1, 2) if fail else (0,)):
            raise AssertionError((flags, result.returncode, result.stderr))
        return root/folder

    fixture = run("source", "50i")
    src = root/"input.f32"
    with (fixture/"cvbs.f32").open("rb") as f:
        src.write_bytes(f.read(960000*4))
    (fixture/"cvbs.f32").unlink()
    path = root/"image.dgv"
    flags = ["replay", "--input", src, "--vhs", "worn", "--vhs-save", path,
             "--dropouts", 10, "--tape-seed", 387, "--vhs-scar", 48.02, 5.05, .06]
    deck = ["--seed", 76, "--tracking-um", 12, "--compensate"]
    fresh = run("fresh", *flags, *deck)
    data = path.read_bytes()
    run("exists", *flags, fail=True)
    src.unlink()
    load = ["tape", "--input", path]
    same = run("same", *load, "--vhs", "worn", *deck)
    assert not (same/"cvbs.f32").exists()
    for name in ("vhs.csv", "playback.f32", "fields.png", "lines.csv"):
        assert (fresh/name).read_bytes() == (same/name).read_bytes()
    # A different deck cannot change the permanent defect map.
    other = run("other", *load, "--vhs", "sp", "--seed", 101, "--tracking-um", 12)
    a, b = [np.genfromtxt(folder/"vhs.csv", names=True, delimiter=",") for folder in (same, other)]
    assert a["drop_length"].sum() > 0 and a["scar_length"].sum() > 0
    for col in ("drop_first", "drop_length", "scar_first", "scar_length"):
        np.testing.assert_array_equal(a[col], b[col])
    assert not np.array_equal(a["offset_samples"], b["offset_samples"])

    # The chroma delay must ignore both current and old damaged samples.
    # Concealment uses a different buffer further along the signal path.
    filtered = run("filtered", *load, "--vhs", "sp", "--seed", 101, "--tracking-um", 12,
                   "--chroma-2h", "--compensate")
    comb = np.genfromtxt(filtered/"vhs.csv", names=True, delimiter=",")
    j = np.arange(1248)
    bad = np.zeros((576, 1248), bool)
    for key in ("scar", "drop"):
        pos = j-b[key+"_first"][:, None]
        bad |= (pos >= 0) & (pos < b[key+"_length"][:, None])
    mid = np.r_[3:284, 290:572]
    expected = (~(bad[mid] | bad[mid-2])).sum(axis=1)
    np.testing.assert_array_equal(comb["comb_samples"][mid], expected)
    np.testing.assert_array_equal(comb["replaced"][mid], bad[mid].sum(axis=1))
    for key in ("main_rf", "mixed_rf", "side_chroma", "offset_samples"):
        np.testing.assert_array_equal(comb[key], b[key])

    # Reverse only the FM phase of the second track in a test copy.
    # A coherent pickup must change its output on the first track even
    # though neither individual RMS amplitude has changed.
    flipped = root/"phase.dgv"
    payload = bytearray(data)
    field = 480000
    point = np.frombuffer(payload, "<i2", offset=len(data)-field*8).reshape(field, 4)
    point[:, :2] *= -1
    flipped.write_bytes(payload)
    phase = run("phase", "tape", "--input", flipped, "--vhs", "worn", *deck)
    c = np.genfromtxt(phase/"vhs.csv", names=True, delimiter=",")
    for key in ("main_rf", "side_rf", "side_chroma"):
        np.testing.assert_array_equal(a[key], c[key])
    # |A+B|² + |A-B|² = 2 (|A|² + |B|²), allowing for CSV rounding.
    np.testing.assert_allclose(a["mixed_rf"]**2+c["mixed_rf"]**2,
                               2*(a["main_rf"]**2+a["side_rf"]**2), atol=6e-9, rtol=0)
    assert np.max(abs(a["mixed_rf"][:288]-c["mixed_rf"][:288])) > 1e-5
    assert (same/"playback.f32").read_bytes()[:4*field] != (phase/"playback.f32").read_bytes()[:4*field]

    for bad in (["--dropouts", 0], ["--tape-seed", 3], ["--vhs-save", "copy.dgv"],
                ["--vhs-scar", 1, 1, .05]):
        run("invalid", *load, *bad, fail=True)
    assert path.read_bytes() == data
    assert not (root/"copy.dgv").exists()

    broken = root/"broken.dgv"
    for invalid in (b"", data[:-1], data+b"X"):
        broken.write_bytes(invalid)
        run("invalid", "tape", "--input", broken, fail=True)
    # Header, first two active-line addresses, field metadata, blanking.
    for offset, fmt, value in [
            (6, "B", 2), (8, "I", 0), (12, "I", 1), (16, "Q", 2**64-1),
            (24, "Q", 2**64-1), (32, "Q", 0), (44, "I", 4), (48, "d", -1),
            (56, "d", np.nan), (64, "d", -1), (72, "d", np.inf),
            (80, "Q", 2**64-1), (88, "Q", 1), (96, "d", np.nan),
            (104, "d", np.inf), (112, "I", 666), (116, "H", 2), (118, "H", 5),
            (120, "Q", 33792), (156, "H", 3), (80+576*40, "f", np.inf)]:
        payload = bytearray(data)
        struct.pack_into("<"+fmt, payload, offset, value)
        broken.write_bytes(payload)
        run("invalid", "tape", "--input", broken, fail=True)
    assert not (root/"invalid").exists()


with tempfile.TemporaryDirectory() as folder:
    check(Path(sys.argv[1]).resolve(), Path(folder))

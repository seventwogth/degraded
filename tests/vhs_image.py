"""Saved VHS samples, fixed damage, header and timing validation."""
from pathlib import Path
import struct
import subprocess
import sys
import tempfile

import numpy as np


def check_edits(root, run, original, deck):
    # A clean donor with both bands in opposite phase. Its damage map
    # must never replace that of the worn destination.
    ms = 24000
    offset = len(original)-40*ms*8
    source = bytearray(original)
    source[40:80] = bytes(40)
    np.frombuffer(source, "<i2", offset=offset)[:] *= -1
    clip = root/"donor.dgv"
    clip.write_bytes(source)
    master = root/"image.dgv"
    passes = [
        ["--vhs-write", clip, 5, 5, 29, 1.3],
        ["--vhs-erase", 8, 28, .7],
        ["--vhs-write", clip, 12, 12, 15, .4, "--vhs-erase", 22, 2, 3],
    ]

    def edit(name, tape, flags):
        target = root/(name+".dgv")
        run(name, "tape", "--input", tape, *deck, *flags, "--vhs-save", target)
        return target

    once = edit("once", master, sum(passes, []))
    tape = master
    for i, flags in enumerate(passes):
        tape = edit(f"step{i}", tape, flags)
    mixed = tape.read_bytes()
    assert mixed[:8] == b"DGVHS\0\2\0" and mixed == once.read_bytes()
    assert clip.read_bytes() == source and master.read_bytes() == original
    run("loaded", "tape", "--input", tape, *deck)

    # A saturated transfer from a mixed donor exposes the projected
    # quadratures in v1. Check the sum before any demodulation or noise.
    flat = edit("flat", tape, ["--vhs-write", tape, 0, 0, 40, 3]).read_bytes()
    assert flat[:offset] == original[:offset]
    old = np.frombuffer(original, "<i2", offset=offset).reshape(40, ms, 4)
    # Cumulative switched fractions for 0.4, 0.7 and 1.3, in 1/65535.
    weak, mid, strong = 15975, 29225, 54977
    weight = np.full(40, 65535)
    weight[5:34] -= 2*strong
    weight[8:34] += mid
    weight[34:36] -= mid
    weight[12:27] -= weak
    weight[22:24] = 0
    expected = np.rint(old*weight[:, None, None]/65535).astype("<i2")
    assert flat[offset:] == expected.tobytes()
    for name in ("step2", "loaded", "flat"):
        for file in ("playback.f32", "fields.png", "vhs.csv"):
            assert (root/name/file).read_bytes() == (root/"once"/file).read_bytes()

    # The first run is plain. The next one stores donor and original.
    start = offset+16+5*ms*8
    assert struct.unpack_from("<QII", mixed, start) == (3*ms, 2, 65536+strong)
    last = start+16+3*ms*8
    broken = root/"bad-v2.dgv"
    for pos, fmt, value in [(start, "Q", 0), (start, "Q", 2**64-1),
                            (start+8, "I", 0), (start+8, "I", 65536),
                            (start+12, "I", 65536), (start+12, "I", 0x20001),
                            (last, "I", 65536+strong), (last, "I", 65535),
                            (last, "I", 0x1fffe)]:
        damaged = bytearray(mixed)
        struct.pack_into("<"+fmt, damaged, pos, value)
        broken.write_bytes(damaged)
        run("invalid", "tape", "--input", broken, fail=True)
    for damaged in (mixed[:-1], mixed+b"x"):
        broken.write_bytes(damaged)
        run("invalid", "tape", "--input", broken, fail=True)
    for flags in (["--vhs-erase", 39, 2, 1], ["--vhs-erase", 1, 0, 1],
                  ["--vhs-write", clip, 0, 20, 10, 3], ["--vhs-write", clip, 0, 0, 5, -1]):
        run("invalid", "tape", "--input", tape, *passes[0], *flags,
            "--vhs-save", "invalid.dgv", fail=True)
    assert not (root/"invalid.dgv").exists() and tape.read_bytes() == mixed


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
    assert struct.unpack_from("<I", data, 44)[0] == 3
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

    # Old images store the algorithm number, not the generated patches.
    # Loading them must not silently substitute the clustered distribution.
    for version in (1, 2):
        legacy = bytearray(data)
        struct.pack_into("<I", legacy, 44, version)
        if version == 1:
            struct.pack_into("<d", legacy, 48, 0)
        (root/"legacy.dgv").write_bytes(legacy)
        folder = run(f"map-{version}", "tape", "--input", "legacy.dgv", "--vhs", "worn", *deck)
        rows = np.genfromtxt(folder/"vhs.csv", names=True, delimiter=",")
        assert not np.array_equal(rows["drop_length"], a["drop_length"])
        np.testing.assert_array_equal(rows["offset_samples"], a["offset_samples"])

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
    check_edits(root, run, data, deck)

    broken = root/"broken.dgv"
    for invalid in (b"", data[:-1], data+b"X"):
        broken.write_bytes(invalid)
        run("invalid", "tape", "--input", broken, fail=True)
    # Header, first two active-line addresses, field metadata, blanking.
    for offset, fmt, value in [
            (6, "B", 2), (6, "B", 3), (8, "I", 0), (12, "I", 1), (16, "Q", 2**64-1),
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

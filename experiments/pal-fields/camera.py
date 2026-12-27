"""Short paired PAL exposures. Supply a new --out folder to retain evidence."""
import argparse
import csv
import json
from pathlib import Path
from subprocess import check_call, DEVNULL
from tempfile import TemporaryDirectory

import numpy as np
from PIL import Image


def rows(folder, name="camera.csv"):
    with (folder/name).open() as f:
        return list(csv.DictReader(f))


def series(folder, key):
    return np.array([float(r[key]) for r in rows(folder)])


def fields(folder):
    with Image.open(folder/"fields.png") as im:
        return np.array(im).reshape(-1, 288, 1248, 3)


def crt(folder):
    return np.memmap(folder/"crt.rgb", dtype=np.uint8, mode="r").reshape(-1, 576, 768, 3)


def mae(a, b):
    return float(np.mean(np.abs(a.astype(float)-b)))


def study(exe, root):
    report = {}
    fixed = ["--gain", "1"]
    screen = ["--crt-video", "--decay-ms", "6", "--exposure-ms", "20"]

    def render(name, data, *flags, mode="sensor", fps=50, height=0):
        out = root/name
        source = root/(name+".raw")
        data.tofile(source)
        camera = []
        if mode != "off":
            camera = ["--lens" if mode == "lens" else "--sensor-only", "--camera-log",
                      "--source-height", str(height)]
            if data.dtype != np.uint8:
                camera.append("--linear-rgb")
        check_call([exe, "--pal03", "video", "--input", source, "--out", out, "--input-size",
                    str(data.shape[2]), str(data.shape[1]), "--input-fps", str(fps),
                    *camera, *flags], stdout=DEVNULL)
        return out

    # 50 phases/s vs a held 25p source. The decoded moving site's centre
    # should only advance on fields with a new input sample.
    spot = np.zeros((4, 48, 64, 3), "<f4")
    for i in range(4):
        spot[i, 18:30, 8+12*i:12+12*i] = .5
    for fps, data, indices in [(25, spot[::2], [0, 0, 1, 1]), (50, spot, [0, 1, 2, 3])]:
        path = render(f"spot{fps}", data, *fixed, "--shutter-ms", "10", fps=fps)
        np.testing.assert_array_equal(series(path, "first_frame"), indices)
        np.testing.assert_array_equal(series(path, "last_frame"), indices)
        np.testing.assert_array_equal(series(path, "start_ms"), [0, 20, 40, 60])
        np.testing.assert_array_equal(series(path, "readout_ms"), [10, 30, 50, 70])
        np.testing.assert_allclose(series(path, "first_line_pts_ms"), [1.408, 21.44, 41.408, 61.44])
        np.testing.assert_allclose(series(path, "charge"), .25*48/(64*48), atol=1e-10)
        y = fields(path)[:, 90:190, :, 1].mean(axis=1)
        centres = y @ np.arange(1248)/y.sum(axis=1)
        target = (10+np.array(indices)*12*50/fps)*1248/64-.5
        np.testing.assert_allclose(centres, target, atol=2)

    # Same dark wall after two different prologues. Isolate each memory.
    wall = np.full((8, 72, 96, 3), .02, "<f4")
    lamp = wall.copy()
    lamp[0, 20:50, 5:29] = 4
    lamp[1, 20:50, 52:76] = 4
    dark = render("wall", wall, *fixed, *screen)
    clean = render("lamp", lamp, *fixed, *screen)
    lag = render("lag", lamp, *fixed, "--lag", ".5")
    auto = render("meter", lamp)
    smear = render("column", lamp, *fixed, "--ccd-smear", ".002")
    baseline = series(dark, "charge")
    np.testing.assert_allclose(series(clean, "charge")[2:], baseline[2:], atol=1e-10)
    np.testing.assert_array_equal(series(clean, "mean_code")[2:], series(dark, "mean_code")[2:])
    tail = series(lag, "charge")-baseline
    np.testing.assert_allclose(tail[2:], tail[1]*.5**np.arange(1, 7), atol=1e-10)
    assert tail[1] > .1
    meter = series(auto, "gain")
    assert meter[1] < 1 and meter[-1] > meter[1]
    np.testing.assert_allclose(np.log(meter[2:]/2.5), np.log(meter[1:-1]/2.5)*np.exp(-.02/.42),
                               atol=1e-9)
    assert series(smear, "peak_smear")[1] > .01
    assert series(smear, "peak_smear")[2] == 0
    assert series(smear, "mean_code")[1] > series(clean, "mean_code")[1]
    after = [mae(crt(clean)[i], crt(dark)[i]) for i in range(2, 8)]
    assert after[0] > after[-1]
    report["lamp"] = dict(charge_above_wall=tail.tolist(), gain=meter.tolist(),
                          smear=series(smear, "peak_smear").tolist(), crt_mae=after)

    # Same seed isolates read noise, changing the device isolates the
    # fixed column/hot-site pattern. A dark frame has no shot noise.
    black = np.zeros((2, 24, 32, 3), "<f4")
    def noise(name, camera, device):
        p = render(name, black, *fixed, "--sensor-noise", "1", "--camera-seed", str(camera),
                   "--device-seed", str(device))
        np.testing.assert_array_equal(series(p, "charge"), 0)
        return fields(p)
    base = noise("black", 1, 1)
    np.testing.assert_array_equal(base, noise("repeat", 1, 1))
    dynamic = mae(base, noise("other-shot", 2, 1))
    pattern = mae(base, noise("other-device", 1, 2))
    assert dynamic > 0 and pattern > 0
    report["dark"] = dict(dynamic_mae=dynamic, fixed_mae=pattern)


    # Red on grey. The camera stops at field 4 and the fine horizontal
    # bars in the lower strip expose the vertical chroma comb.
    red = np.full((8, 288, 384, 3), 100, np.uint8)
    for i in range(8):
        x = 100+min(i, 3)*20
        red[i, ::24] = 126
        red[i, :, x%24::24] = 126
        red[i, 72:200, x:x+80] = [210, 36, 36]
        red[i, 210:270:4, 110:280] = [210, 36, 36]
    direct = render("direct", red, mode="off")
    sensor = render("sensor", red, *fixed)
    lens = render("lens", red, *fixed, mode="lens")
    reduced = render("reduced", red, *fixed, mode="lens", height=256)
    tape = ["--vhs", "sp", "--dropouts", "0"]
    sp = render("sp", red, *fixed, *tape, mode="lens")
    comb = render("comb", red, *fixed, *tape, "--chroma-2h", mode="lens")
    # Reconstruct the direct 256-row bilinear source independently of
    # the C PAL encoder. Exclude the two half-lines from the measurement.
    def pre_pal(frame, parity):
        row = np.floor((np.arange(parity, 576, 2)+.5)*256/576)
        y = (row+.5)*288/256-.5
        x = np.clip((np.arange(1248)+.5)*384/1248-.5, 0, 383)
        i, j = y.astype(int), x.astype(int)
        stripe = frame[i]*(1-(y-i))[:, None, None]+frame[np.minimum(i+1, 287)]*(y-i)[:, None, None]
        return stripe[:, j]*(1-(x-j))[:, None]+stripe[:, np.minimum(j+1, 383)]*(x-j)[:, None]
    decoded = fields(direct)
    pal_error = [mae(decoded[i, 1:-1], pre_pal(red[i], i%2)[1:-1]) for i in range(4, 8)]

    def delta(a, b):
        return mae(fields(a)[4:], fields(b)[4:])
    report["grid"] = dict(pal_mae=float(np.mean(pal_error)), sensor_mae=delta(sensor, direct), optics_mae=delta(lens, sensor),
                          height_mae=delta(lens, reduced), sp_mae=delta(sp, lens),
                          comb_mae=delta(comb, sp))
    assert min(report["grid"].values()) > 0
    for name, path in [("pal", direct), ("lens", lens), ("sp", sp), ("comb", comb)]:
        rgb = fields(path).astype(float)
        y = rgb @ [.299, .587, .114]
        u, v = .493*(rgb[..., 2]-y), .877*(rgb[..., 0]-y)
        profile = v[:, 90:180].mean(axis=1)
        edge = np.argmax(profile > 40, axis=1)
        assert np.all(np.diff(edge[:4]) > 50) and np.ptp(edge[4:]) < 10
        # Rows with no grid crossing, edge around x=520 after the stop.
        mean = lambda a: a[4:, 90:180].mean(axis=(0, 1))
        gradient = abs(np.diff(mean(y)[500:540])).max()
        def tail_height(c):
            p = mean(c)
            return float(abs(p[506:520]-p[470:500].mean()).mean())
        report[name] = dict(edge=edge.tolist(), y_slope=float(gradient),
                            u_tail=tail_height(u), v_tail=tail_height(v),
                            vertical_v=float(v[4:, 218:260, 500:720].mean(axis=2).std()),
                            phase_mae=mae(rgb[4], rgb[6]), moving_mae=mae(rgb[0], rgb[2]))

    # A level step followed by five omitted H slots. V and colour are
    # tracked separately: missing H need not cause a loss of either lock.
    cut = np.full((8, 48, 64, 3), [180, 140, 80], np.uint8)
    cut[:3] = 30
    normal = render("uncut", cut, "--pll", mode="off")
    fault = render("splice", cut, "--omit-h", "63", ".32", mode="off")
    lines = rows(fault, "lines.csv")
    missing = [i for i, r in enumerate(lines) if r["h_sync"] == "0"]
    assert len(missing) == 5 and len(lines) == len(rows(normal, "lines.csv"))
    start = missing[0]
    assert all(r["h_sync"] == "1" for r in rows(normal, "lines.csv"))
    report["splice"] = {"missing_h": len(missing)}
    for key in ["h_sync", "h_locked", "v_locked", "c_locked"]:
        report["splice"][key+"_return_lines"] = next(
            i for i, r in enumerate(lines[start:]) if r[key] == "1")
    assert report["splice"]["h_sync_return_lines"] == 5
    assert all(r[k] == "1" for r in lines[start:start+6] for k in ("h_locked", "v_locked", "c_locked"))
    assert [int(r["field"]) for r in lines[::288]] == list(range(1, 9))

    (root/"metrics.json").write_text(json.dumps(report, indent=2)+"\n", encoding="utf8")
    print(json.dumps(report, indent=2))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("exe", type=Path)
    parser.add_argument("--out", type=Path)
    args = parser.parse_args()
    if args.out:
        args.out.mkdir(parents=True)
        study(args.exe.resolve(), args.out)
    else:
        with TemporaryDirectory() as folder:
            study(args.exe.resolve(), Path(folder))

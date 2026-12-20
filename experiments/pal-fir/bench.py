"""Compare the PAL-01 line filter on one luma plane. Requires GCC on Linux."""
import ctypes as ct
from pathlib import Path
import platform
import random
import subprocess
import sys
import tempfile
import time

import numpy as np

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent / "pal"))
import pal

FLAGS = ["gcc", "-std=c17", "-O3", "-march=native", "-ffp-contract=off", "-shared", "-fPIC"]
CUTOFF = 5e6


def main():
    x = np.ascontiguousarray(pal.pattern() @ pal.Y_WEIGHTS, dtype=np.float64)
    h = np.sinc(2 * CUTOFF / pal.FS * np.arange(-48, 49)) * np.hamming(97)
    h /= h.sum()
    flipped = h[::-1].copy()

    def original():
        return pal.lowpass(x, CUTOFF)

    def windows():
        rows = np.pad(x, ((0, 0), (48, 48)), mode="edge")
        view = np.lib.stride_tricks.sliding_window_view(rows, 97, axis=1)
        return np.einsum("ijk,k->ij", view, flipped, optimize=False)

    def flat():
        # Discard windows crossing the boundary between two padded lines.
        rows = np.pad(x, ((0, 0), (48, 48)), mode="edge")
        y = np.convolve(rows.ravel(), h, "same").reshape(rows.shape)
        return np.ascontiguousarray(y[:, 48:-48])

    print("Python", platform.python_version(), "NumPy", np.__version__, "shape", x.shape)
    print("GCC", subprocess.check_output(["gcc", "-dumpfullversion"], text=True).strip(), *FLAGS[1:])
    with tempfile.TemporaryDirectory() as tmp:
        so = Path(tmp) / "fir.so"
        subprocess.run([*FLAGS, str(HERE / "filter.c"), "-o", str(so)], check=True)
        fir = ct.CDLL(str(so)).fir
        array = np.ctypeslib.ndpointer(dtype=np.float64, flags="C_CONTIGUOUS")
        fir.argtypes = [array] * 4 + [ct.c_size_t] * 2
        fir.restype = None

        def native():
            out = np.empty_like(x)
            scratch = np.empty(x.shape[1] + 96)
            fir(x, h, out, scratch, *x.shape)
            return out

        methods = [original, windows, flat, native]
        ref = original()
        for method in methods:
            y = method()
            np.testing.assert_allclose(y, ref, rtol=0, atol=1e-12)
            print(method.__name__, "max absolute error", np.abs(y - ref).max())

        rng = random.Random(7219)
        stats = {fn.__name__: [] for fn in methods}
        for i in range(56):
            rng.shuffle(methods)
            for fn in methods:
                start = time.perf_counter_ns()
                fn()
                dt = (time.perf_counter_ns() - start) / 1e6
                if i >= 5:
                    stats[fn.__name__].append(dt)
        for key, timings in stats.items():
            print(key, "p10, median, p90 (ms)", np.percentile(timings, [10, 50, 90]))


if __name__ == "__main__":
    main()

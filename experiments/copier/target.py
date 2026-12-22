"""The PRINT-01 sheet and measurements. Pixel centres are integer coordinates."""
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFont, ImageOps

W, H = 1000, 740
MARKS = np.array([(x, y) for y in (36, H - 37) for x in (36, W - 37)])
CENTRE = MARKS.mean(axis=0)
PERIODS = (32, 16, 8, 4)
WIDTHS = (1, 2, 3, 4, 6, 8)
PHOTO = (72, 90, 520, 426)
FIELD = np.s_[90:585, 72:928]


def font(style, size):
    try:
        return ImageFont.truetype("DejaVu" + style + ".ttf", size)
    except OSError:
        return ImageFont.load_default()


def source(path):
    if path:
        with Image.open(path) as im:
            gray = ImageOps.exif_transpose(im).convert("L")
    else:
        with Image.open(Path(__file__).resolve().parents[1] / "studio" / "deck.jpg") as im:
            gray = im.crop((48, 188, 640, 632)).convert("L")
    return ImageOps.fit(gray, (448, 336), Image.Resampling.LANCZOS)


def target(path=None):
    # Set the reflectance of a synthetic print. The photo gets its own tone curve.
    canvas = Image.new("L", (W, H), 240)
    draw = ImageDraw.Draw(canvas)

    def text(x, y, label, size, style="Sans"):
        draw.text((x, y), label, fill=10, font=font(style, size))

    for x, y in MARKS:
        draw.rectangle([x-14, y-14, x+14, y+14], fill=10)
    text(71, 15, "DEGRADED", 38, "Sans-Bold")
    text(352, 30, "PHOTO" if path else "D-72    /    STUDIO", 19, "SansMono")
    text(721, 30, "PRINT   01 / 50", 22, "SansMono-Bold")
    draw.line((72, 70, 927, 70), 10, 3)
    text(72, 602, "Aa  012345   D-72", 43, "Serif")
    text(72, 670, "10 DOTS / MM       100 x 74 MM", 15, "SansMono")
    for size, y in [(30, 597), (20, 640), (14, 672), (10, 695)]:
        text(544, y, "Rr Ss 08 / Degraded", size, "Sans-Bold")
    a = np.asarray(canvas, dtype=float) / 255
    gray = ImageOps.autocontrast(source(path), cutoff=1)
    a[90:426, 72:520] = .04 + .90 * (np.asarray(gray) / 255) ** .66
    for j, period in enumerate(PERIODS):
        y = 90 + 56*j
        a[y:y+48, 544:928] = .5 + .3*np.sin(2*np.pi*np.arange(384)/period)
    a[330:426, 736:928] = .04
    for j, width in enumerate(WIDTHS):
        y = 338 + 16*j - width//2
        a[y:y+width, 552:728] = .04
        a[y:y+width, 744:920] = .94
    a[450:500, 72:928] = np.linspace(.04, .94, 856)
    for j in range(11):
        a[512:584, 72+78*j:150+78*j] = .05 + .09*j
    return a.astype("<f4")


def register(a):
    # Estimate the forward map only from marks, without consulting the commanded pose.
    measured = []
    for x, y in MARKS:
        region = a[y-30:y+31, x-30:x+31]
        weight = np.clip((.8 - region) / .6, 0, 1)
        if weight.sum() < 100 or weight.sum() > 2200:
            raise ValueError("Registration mark lost")
        offsets = np.arange(-30, 31)
        measured.append([x + weight.sum(0) @ offsets / weight.sum(),
                         y + weight.sum(1) @ offsets / weight.sum()])
    measured = np.asarray(measured)
    shift = measured.mean(0) - CENTRE
    relative = MARKS - CENTRE
    scale = ((measured - CENTRE) * relative).sum() / (relative**2).sum()
    residual = measured - (CENTRE + shift + scale*relative)
    error = np.sqrt(np.mean(np.sum(residual**2, axis=1)))
    # Resample once for measurement. No aligned data goes back to the copier.
    def grid(n, origin, delta):
        q = np.clip(origin + delta + scale*(np.arange(n)-origin), 0, n-1)
        i = np.minimum(q.astype(int), n-2)
        return i, (q-i).astype(np.float32)

    x, u = grid(W, CENTRE[0], shift[0])
    y, v = grid(H, CENTRE[1], shift[1])
    rows = (1-v[:, None])*a[y] + v[:, None]*a[y+1]
    aligned = (1-u)*rows[:, x] + u*rows[:, x+1]
    return aligned, dict(dx_px=shift[0], dy_px=shift[1], scale=scale, residual_px=error)


def strokes(a, reverse):
    x = 756 if reverse else 564
    minimum, gaps, missing = None, 0, 0
    result = {}
    for j, width in enumerate(WIDTHS):
        y = 338 + 16*j
        strip = a[y-7:y+7, x:x+152]
        ink = strip > .5 if reverse else strip < .5
        count = ink.sum(axis=0)
        present = count > 0
        if not present.any():
            missing += 1
        else:
            # Number of interior gaps. An entirely lost stroke is counted separately.
            gaps += np.count_nonzero(np.diff(present.astype(int)) == 1) - int(not present[0])
        if minimum is None and present.mean() >= .95:
            minimum = width
        result[f"width_{width}_px"] = count.mean()
    return dict(min_px=minimum, gaps=gaps, lost=missing, **result)


def metrics(a, original, previous):
    field = a[FIELD]
    m = dict(black_pct=100*np.mean(field < .5),
             mae_original=np.abs(field-original[FIELD]).mean(),
             mae_previous=np.abs(field-previous[FIELD]).mean(),
             midtone_pct=100*np.mean((a[460:490, 82:918] > .25) &
                                     (a[460:490, 82:918] < .75)))
    for j, period in enumerate(PERIODS):
        y = 90 + 56*j
        row = a[y+10:y+38, 576:896].mean(axis=0)
        m[f"amplitude_{period}"] = 2*abs(np.fft.rfft(row)[len(row)//period])/len(row)
    for j in range(11):
        patch = a[524:572, 84+78*j:138+78*j]
        m[f"mean_{j}"], m[f"variance_{j}"] = patch.mean(), patch.var()
    for name in ("dark", "light"):
        for key, value in strokes(a, name == "light").items():
            m[f"{name}_{key}"] = value
    return m

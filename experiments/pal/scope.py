"""Render measured line, spectrum and chroma samples to a standalone SVG."""
import numpy as np


def render(path, lines, uv):
    svg = ['<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 960 526" '
           'font-family="sans-serif" font-size="14" fill="#deedf8">',
           '<rect width="960" height="526" fill="#101e2c"/>']

    def label(x, y, text):
        svg.append(f'<text x="{x}" y="{y}">{text}</text>')

    def trace(x, y, color):
        points = " ".join(f"{a:.2f},{b:.2f}" for a, b in zip(x, y))
        svg.append(f'<polyline points="{points}" fill="none" stroke="{color}" stroke-width="1.3"/>')

    def grid(left, top, width, height, cols, rows):
        for x in np.linspace(left, left+width, cols+1):
            trace([x, x], [top, top+height], "#314658")
        for y in np.linspace(top, top+height, rows+1):
            trace([left, left+width], [y, y], "#314658")

    label(32, 29, "01   Напряжение, В   /   строка 1")
    grid(70, 48, 848, 150, 8, 5)
    for i in range(9):
        label(65+106*i, 219, str(i*8))
    label(875, 237, "мкс")
    for i in range(6):
        label(26, 53+30*i, f"{1.2-0.3*i:.1f}")
    trace(70+848*np.arange(lines.shape[1])/lines.shape[1], 168-100*lines[0], "#59e1d4")

    label(32, 267, "02   Спектр строки 1, дБ от максимума")
    grid(70, 288, 408, 180, 6, 4)
    row = lines[0]
    amplitude = np.abs(np.fft.rfft(row*np.hanning(len(row))))
    db = 20*np.log10(np.maximum(amplitude/amplitude.max(), 1e-4))
    trace(np.linspace(70, 478, len(db)), 288-2.25*db, "#eac269")
    for i in range(7):
        label(66+68*i, 491, str(2*i))
    for i in range(5):
        label(29, 293+45*i, str(-20*i))
    label(437, 512, "МГц")

    label(530, 267, "03   Цветность U, V   /   строка 1")
    grid(628, 288, 180, 180, 4, 4)
    label(712, 284, "V")
    label(819, 383, "U")
    label(598, 491, "−0.6")
    label(704, 491, "0")
    label(794, 491, "+0.6")
    for u, v in uv[0, 48:-48]:
        svg.append(f'<circle cx="{718+150*u:.2f}" cy="{378-150*v:.2f}" r="1.3" fill="#ff907d"/>')
    path.write_text("\n".join(svg + ["</svg>"]), encoding="utf-8")

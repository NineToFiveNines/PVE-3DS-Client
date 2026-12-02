# SPDX-License-Identifier: MIT
# Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z
import os
import sys
import wave

import numpy as np
from PIL import Image, ImageDraw, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
BEBAS = os.path.join(ROOT, "assets", "fonts", "bebas-neue-v16-latin-400.ttf")
INTER = os.path.join(ROOT, "assets", "fonts", "inter-variable.ttf")

GRAPHITE = (36, 39, 44)
ORANGE = (229, 112, 0)
GREEN = (63, 185, 80)

THEME = dict(
    outline=ORANGE, bar=ORANGE, led=GREEN,
    tile0=(45, 48, 54), tile1=GRAPHITE,
    bg=(27, 29, 33), filet=ORANGE, accent=ORANGE,
    ribbon=None, brand="BY NINETOFIVENINES",
    notes=[(0, 523), (.1, 659), (.2, 784), (.34, 1047)], pitch=1.0,
)

TILE = 112
BAR_X, BAR_W, BAR_H = 0.19, 0.62, 0.105
BAR_Y = (0.35, 0.52, 0.69)
W = (255, 255, 255, 255)


def _shape(S, inset):
    m = Image.new("L", (S, S), 0)
    d = ImageDraw.Draw(m)
    d.rounded_rectangle((inset, inset, S - 1 - inset, S - 1 - inset), radius=max(1, int(S * .23) - inset // 2), fill=255)
    r = S * .15 + inset
    d.ellipse((S / 2 - r, -r, S / 2 + r, r), fill=0)
    return m


def logo_tile(T, s):
    k = 4
    S = s * k
    line = int(S * .04)
    out = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    out.paste(Image.new("RGBA", (S, S), tuple(T["outline"]) + (255,)), (0, 0), _shape(S, 0))
    t = np.linspace(0, 1, S, dtype=np.float32)[:, None, None]
    col = np.array(T["tile0"], np.float32) * (1 - t) + np.array(T["tile1"], np.float32) * t
    grad = Image.fromarray(np.repeat(col, S, axis=1).astype(np.uint8), "RGB").convert("RGBA")
    out.paste(grad, (0, 0), _shape(S, line))
    if T.get("ribbon"):
        _ribbon(out, S, T["ribbon"])
    return out.resize((s, s), Image.LANCZOS)


def _ribbon(img, S, spec):
    rb = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    d = ImageDraw.Draw(rb)
    a, b = .36 * S, .60 * S
    d.polygon([(S - b, 0), (S - a, 0), (S, a), (S, b)], fill=tuple(spec["color"]) + (255,))
    f = ImageFont.truetype(INTER, int(S * .115))
    tx = Image.new("RGBA", (int(S * .4), int(S * .16)), (0, 0, 0, 0))
    ImageDraw.Draw(tx).text((tx.width // 2, tx.height // 2), spec["text"], font=f, fill=W, anchor="mm")
    tx = tx.rotate(-45, expand=True, resample=Image.BICUBIC)
    k = (a + b) / 2
    cx, cy = S - k / 2 - S * .005, k / 2 + S * .005
    rb.alpha_composite(tx, (int(cx - tx.width / 2), int(cy - tx.height / 2)))
    mask = np.array(_shape(S, 0), np.float32) / 255
    arr = np.array(rb, np.float32)
    arr[..., 3] *= mask
    img.alpha_composite(Image.fromarray(arr.astype(np.uint8), "RGBA"))


def logo_bar(T, w, h):
    k = 4
    im = Image.new("RGBA", (w * k, h * k), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    d.rounded_rectangle((0, 0, w * k - 1, h * k - 1), radius=h * k // 2, fill=tuple(T["bar"]) + (255,))
    for i in range(3):
        x = h * k * (.9 + i * .5)
        d.rounded_rectangle((x, h * k * .3, x + h * k * .16, h * k * .7), radius=h * k // 12, fill=(0, 0, 0, 70))
    r = h * k * .2
    cx, cy = w * k - h * k * .55, h * k / 2
    d.ellipse((cx - r, cy - r, cx + r, cy + r), fill=tuple(T["led"]) + (255,))
    return im.resize((w, h), Image.LANCZOS)


def logo_full(T, s):
    m = logo_tile(T, s)
    bw, bh = max(1, round(BAR_W * s)), max(1, round(BAR_H * s))
    bar = logo_bar(T, bw, bh)
    for y in BAR_Y:
        m.alpha_composite(bar, (round(BAR_X * s), round(y * s)))
    return m


def wordmark(T, h):
    f = ImageFont.truetype(BEBAS, int(h * 1.25))
    a, b = "Pocket", "VE"
    w1, w2 = f.getlength(a), f.getlength(b)
    im = Image.new("RGBA", (int(w1 + w2) + 4, int(h * 1.3)), (0, 0, 0, 0))
    g = ImageDraw.Draw(im)
    g.text((0, 0), a, font=f, fill=W)
    g.text((w1, 0), b, font=f, fill=tuple(T["accent"]) + (255,))
    return im.crop(im.getbbox())


def radial(size, color, power=2.0):
    yy, xx = np.mgrid[0:size, 0:size].astype(np.float32)
    dd = np.sqrt((xx - size / 2 + .5) ** 2 + (yy - size / 2 + .5) ** 2) / (size / 2)
    a = (np.clip(1 - dd, 0, 1) ** power * 255).astype(np.uint8)
    im = np.zeros((size, size, 4), np.uint8)
    im[..., 0], im[..., 1], im[..., 2], im[..., 3] = color[0], color[1], color[2], a
    return Image.fromarray(im, "RGBA")


def banner(T):
    bn = Image.new("RGBA", (256, 128), tuple(T["bg"]) + (255,))
    g = ImageDraw.Draw(bn)
    g.rectangle((0, 124, 256, 128), fill=tuple(T["filet"]) + (255,))
    bn.alpha_composite(logo_full(T, 68), (14, 30))
    wm = wordmark(T, 30)
    if wm.width > 150:
        wm = wm.resize((150, int(wm.height * 150 / wm.width)), Image.LANCZOS)
    bn.alpha_composite(wm, (96, 38))
    g.text((97, 76), "CLIENT FOR PROXMOX VE", font=ImageFont.truetype(INTER, 9), fill=(190, 196, 200, 255))
    g.text((97, 92), T["brand"], font=ImageFont.truetype(INTER, 9), fill=tuple(T["accent"]) + (255,))
    return bn


def icon(name, s=32):
    k = 4
    S = s * k
    im = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    lw = int(2.6 * k)
    if name == "server":
        for i in range(3):
            y = S * (.1 + i * .28)
            d.rounded_rectangle((S * .12, y, S * .88, y + S * .22), radius=S * .04, outline=W, width=lw)
            d.ellipse((S * .7, y + S * .07, S * .78, y + S * .15), fill=W)
    elif name == "plus":
        d.rounded_rectangle((S * .44, S * .14, S * .56, S * .86), radius=S * .05, fill=W)
        d.rounded_rectangle((S * .14, S * .44, S * .86, S * .56), radius=S * .05, fill=W)
    elif name == "info":
        d.ellipse((S * .08, S * .08, S * .92, S * .92), outline=W, width=lw)
        d.rectangle((S * .45, S * .42, S * .55, S * .74), fill=W)
        d.ellipse((S * .44, S * .24, S * .56, S * .36), fill=W)
    elif name == "ok":
        d.line([(S * .2, S * .52), (S * .42, S * .74), (S * .82, S * .28)], fill=W, width=int(lw * 1.3), joint="curve")
    return im.resize((s, s), Image.LANCZOS)


ICONS = ["server", "plus", "info", "ok"]


SR = 32728


def _env(n, a=0.005, r=0.08):
    t = np.arange(n) / SR
    return np.minimum(1, t / a) * np.exp(-t / r)


def tone(f, dur, r=0.06, a=0.004):
    n = int(SR * dur)
    t = np.arange(n) / SR
    return np.sin(2 * np.pi * f * t) * _env(n, a, r)


def mix(*parts):
    n = max(len(p) for p in parts)
    out = np.zeros(n)
    for p in parts:
        out[:len(p)] += p
    return out


def wav(path, x, stereo=False, rate=SR):
    x = np.clip(x, -1, 1)
    with wave.open(path, "wb") as w:
        pcm = (x * 32000).astype("<i2")
        if stereo:
            pcm = np.repeat(pcm[:, None], 2, axis=1)
        w.setnchannels(2 if stereo else 1)
        w.setsampwidth(2)
        w.setframerate(rate)
        w.writeframes(pcm.tobytes())


def jingle(T):
    return mix(*[np.concatenate([np.zeros(int(SR * t)), mix(tone(f, .7, .25), .3 * tone(f * 2, .5, .12))])
                 for t, f in T["notes"]])


def sprite_list(T):
    out = [("logo_tile", logo_tile(T, TILE)),
           ("logo_bar", logo_bar(T, round(BAR_W * TILE), round(BAR_H * TILE))),
           ("glow", radial(128, T["accent"], 1.6)),
           ("halo", radial(64, (255, 255, 255), 2.2))]
    out += [("ic_" + n, icon(n)) for n in ICONS]
    return out


def write_gfx_ids(names, path):
    with open(path, "w", newline="\n") as f:
        f.write("// SPDX-License-Identifier: MIT\n// Copyright (c) 2026 NineToFiveNines\n")
        f.write("// Generated by tools/make_assets.py - do not edit.\n#pragma once\nenum {\n")
        f.write("".join(f"\tSPR_{n.upper()} = {i},\n" for i, n in enumerate(names)))
        f.write(f"\tSPR_COUNT = {len(names)}\n}};\n")


def write_glyphs(path):
    cps = list(range(0x20, 0x7F)) + list(range(0xA0, 0x100)) + [0x2013, 0x2014, 0x2019, 0x201C, 0x201D, 0x2022, 0x2026,
                                                                0x20AC, 0x2192, 0x2191, 0x2193, 0x2190, 0x00B7, 0x2713,
                                                                0x203A, 0x2039, 0x0153, 0x0152, 0x00B0]
    i18n = os.path.join(ROOT, "romfs", "i18n")
    if os.path.isdir(i18n):
        for name in sorted(os.listdir(i18n)):
            if name.endswith(".txt"):
                with open(os.path.join(i18n, name), encoding="utf-8-sig") as t:
                    cps += [ord(ch) for ch in t.read() if ord(ch) >= 0x20]
    with open(path, "w") as f:
        f.write(" ".join(str(c) for c in sorted(set(cps))))


def write_glyphs_mono(path):
    cps = list(range(0x20, 0x7F)) + list(range(0xA0, 0x100)) + list(range(0x2010, 0x2028)) + list(range(0x2030, 0x203B))
    cps += [0x20AC, 0x2122, 0x2190, 0x2191, 0x2192, 0x2193, 0x2194, 0x2195, 0x21B5, 0x2212, 0x221E, 0x2248, 0x2260,
            0x2264, 0x2265, 0x25A0, 0x25A1, 0x25AA, 0x25B2, 0x25B6, 0x25BC, 0x25C0, 0x25C6, 0x25CB, 0x25CF, 0x2605,
            0x2713, 0x2714, 0x2717, 0x2718, 0x0152, 0x0153, 0xFFFD]
    with open(path, "w") as f:
        f.write(" ".join(str(c) for c in sorted(set(cps))))


def write_sfx(T, outdir):
    p = T["pitch"]
    os.makedirs(outdir, exist_ok=True)
    wav(os.path.join(outdir, "move.wav"), tone(2100 * p, 0.035, 0.01) * 0.3)
    wav(os.path.join(outdir, "select.wav"), np.concatenate([tone(1175 * p, 0.05, 0.03), tone(1760 * p, 0.09, 0.05)]) * 0.5)
    wav(os.path.join(outdir, "back.wav"), np.concatenate([tone(1320 * p, 0.04, 0.02), tone(880 * p, 0.07, 0.04)]) * 0.45)
    wav(os.path.join(outdir, "tab.wav"), (tone(784 * p, 0.07, 0.03) + 0.5 * tone(1568 * p, 0.07, 0.02)) * 0.45)
    wav(os.path.join(outdir, "ok.wav"), np.concatenate([tone(1047 * p, .07, .05), tone(1319 * p, .07, .05),
                                                       tone(1568 * p, .07, .05), tone(2093 * p, .2, .12)]) * 0.42)
    wav(os.path.join(outdir, "alert.wav"), np.concatenate([tone(740, .14, .1), np.zeros(int(SR * .05)), tone(554, .2, .15)]) * 0.5)
    wav(os.path.join(outdir, "tudum.wav"), np.tanh(jingle(T) * .9) * .7)


def save_icon(T, path):
    base = Image.new("RGBA", (48, 48), tuple(T["bg"]) + (255,))
    base.alpha_composite(logo_full(T, 48))
    base.convert("RGB").save(path)


def build():
    T = THEME
    A = lambda *p: os.path.join(ROOT, *p)
    for d in ("gfx/png", "romfs/sfx", "assets", "tools", "source"):
        os.makedirs(A(*d.split("/")), exist_ok=True)
    sprites = sprite_list(T)
    for n, im in sprites:
        im.save(A("gfx", "png", f"{n}.png"))
    with open(A("gfx", "sprites.t3s"), "w", newline="\n") as f:
        f.write("--atlas -f rgba8888 -z auto\n" + "\n".join(f"png/{n}.png" for n, _ in sprites) + "\n")
    write_gfx_ids([n for n, _ in sprites], A("source", "gfx_ids.h"))
    write_glyphs(A("tools", "glyphs.txt"))
    write_glyphs_mono(A("tools", "glyphs_mono.txt"))
    write_sfx(T, A("romfs", "sfx"))
    wav(A("assets", "banner.wav"), np.tanh(jingle(T) * .9) * .6, stereo=True, rate=32000)
    save_icon(T, A("assets", "icon.png"))
    banner(T).convert("RGB").save(A("assets", "banner.png"))
    print(f"{len(sprites)} sprites, sounds, icon, banner OK")


if __name__ == "__main__":
    build()
    sys.exit(0)

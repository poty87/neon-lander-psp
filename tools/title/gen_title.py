#!/usr/bin/env python3
"""Rigenera title_tex.h (logo NEON LANDER e sottotitolo, come nella locandina).

1. Renderizza title.html con un browser headless (font Orbitron Black e Silkscreen
   da Google Fonts), una volta a 4x e una a 1x, 512x160:
     msedge --headless=new --hide-scrollbars --window-size=512,160 \
            --force-device-scale-factor=4 --virtual-time-budget=8000 \
            --screenshot=raw4x.png title.html
     (idem con --force-device-scale-factor=1 --screenshot=raw1x.png)
   (e a 1x con title.html?s=<sottotitolo inglese> --screenshot=raw1x_en.png)
2. python gen_title.py  ->  ../../title_tex.h
Le texture sono maschere a 8 bit (nucleo + alone); il colore lo mette il gioco.
"""
from PIL import Image, ImageFilter
import numpy as np

a = Image.open('raw4x.png').convert('L').resize((512, 160), Image.LANCZOS)
b = Image.open('raw1x.png').convert('L')
tcore = np.array(a.crop((0, 0, 512, 128)), dtype=np.float32) / 255
score = np.array(b.crop((0, 128, 512, 160)), dtype=np.float32) / 255
# sottotitolo inglese: title.html?s=LAND.%20SURVIVE.%20TAKE%20OFF%20AGAIN. a 1x -> raw1x_en.png
c = Image.open('raw1x_en.png').convert('L')
score_en = np.array(c.crop((0, 128, 512, 160)), dtype=np.float32) / 255


def blur(arr, r):
    im = Image.fromarray((arr * 255).astype(np.uint8)).filter(ImageFilter.GaussianBlur(r))
    return np.array(im, dtype=np.float32) / 255


# alone come il text-shadow della locandina (6/22/54 px scalati)
tg = np.clip(blur(tcore, 2.2) * 1.1 + blur(tcore, 8) * 1.2 + blur(tcore, 19) * 1.4, 0, 1)
sg = np.clip(blur(score, 4) * 1.6, 0, 1)
sg_en = np.clip(blur(score_en, 4) * 1.6, 0, 1)


def arr(name, x):
    v = (np.clip(x, 0, 1) * 255 + 0.5).astype(np.uint8).flatten()
    lines = [','.join(str(int(t)) for t in v[i:i + 32]) for i in range(0, len(v), 32)]
    return f"static const unsigned char {name}[{len(v)}] __attribute__((aligned(16))) = {{\n" + ",\n".join(lines) + "\n};\n"


with open('../../title_tex.h', 'w') as f:
    f.write("/* generato da tools/title (Orbitron Black + Silkscreen, come la locandina) */\n")
    for n, x in (('TT_CORE', tcore), ('TT_GLOW', tg), ('TS_CORE', score), ('TS_GLOW', sg),
                 ('TS_CORE_EN', score_en), ('TS_GLOW_EN', sg_en)):
        f.write(arr(n, x))
print('title_tex.h scritto')

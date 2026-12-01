#!/usr/bin/env python3
"""Turn the panel photo into the Taurus 2000 faceplate.

  python3 make_faceplate.py photo.jpg

Writes faceplate.png (2x the photo's resolution) and layout.json (every control's
position on it), both used by the plugin and the Android app. The moving parts
(knobs, slider caps, the octave switch, button lights, LEDs) are drawn live on top,
so here the slider caps are removed, and the maker's logo and voice name are replaced
with Taurus 2000 branding.
"""
import json, os, sys
from PIL import Image, ImageDraw, ImageFont, ImageFilter

HERE = os.path.dirname(os.path.abspath(__file__))
SRC = sys.argv[1]
TOP, BOTTOM = 248, 486          # the panel's rows in the photo
SCALE = 2
FONT = os.path.join(HERE, 'Michroma-Regular.ttf')

# --- controls, in photo pixels ---
KNOBS = {  # name: (x, y, radius of the skirt)
    'volume': (74, 342, 24), 'tune': (180, 303, 17), 'beat': (179, 367, 17), 'filter': (677, 344, 25)}
SLIDERS = {  # name: x of the slot; travel is SLIDER_TOP (10) .. SLIDER_BOTTOM (0)
    'glide': 219, 'mix': 275, 'oscb': 301, 'attack': 327, 'sustain': 353, 'decay': 379,
    'cutoff': 405, 'emphasis': 431, 'camount': 457, 'cattack': 483, 'cdecay': 509}
SLIDER_TOP, SLIDER_BOTTOM, SLOT_TOP, SLOT_BOTTOM = 305, 365, 299, 371
RED_LEDS = {'attack', 'sustain', 'decay'}   # the VOLUME group's slider LEDs are red
BUTTONS = {  # name: (x, y, colour family)
    'variable': (76, 438, 'pink'), 'taurus': (176, 438, 'blue'), 'tuba': (275, 438, 'blue'), 'bass': (374, 438, 'blue'),
    'glideon': (474, 438, 'pink'), 'decayon': (574, 438, 'pink'), 'octaveon': (673, 438, 'pink')}
BUTTON_SIZE = 23
OCTAVE_SWITCH = {'x': 250, 'y': {'lo': 342, 'mid': 335, 'hi': 328}, 'w': 9, 'h': 24, 'cy': 335}
JACKS = {'midi': (49, 283, 13), 'phones': (111, 280, 7), 'pitchcv': (647, 282, 8), 'filtercv': (674, 282, 8), 'gate': (700, 282, 8)}
JACK_LEDS = {'pitchcv': (647, 270), 'filtercv': (674, 270), 'gate': (700, 270), 'midi': (72, 266)}

im = Image.open(SRC).convert('RGB')
px = im.load()

# 1. remove the slider caps: copy each slot's rows from two tick-spaces away (ticks every ~10.9 px)
#    over the cap and its glow, so the slot and its tick marks continue unbroken
for name, x in SLIDERS.items():
    col = [sum(px[x, y]) for y in range(SLOT_TOP, SLOT_BOTTOM)]
    cy = SLOT_TOP + col.index(max(col))                 # the lit cap is the brightest spot in the slot
    for dy in range(-9, 10):
        y = cy + dy
        if not SLOT_TOP - 2 <= y <= SLOT_BOTTOM + 2: continue
        src = y + 22 if cy < (SLOT_TOP + SLOT_BOTTOM) / 2 else y - 22
        for dx in range(-5, 5):
            px[x + dx, y] = px[x + dx, src]
    # repaint the slot itself as a clean dark groove
    d = ImageDraw.Draw(im)
    d.rounded_rectangle((x - 3, SLOT_TOP, x + 3, SLOT_BOTTOM), radius=3, fill=(10, 10, 11))

d = ImageDraw.Draw(im)
# 2. the maker's logo and model name -> panel black (branding goes on after upscaling)
# fill with the panel's own colour: the median of the dark background around the logo
bg = [px[x, y] for x in range(536, 603) for y in range(289, 385) if sum(px[x, y]) < 150]
panel = tuple(sorted(c[i] for c in bg)[len(bg) // 2] for i in range(3))
d.rectangle((536, 289, 602, 384), fill=panel)
# 3. the 'TORO' voice label -> 'TAURUS' (the original's name for that voice)
grey = px[150, 456]
d.rectangle((158, 450, 195, 462), fill=grey)

# upscale, with a little sharpening to keep the panel lettering crisp
im = im.crop((0, TOP, im.width, BOTTOM))
im = im.resize((im.width * SCALE, im.height * SCALE), Image.LANCZOS)
im = im.filter(ImageFilter.UnsharpMask(radius=1.6, percent=60, threshold=2))
d = ImageDraw.Draw(im)
S = lambda x, y: (x * SCALE, (y - TOP) * SCALE)

def text(cx, cy, s, size, fill=(236, 236, 236), spacing=0, bold=1):
    f = ImageFont.truetype(FONT, size)
    w = d.textlength(s, font=f) + spacing * (len(s) - 1)
    x = cx - w / 2
    for ch in s:
        d.text((x, cy), ch, font=f, fill=fill, anchor='lm', stroke_width=bold, stroke_fill=fill)
        x += d.textlength(ch, font=f) + spacing

# new branding where the logo was
x, y = S(569, 318); text(x, y, 'TAURUS', 18, spacing=2)
x, y = S(569, 337); text(x, y, '2000', 22, fill=(214, 60, 52), spacing=4)
x, y = S(569, 356); text(x, y, 'BASS PEDALS', 7, fill=(170, 170, 170), spacing=2, bold=0)
x, y = S(176.5, 456.5); text(x, y, 'TAURUS', 12, spacing=1)

im.save(os.path.join(HERE, 'faceplate.png'), optimize=True)

def P(x, y): return [round(x * SCALE, 1), round((y - TOP) * SCALE, 1)]
layout = {
    'width': im.width, 'height': im.height,
    'knobs': {k: {'pos': P(x, y), 'r': r * SCALE} for k, (x, y, r) in KNOBS.items()},
    'sliders': {k: {'x': x * SCALE, 'top': (SLIDER_TOP - TOP) * SCALE, 'bottom': (SLIDER_BOTTOM - TOP) * SCALE,
                    'led': 'red' if k in RED_LEDS else 'white'} for k, x in SLIDERS.items()},
    'buttons': {k: {'pos': P(x, y), 'size': BUTTON_SIZE * SCALE, 'color': c} for k, (x, y, c) in BUTTONS.items()},
    'octaveSwitch': {'x': OCTAVE_SWITCH['x'] * SCALE, 'w': OCTAVE_SWITCH['w'] * SCALE, 'h': OCTAVE_SWITCH['h'] * SCALE,
                     'cy': (OCTAVE_SWITCH['cy'] - TOP) * SCALE,
                     'stops': {k: (v - TOP) * SCALE for k, v in OCTAVE_SWITCH['y'].items()}},
    'jacks': {k: {'pos': P(x, y), 'r': r * SCALE} for k, (x, y, r) in JACKS.items()},
    'leds': {k: P(x, y) for k, (x, y) in JACK_LEDS.items()},
}
json.dump(layout, open(os.path.join(HERE, 'layout.json'), 'w'), indent=1)
print('faceplate', im.size)

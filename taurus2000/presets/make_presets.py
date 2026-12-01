#!/usr/bin/env python3
"""The 100 factory presets, written as panel settings (0-10 like the sliders and knobs),
turned into presets.json (Android app) and ../dsp/presets.h (VST3).

Presets named after artists or records are our own approximations of those famous Taurus
pedal sounds, programmed by ear from the recordings; they are not official patches.
"""
import json, os

HERE = os.path.dirname(os.path.abspath(__file__))
ORDER = ['volume', 'tune', 'beat', 'glide', 'octave', 'mix', 'oscb', 'attack', 'sustain', 'decay',
         'cutoff', 'emphasis', 'camount', 'cattack', 'cdecay', 'filter', 'glideon', 'decayon', 'octaveon', 'mode']
# panel defaults, in panel units: knobs/sliders 0-10, octave LO/MID/HI, osc B in semitones, switches 0/1
BASE = dict(volume=7, tune=5, beat=3, glide=3, octave='MID', mix=5, oscb=0, attack=0.3, sustain=8, decay=4,
            cutoff=4.5, emphasis=3, camount=5, cattack=0.3, cdecay=4, filter=5, glideon=0, decayon=1, octaveon=0, mode='VARIABLE')
MODES = ['VARIABLE', 'TAURUS', 'TUBA', 'BASS']

def norm(p):
    v = {}
    for k in ORDER:
        x = p[k]
        if k == 'octave': v[k] = {'LO': 0.0, 'MID': 0.5, 'HI': 1.0}[x]
        elif k == 'oscb': v[k] = round((x + 12) / 24, 4)
        elif k in ('glideon', 'decayon', 'octaveon'): v[k] = float(x)
        elif k == 'mode': v[k] = MODES.index(x) / 3
        else: v[k] = round(max(0, min(10, x)) / 10, 4)
    return v

P = []
def add(name, category, **kw):
    p = dict(BASE); p.update(kw); P.append((name, category, p))

# ---- the panel voices ----
add('Variable (Init)', 'Panel')
add('Taurus', 'Panel', mode='TAURUS')
add('Tuba', 'Panel', mode='TUBA')
add('Bass', 'Panel', mode='BASS')

# ---- famous Taurus sounds (our approximations) ----
add('Xanadu Pedals (Rush)', 'Classic', beat=4.5, cutoff=3.6, emphasis=3.5, camount=6, cattack=1.5, cdecay=6, attack=1.2, sustain=9, decay=7)
add('Closer to the Heart (Rush)', 'Classic', beat=3.5, cutoff=4.2, emphasis=2.5, camount=4.5, cattack=0.8, cdecay=5, attack=0.6, sustain=8.5, decay=6)
add('Subdivisions Floor (Rush)', 'Classic', beat=5, cutoff=3.2, emphasis=4, camount=6.5, cattack=0.2, cdecay=3.5, attack=0.1, sustain=7, decay=5, octave='LO')
add('La Villa Strangiato (Rush)', 'Classic', beat=4, cutoff=5, emphasis=5, camount=5, cattack=0.2, cdecay=3, attack=0.1, sustain=6, decay=4)
add('Afterglow Wall (Genesis)', 'Classic', beat=5.5, mix=5, cutoff=3.4, emphasis=2, camount=5, cattack=3, cdecay=7, attack=3.5, sustain=10, decay=8)
add('Squonk Floor (Genesis)', 'Classic', beat=3, cutoff=3.8, emphasis=3, camount=6, cattack=0.3, cdecay=4.5, attack=0.2, sustain=8, decay=5)
add('Dance on a Volcano (Genesis)', 'Classic', beat=4, cutoff=4.6, emphasis=5.5, camount=7, cattack=0.1, cdecay=2.8, attack=0.05, sustain=6, decay=3.5)
add('Ripples Swell (Genesis)', 'Classic', beat=3.8, cutoff=2.8, emphasis=1.5, camount=4, cattack=4, cdecay=8, attack=4.5, sustain=10, decay=8.5)
add('Firth Pedal (Genesis)', 'Classic', beat=4.2, cutoff=4, emphasis=3.2, camount=5.5, cattack=1, cdecay=5.5, attack=0.8, sustain=9, decay=6.5)
add('Awaken Drone (Yes)', 'Classic', beat=6, cutoff=3, emphasis=2.5, camount=3, cattack=5, cdecay=9, attack=5, sustain=10, decay=9.5, octave='LO')
add('Going for the One (Yes)', 'Classic', beat=3, cutoff=5.2, emphasis=4.5, camount=6, cattack=0.1, cdecay=3, attack=0.05, sustain=7, decay=4)
add('Gates of Delirium (Yes)', 'Classic', beat=4.8, cutoff=4.4, emphasis=6, camount=6.5, cattack=0.6, cdecay=4.2, attack=0.3, sustain=8, decay=5)
add('Synchronicity Pedal (The Police)', 'Classic', beat=2.5, cutoff=4.8, emphasis=3, camount=5, cattack=0.1, cdecay=3.2, attack=0.05, sustain=7.5, decay=4)
add('Walking in Your Footsteps (The Police)', 'Classic', beat=3.2, cutoff=3, emphasis=2, camount=4, cattack=2, cdecay=6, attack=2.5, sustain=9.5, decay=7, octave='LO')
add('Achilles Pedal (Led Zeppelin)', 'Classic', beat=3.6, cutoff=5, emphasis=4, camount=6, cattack=0.2, cdecay=3.6, attack=0.1, sustain=8, decay=4.5)
add('In the Evening Floor (Led Zeppelin)', 'Classic', beat=4.4, cutoff=3.8, emphasis=3.5, camount=6, cattack=1.2, cdecay=6, attack=1, sustain=9, decay=6.5)
add('Kashmir Live Drone (Led Zeppelin)', 'Classic', beat=5, cutoff=3.4, emphasis=2.5, camount=4, cattack=3, cdecay=7.5, attack=2.5, sustain=10, decay=8)
add('Stadium Rock Root', 'Classic', beat=3.5, cutoff=4.5, emphasis=3, camount=5, cattack=0.3, cdecay=4, attack=0.1, sustain=8.5, decay=5)
add('Prog Cathedral', 'Classic', beat=5.5, cutoff=3, emphasis=2, camount=4.5, cattack=4, cdecay=8, attack=4, sustain=10, decay=9)
add('New Wave Pulse', 'Classic', beat=2, cutoff=5.5, emphasis=5, camount=6, cattack=0.05, cdecay=2.4, attack=0.03, sustain=5, decay=3, decayon=0)
add('Arena Swell', 'Classic', beat=4.6, cutoff=3.2, emphasis=2.8, camount=5.5, cattack=2.5, cdecay=6.5, attack=2.2, sustain=9.5, decay=7.5)
add('Seventies Low End', 'Classic', beat=3.4, cutoff=4.2, emphasis=3.5, camount=5, cattack=0.4, cdecay=4.4, attack=0.2, sustain=8, decay=5)

# ---- basses ----
for i, (n, kw) in enumerate([
    ('Pluck Bass', dict(cutoff=3.8, emphasis=4, camount=6.5, cattack=0.05, cdecay=2.6, attack=0.02, sustain=3, decay=3.2, beat=1.5)),
    ('Round Bass', dict(cutoff=3.2, emphasis=1.5, camount=3.5, cattack=0.1, cdecay=4, attack=0.1, sustain=8, decay=4, beat=1)),
    ('Funk Pedal', dict(cutoff=4.2, emphasis=6.5, camount=7.5, cattack=0.02, cdecay=2, attack=0.02, sustain=4, decay=2.5, beat=1.8, decayon=0)),
    ('Dub Sub', dict(cutoff=2.2, emphasis=1, camount=2, cattack=0.1, cdecay=5, attack=0.2, sustain=10, decay=5, beat=0.5, octave='LO')),
    ('Rubber Bass', dict(cutoff=3.5, emphasis=5.5, camount=6, cattack=0.4, cdecay=3, attack=0.05, sustain=6, decay=3.5, beat=2)),
    ('Growl Bass', dict(cutoff=4.8, emphasis=7, camount=5.5, cattack=0.1, cdecay=3.4, attack=0.05, sustain=8, decay=4, beat=4.5)),
    ('Sync-ish Bass', dict(oscb=7, mix=6, cutoff=4.4, emphasis=4, camount=6, cattack=0.05, cdecay=2.8, attack=0.03, sustain=6, decay=3.2)),
    ('Octave Bass', dict(oscb=12, mix=6.5, cutoff=4.6, emphasis=3, camount=5.5, cattack=0.05, cdecay=3, attack=0.03, sustain=7, decay=3.5)),
    ('Fifth Bass', dict(oscb=7, mix=5, cutoff=4, emphasis=2.5, camount=4.5, cattack=0.1, cdecay=3.8, attack=0.05, sustain=8, decay=4)),
    ('Disco Octaves', dict(octaveon=1, cutoff=5, emphasis=4.5, camount=6, cattack=0.02, cdecay=2.2, attack=0.02, sustain=4, decay=2.5, beat=1.5)),
    ('Thump', dict(cutoff=2.6, emphasis=2, camount=7.5, cattack=0.01, cdecay=1.6, attack=0.01, sustain=2, decay=2.4, beat=1)),
    ('Wooden Bass', dict(cutoff=3.4, emphasis=3.5, camount=5, cattack=0.05, cdecay=2.2, attack=0.03, sustain=2.5, decay=2.8, beat=0.8, mix=7)),
    ('Picked Bass', dict(cutoff=4.4, emphasis=3, camount=6.5, cattack=0.01, cdecay=2, attack=0.01, sustain=6, decay=3, beat=2.2)),
    ('Muted Bass', dict(cutoff=2.8, emphasis=2, camount=4, cattack=0.05, cdecay=1.8, attack=0.03, sustain=3, decay=2, beat=1, decayon=0)),
    ('Rez Bass', dict(cutoff=3, emphasis=8.2, camount=6, cattack=0.1, cdecay=3, attack=0.05, sustain=7, decay=3.5, beat=1.5)),
    ('Square-ish Bass', dict(oscb=12, mix=5, beat=0, cutoff=4, emphasis=2, camount=4.5, cattack=0.05, cdecay=3, attack=0.03, sustain=8, decay=3.5)),
]): add(n, 'Bass', **kw)

# ---- swells and pads ----
for n, kw in [
    ('Slow Swell', dict(attack=5, sustain=10, decay=7, cattack=5, cdecay=8, cutoff=3, emphasis=2, camount=5, beat=4)),
    ('Brass Floor', dict(attack=1.5, sustain=9, decay=5, cattack=1.8, cdecay=5, cutoff=3.6, emphasis=1.5, camount=5.5, beat=2.5, mix=6)),
    ('Organ Pedal', dict(attack=0.2, sustain=10, decay=1.5, cattack=0.1, cdecay=3, cutoff=5.5, emphasis=0.5, camount=1, beat=1.2, oscb=12, mix=5)),
    ('String Floor', dict(attack=3, sustain=9.5, decay=7, cattack=3, cdecay=7, cutoff=4.2, emphasis=1.5, camount=3, beat=6)),
    ('Choir Bed', dict(attack=4, sustain=10, decay=8, cattack=4.5, cdecay=8, cutoff=3.8, emphasis=3, camount=2.5, beat=5, oscb=7)),
    ('Horn Section Low', dict(attack=0.8, sustain=8, decay=4.5, cattack=1.2, cdecay=4, cutoff=3.4, emphasis=2, camount=6, beat=3)),
    ('Glass Floor', dict(attack=2, sustain=9, decay=7, cattack=0.3, cdecay=6, cutoff=5.5, emphasis=6.5, camount=3, beat=2, octaveon=1)),
    ('Velvet Pad', dict(attack=3.5, sustain=10, decay=6.5, cattack=3.5, cdecay=7, cutoff=2.8, emphasis=1, camount=3.5, beat=4.5)),
    ('Wide Fifths', dict(oscb=7, attack=2.5, sustain=10, decay=6, cattack=2.5, cdecay=6, cutoff=3.6, emphasis=2, camount=4, beat=3)),
    ('Octave Swell', dict(oscb=12, attack=3, sustain=10, decay=7, cattack=3, cdecay=7, cutoff=3.4, emphasis=2.5, camount=5, beat=3.5)),
    ('Sub Swell', dict(octave='LO', attack=4, sustain=10, decay=7, cattack=4, cdecay=7, cutoff=2.6, emphasis=1.5, camount=4.5, beat=3)),
    ('Sunrise', dict(attack=6, sustain=10, decay=8, cattack=7, cdecay=9, cutoff=2.2, emphasis=3.5, camount=7, beat=5)),
]: add(n, 'Swell', **kw)

# ---- drones and textures ----
for n, kw in [
    ('Cathedral Floor', dict(attack=4, sustain=10, decay=9.5, cattack=4, cdecay=9, cutoff=3.2, emphasis=2, camount=3, beat=6, octave='LO')),
    ('Earthquake', dict(octave='LO', attack=1, sustain=10, decay=8, cattack=0.5, cdecay=7, cutoff=2.4, emphasis=4, camount=4, beat=7.5)),
    ('Bunker Rumble', dict(octave='LO', attack=2, sustain=10, decay=9, cattack=2, cdecay=8, cutoff=1.8, emphasis=2.5, camount=2, beat=8.5)),
    ('Dinosaur Walk', dict(octave='LO', attack=0.3, sustain=9, decay=5, cattack=0.3, cdecay=4.5, cutoff=2.8, emphasis=5.5, camount=5, beat=6)),
    ('Space Station', dict(attack=5, sustain=10, decay=9, cattack=6, cdecay=9.5, cutoff=3.8, emphasis=7.5, camount=4, beat=7, oscb=7)),
    ('Engine Room', dict(attack=0.5, sustain=10, decay=6, cattack=0.5, cdecay=5, cutoff=3, emphasis=6, camount=2.5, beat=9)),
    ('Undertow', dict(attack=3, sustain=10, decay=8, cattack=5, cdecay=8, cutoff=2.4, emphasis=5, camount=4.5, beat=5.5, oscb=-12)),
    ('Thunder Bed', dict(octave='LO', attack=1.5, sustain=10, decay=8.5, cattack=1, cdecay=8, cutoff=2, emphasis=3, camount=5, beat=9.5)),
    ('Monolith', dict(attack=2, sustain=10, decay=9, cattack=3, cdecay=9, cutoff=3, emphasis=4, camount=3, beat=4, oscb=-5)),
    ('Deep Sea', dict(octave='LO', attack=5, sustain=10, decay=9.5, cattack=6, cdecay=9.5, cutoff=1.6, emphasis=6, camount=3, beat=3)),
    ('Drone in Fifths', dict(oscb=-5, attack=3, sustain=10, decay=9, cattack=3, cdecay=8, cutoff=3, emphasis=3, camount=3, beat=2)),
    ('Haunted Organ', dict(oscb=12, attack=1, sustain=10, decay=6, cattack=1, cdecay=6, cutoff=4.4, emphasis=4.5, camount=2, beat=6.5)),
]: add(n, 'Drone', **kw)

# ---- glides and leads ----
for n, kw in [
    ('Glide Bass', dict(glideon=1, glide=3, cutoff=4, emphasis=4, camount=5.5, cattack=0.1, cdecay=3.5, attack=0.05, sustain=8, decay=4)),
    ('Slow Slide', dict(glideon=1, glide=6.5, cutoff=3.6, emphasis=3, camount=4.5, cattack=0.5, cdecay=5, attack=0.3, sustain=9, decay=5.5)),
    ('Siren Floor', dict(glideon=1, glide=8, cutoff=4.8, emphasis=6, camount=4, cattack=1, cdecay=6, attack=0.5, sustain=10, decay=6)),
    ('Portamento Lead', dict(glideon=1, glide=4, octave='HI', cutoff=5.5, emphasis=5, camount=5, cattack=0.2, cdecay=4, attack=0.1, sustain=9, decay=5, beat=2.5)),
    ('High Lead', dict(octave='HI', octaveon=1, cutoff=5.8, emphasis=5.5, camount=5, cattack=0.1, cdecay=3.5, attack=0.05, sustain=8.5, decay=4.5, beat=3)),
    ('Whistle Lead', dict(octave='HI', octaveon=1, oscb=12, cutoff=5, emphasis=8, camount=3, cattack=0.3, cdecay=4, attack=0.3, sustain=9, decay=5, beat=1)),
    ('Talking Bass', dict(glideon=1, glide=2.5, cutoff=3, emphasis=7.5, camount=6.5, cattack=0.8, cdecay=3, attack=0.05, sustain=7, decay=4)),
    ('Dive Bomb', dict(glideon=1, glide=9.5, cutoff=4.5, emphasis=5.5, camount=6, cattack=0.1, cdecay=5, attack=0.05, sustain=10, decay=6, beat=4)),
    ('Gliding Fifths', dict(glideon=1, glide=4.5, oscb=7, cutoff=4.2, emphasis=3.5, camount=4.5, cattack=0.4, cdecay=5, attack=0.3, sustain=9, decay=5.5)),
    ('Moog Lead Low', dict(cutoff=4.8, emphasis=5, camount=6, cattack=0.1, cdecay=3.8, attack=0.05, sustain=8.5, decay=4.5, beat=3.5, octave='HI')),
]: add(n, 'Glide & Lead', **kw)

# ---- percussive and effects ----
for n, kw in [
    ('Kick Pedal', dict(octave='LO', cutoff=1.8, emphasis=6.5, camount=9, cattack=0.01, cdecay=1.4, attack=0.01, sustain=0, decay=2, beat=0, decayon=1)),
    ('Tom Pedal', dict(cutoff=2.6, emphasis=7.5, camount=8, cattack=0.01, cdecay=1.6, attack=0.01, sustain=0, decay=2.4, beat=0.5)),
    ('Zap', dict(cutoff=3.6, emphasis=8.5, camount=9.5, cattack=0.01, cdecay=1.2, attack=0.01, sustain=0, decay=1.8, beat=0)),
    ('Laser Floor', dict(octave='HI', cutoff=3, emphasis=9, camount=9.5, cattack=0.01, cdecay=2.5, attack=0.01, sustain=3, decay=3, beat=1)),
    ('Wah Pedal', dict(cutoff=3, emphasis=7.5, camount=7, cattack=2.5, cdecay=4, attack=0.1, sustain=8, decay=4.5, beat=2)),
    ('Reverse Swell', dict(attack=4.5, sustain=10, decay=0.6, cattack=5, cdecay=1, cutoff=2.6, emphasis=5, camount=7, beat=3, decayon=0)),
    ('Ufo', dict(glideon=1, glide=7, octave='HI', cutoff=4.6, emphasis=8.8, camount=4, cattack=2, cdecay=6, attack=1, sustain=10, decay=7, beat=8, oscb=5)),
    ('Robot Voice', dict(oscb=-7, cutoff=4, emphasis=8, camount=5, cattack=0.5, cdecay=2.5, attack=0.05, sustain=6, decay=3, beat=1.5)),
    ('Bell Floor', dict(oscb=7, octaveon=1, cutoff=6, emphasis=6, camount=3, cattack=0.01, cdecay=5, attack=0.01, sustain=2, decay=6, beat=2.5)),
    ('Gong', dict(octave='LO', oscb=-5, cutoff=4.2, emphasis=7, camount=5, cattack=0.01, cdecay=7, attack=0.01, sustain=2, decay=8, beat=9)),
    ('Clang', dict(oscb=6, cutoff=5.5, emphasis=6.5, camount=6, cattack=0.01, cdecay=2.8, attack=0.01, sustain=1, decay=3.5, beat=7)),
    ('Wind Tunnel', dict(octave='HI', cutoff=3.4, emphasis=9.2, camount=6, cattack=5, cdecay=8, attack=4, sustain=10, decay=8, beat=10)),
    ('Heartbeat', dict(octave='LO', cutoff=2, emphasis=5, camount=7, cattack=0.01, cdecay=1, attack=0.01, sustain=0, decay=1.5, beat=0.5, decayon=0)),
    ('Chopper', dict(cutoff=3.6, emphasis=7, camount=8, cattack=0.01, cdecay=0.8, attack=0.01, sustain=0, decay=1, beat=0.2, decayon=0)),
]: add(n, 'Percussion & FX', **kw)

# ---- tuned favourites to round out the hundred ----
for n, kw in [
    ('Taurus Classic', dict(beat=4, cutoff=3.8, emphasis=3, camount=5.5, cattack=0.5, cdecay=5, attack=0.4, sustain=9, decay=6)),
    ('Taurus Bright', dict(beat=3.5, cutoff=5.2, emphasis=3.5, camount=6, cattack=0.3, cdecay=4, attack=0.2, sustain=8.5, decay=5)),
    ('Taurus Dark', dict(beat=4.5, cutoff=2.6, emphasis=2.5, camount=4, cattack=0.6, cdecay=5.5, attack=0.4, sustain=9.5, decay=6.5)),
    ('Taurus Wide', dict(beat=7, cutoff=3.6, emphasis=3, camount=5, cattack=0.5, cdecay=5, attack=0.4, sustain=9, decay=6)),
    ('Taurus Biting', dict(beat=3, cutoff=4.4, emphasis=6.5, camount=6.5, cattack=0.1, cdecay=3.2, attack=0.05, sustain=7.5, decay=4)),
    ('Taurus Soft', dict(beat=2.5, cutoff=3, emphasis=1, camount=3, cattack=1.5, cdecay=6, attack=1.2, sustain=10, decay=6.5)),
    ('Tuba Bright', dict(mode='VARIABLE', beat=1.5, mix=7, cutoff=3.2, emphasis=1.5, camount=4.5, cattack=2.5, cdecay=4.5, attack=1.8, sustain=8.5, decay=4.5)),
    ('Bass Hard', dict(beat=1, cutoff=3.2, emphasis=5, camount=7, cattack=0.01, cdecay=2.6, attack=0.01, sustain=5, decay=3.4)),
    ('Moog Fat Unison', dict(beat=2, oscb=0, mix=5, cutoff=4.2, emphasis=3.5, camount=5.5, cattack=0.2, cdecay=4.2, attack=0.1, sustain=8.5, decay=5)),
    ('Finale', dict(beat=6, cutoff=3.4, emphasis=3, camount=6, cattack=3, cdecay=8, attack=2.5, sustain=10, decay=9, octave='LO')),
]: add(n, 'Taurus Favourites', **kw)

# ---- the effects rack: its own presets, separate from the synth sounds ----
# REV 7 (digital reverberator) and TC DELAY (dynamic digital delay), in the units their displays show.
# Named after the kinds of programs those classic rack units are known for; our own settings.
import math
REV_ORDER = ['revon', 'revtype', 'revtime', 'revpre', 'revhf', 'revmix']
DLY_ORDER = ['dlyon', 'dlytime', 'dlyfdbk', 'dlymod', 'dlyduck', 'dlymix', 'dlypp']
REV_TYPES = ['HALL', 'ROOM', 'VOCAL', 'PLATE', 'EARLY REF', 'GATE', 'REVERSE']
SHORT = ('EARLY REF', 'GATE', 'REVERSE')
def rev(name, type, time, pre, hf, mix):
    """time: RT60 in seconds (0.3-10), or the length in ms (60-600) for EARLY REF / GATE / REVERSE;
    pre: ms (0-200); hf: damping 0-10; mix: %"""
    t = math.log2(time / 60) / 3.3219 if type in SHORT else math.log2(time / 0.3) / 5.0589
    v = [1.0, REV_TYPES.index(type) / 6, t, pre / 200, hf / 10, mix / 100]
    return {'name': name, 'params': {k: round(max(0, min(1, x)), 4) for k, x in zip(REV_ORDER, v)}}
def dly(name, ms, fdbk, mod=0, duck=0, mix=30, pp=0):
    """ms: delay time (10-2000); fdbk, mod, duck, mix: %; pp: ping-pong"""
    v = [1.0, math.log2(ms / 10) / 7.6439, fdbk / 100, mod / 100, duck / 100, mix / 100, float(pp)]
    return {'name': name, 'params': {k: round(max(0, min(1, x)), 4) for k, x in zip(DLY_ORDER, v)}}
REVERB = [
    rev('Hall 1', 'HALL', 2.4, 30, 3.5, 22),
    rev('Hall 2 Large', 'HALL', 4.5, 45, 4.5, 28),
    rev('Cathedral', 'HALL', 9, 60, 5, 34),
    rev('Stadium', 'HALL', 6, 90, 4, 30),
    rev('Room 1 Small', 'ROOM', 0.7, 5, 3, 22),
    rev('Room 2 Live', 'ROOM', 1.3, 12, 2.5, 25),
    rev('Vocal 1', 'VOCAL', 1.8, 20, 2, 22),
    rev('Vocal 2 Long', 'VOCAL', 3, 35, 2.5, 25),
    rev('Plate 1 Bright', 'PLATE', 2, 0, 1, 24),
    rev('Plate 2 Dark', 'PLATE', 3.2, 10, 6, 26),
    rev('Plate 3 Short', 'PLATE', 1, 5, 2, 20),
    rev('Early Ref 1', 'EARLY REF', 120, 0, 3, 25),
    rev('Early Ref 2 Wide', 'EARLY REF', 300, 10, 3.5, 28),
    rev('Gate Rev', 'GATE', 280, 0, 2.5, 30),
    rev('Gate Long', 'GATE', 450, 5, 3, 30),
    rev('Reverse Gate', 'REVERSE', 380, 0, 3, 32),
]
DELAY = [
    dly('Slapback', 110, 10, mix=30),
    dly('Doubling', 35, 0, mod=25, mix=35),
    dly('Quarter @120', 500, 35, mix=28),
    dly('Dotted Eighth @120', 375, 40, mix=30),
    dly('Triplet @120', 333, 40, mix=28),
    dly('Eighth Ping-Pong', 250, 45, mix=32, pp=1),
    dly('Wide Ping-Pong', 430, 50, mix=32, pp=1),
    dly('Ducked Echo', 450, 45, duck=80, mix=42),
    dly('Ambient Wash', 700, 65, mod=30, duck=40, mix=36),
    dly('Long Echo', 1000, 50, mix=30),
    dly('Space Station', 1500, 60, mod=40, mix=32, pp=1),
    dly('Chorus Delay', 22, 15, mod=60, mix=45),
    dly('Flanged Repeats', 8, 70, mod=50, mix=50),
    dly('Infinite Hold', 600, 100, mix=35),
]
assert len({p['name'] for p in REVERB}) == len(REVERB) and len({p['name'] for p in DELAY}) == len(DELAY)

# ---- MIDI: the CC that moves each control (in and out). Standard numbers where there is one
# (7 volume, 5/65 portamento, 71-74 sound controllers, 91 reverb); the rest from the free ranges.
CC = dict(volume=7, tune=9, beat=12, glide=5, octave=13, mix=14, oscb=15, attack=73, sustain=16, decay=72,
          cutoff=74, emphasis=71, camount=17, cattack=18, cdecay=19, filter=20, glideon=65, decayon=21, octaveon=22, mode=23,
          revon=24, revtype=25, revtime=26, revpre=27, revhf=28, revmix=91,
          dlyon=30, dlytime=31, dlyfdbk=75, dlymod=76, dlyduck=77, dlymix=78, dlypp=79)
assert len(set(CC.values())) == len(CC) and not set(CC.values()) & {0, 1, 6, 32, 38, 64, 98, 99, 100, 101} and all(v < 120 for v in CC.values())

# ---- sequencer: the factory patterns (the other slots start empty). Steps: 'C2' etc. = note,
# '.' = rest, '-' = tie the step before into this one (same note held), a trailing '!' = accent.
NOTE = {'C': 0, 'D': 2, 'E': 4, 'F': 5, 'G': 7, 'A': 9, 'B': 11}
def note(t):
    n = NOTE[t[0]] + (1 if '#' in t else -1 if t[1] == 'b' else 0)
    return 12 * (int(t.rstrip('!')[-1]) + 1) + n
def pattern(name, steps, res=0, swing=0.0, gate=0.5):
    out = []
    for t in steps.split():
        if t == '.': out.append([out[-1][0] if out else 36, 0])
        elif t == '-': out[-1][1] |= 4; out.append([out[-1][0], 1])
        else: out.append([note(t), 1 | (2 if t.endswith('!') else 0)])
    assert 1 <= len(out) <= 64, name
    if min(n for n, f in out if f & 1) < 33:    # the engine sounds notes an octave down, as the pedals do
        out = [[n + 12, f] for n, f in out]
    return {'name': name, 'length': len(out), 'res': res, 'swing': swing, 'gate': gate,
            'steps': out + [[36, 0]] * (64 - len(out))}
PATTERNS = [
    pattern('Root Pulse', 'C2! C2 C2 C2 C2! C2 C2 C2 C2! C2 C2 C2 C2! C2 C2 C2', gate=0.4),
    pattern('Octave Jump', 'C2! C3 C2 C3 C2! C3 C2 C3 Bb1! Bb2 Bb1 Bb2 F1! F2 G1 G2', gate=0.35),
    pattern('Root Fifth Drive', 'E1! . E1 B1 E1! . E1 B1 G1! . G1 D2 A1! . A1 B1', gate=0.45),
    pattern('Disco Octaves', 'A1! A2 A1 A2 A1! A2 A1 A2 F1! F2 F1 F2 G1! G2 G1 G2', swing=0.2, gate=0.3),
    pattern('Gallop', 'D2! D2 D2 . D2! D2 D2 . C2! C2 C2 . A1! A1 A1 .', gate=0.4),
    pattern('Seven Eight Prog', 'C2! . C2 Eb2 . F2 G2 C2! . C2 Eb2 . Bb1 G1', gate=0.55),
    pattern('Minor Walk', 'A1! - B1 C2 D2! - C2 B1 G1! - A1 B1 E1! - E2 D2', res=1, gate=0.7),
    pattern('Swell Changes', 'C2! - - - - - - - Ab1! - - - - - - - F1! - - - - - - - G1! - - - - - - -', res=1, gate=1.0),
    pattern('Triplet Roll', 'G1! G1 G1 G1! G1 G1 F1! F1 F1 Eb1! F1 G1', res=2, gate=0.4),
    pattern('Slide Lead', 'C2! - Eb2 - G2 - Bb2 - C3! - Bb2 G2 Eb2 - C2 .', gate=0.8),
]
while len(PATTERNS) < 16: PATTERNS.append({'name': 'Empty %d' % (len(PATTERNS) + 1), 'length': 16, 'res': 0, 'swing': 0.0, 'gate': 0.5, 'steps': [[36, 0]] * 64})

# the engine's defaults (taurus_dsp.h) are REV 7 preset 1, switched on, and TC DELAY preset 1, switched off
import re
hdr = open(os.path.join(HERE, '..', 'dsp', 'taurus_dsp.h')).read()
PARAMS = re.findall(r'\{"(\w+)", "([^"]+)", ([0-9.]+)f, (\d+)\}', hdr)   # id, name, default, steps
defaults = {m[0]: float(m[2]) for m in PARAMS}
assert [m[0] for m in PARAMS] == ORDER + REV_ORDER + DLY_ORDER, 'parameter order differs from taurus_dsp.h'
want = dict(REVERB[0]['params']); want.update(DELAY[0]['params']); want['dlyon'] = 0.0
for k, v in want.items():
    assert abs(defaults[k] - v) < 0.002, 'taurus_dsp.h default for %s should be %.4f, is %.4f' % (k, v, defaults[k])

assert len(P) == 100, len(P)
assert len({n for n, _, _ in P}) == 100, 'duplicate names'
out = [{'name': n, 'category': c, 'params': norm(p)} for n, c, p in P]
json.dump({'order': ORDER, 'presets': out,
           'fx': {'order': REV_ORDER + DLY_ORDER, 'revTypes': REV_TYPES, 'defaults': {k: defaults[k] for k in REV_ORDER + DLY_ORDER},
                  'reverb': REVERB, 'delay': DELAY},
           'cc': CC, 'patterns': PATTERNS,
           'names': {m[0]: m[1] for m in PARAMS}, 'steps': {m[0]: int(m[3]) for m in PARAMS}},
          open(os.path.join(HERE, 'presets.json'), 'w'), indent=1)

with open(os.path.join(HERE, '..', 'dsp', 'presets.h'), 'w') as f:
    f.write('// Generated by presets/make_presets.py: the 100 factory presets (parameter order as in taurus_dsp.h)\n#pragma once\n')
    f.write('namespace t2k {\nstruct Preset { const char* name; const char* category; float v[%d]; };\n' % len(ORDER))
    f.write('static const int kNumPresets = %d;\nstatic const Preset kPresets[kNumPresets] = {\n' % len(out))
    for p in out:
        vals = ', '.join('%.6ff' % p['params'][k] for k in ORDER)
        f.write('  {"%s", "%s", {%s}},\n' % (p['name'].replace('"', '\\"'), p['category'], vals))
    f.write('};\n\n// the effects rack presets (REV 7: %s; TC DELAY: %s)\n' % (', '.join(REV_ORDER), ', '.join(DLY_ORDER)))
    f.write('struct FxPreset { const char* name; float v[%d]; };\n' % max(len(REV_ORDER), len(DLY_ORDER)))
    for cname, lst, order in (('Rev', REVERB, REV_ORDER), ('Dly', DELAY, DLY_ORDER)):
        f.write('static const int kNum%sPresets = %d;\nstatic const FxPreset k%sPresets[kNum%sPresets] = {\n' % (cname, len(lst), cname, cname))
        for p in lst:
            f.write('  {"%s", {%s}},\n' % (p['name'], ', '.join('%.6ff' % p['params'][k] for k in order)))
        f.write('};\n')
    names = ORDER + REV_ORDER + DLY_ORDER
    f.write('\n// MIDI CC for each parameter, in parameter order\nstatic const unsigned char kParamCC[%d] = { %s };\n' % (len(names), ', '.join(str(CC[k]) for k in names)))
    f.write('\n// the sequencer\'s factory patterns: name, length, step size, swing, gate, then note / flags per step\n')
    f.write('struct FactoryPattern { const char* name; int length, res; float swing, gate; unsigned char steps[128]; };\n')
    f.write('static const int kNumFactoryPatterns = %d;\nstatic const FactoryPattern kFactoryPatterns[kNumFactoryPatterns] = {\n' % len(PATTERNS))
    for p in PATTERNS:
        f.write('  {"%s", %d, %d, %.3ff, %.3ff, {%s}},\n' % (p['name'], p['length'], p['res'], p['swing'], p['gate'], ','.join('%d,%d' % tuple(x) for x in p['steps'])))
    f.write('};\n}  // namespace t2k\n')
print(len(out), 'presets,', len(REVERB), 'reverb,', len(DELAY), 'delay')

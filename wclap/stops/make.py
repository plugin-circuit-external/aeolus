#!/usr/bin/env python3
"""Writes our own ranks for the Cornet and the Mixtures, in the JSON format of Aeolus's own pipes: python3 make.py

They stand in for ten stops whose origin isn't documented and were designed from what such ranks are in general: a cornet
of five wide flutes at 8', 4', 2 2/3', 2' and 1 3/5', and mixture ranks of narrow principals that fall back to the next
lower pitch every octave. Every table has a value for each sixth key from C2 (36) to C7 (96); between them Aeolus goes in a
straight line. Levels are in dB, times in seconds, detuning in cents."""

import json
import math
import os

POINTS = 11
SILENT = -100.0


def line(first, last):
    return [round(first + (last - first) * i / (POINTS - 1), 4) for i in range(POINTS)]


def table(values):
    return {"mask": (1 << POINTS) - 1, "values": values}


def write(name, title, comment, pitch, volume, levels, attack):
    """levels: harmonic number (from 1) -> a level for each point."""
    harmonics = [levels.get(h, [SILENT] * POINTS) for h in range(1, 65)]
    same = lambda values: [table(values)] * 64
    model = {
        "version": 2, "n_harm": 64, "note_min": 36, "note_max": 96, "fn": pitch, "fd": 1,
        "name": title, "copyright": "", "mnemonic": "", "comments": comment,
        "n_vol": table(volume), "n_off": table(line(0, 0)), "n_ran": table(line(0.1, 0.4)), "n_ins": table(line(1.7, 2.5)),
        "n_att": table(attack), "n_atd": table(line(-4, -7)), "n_dct": table(line(0.034, 0.022)), "n_dcd": table(line(-5, -10)),
        "h_lev": [table(v) for v in harmonics], "h_ran": same(line(0.5, 0.5)),
        "h_att": same([round(1.6 * a, 4) for a in attack]), "h_atp": same(line(0.8, 0.8)),
    }
    path = os.path.join(os.path.dirname(os.path.abspath(__file__)), name + "_ae0.json")
    with open(path, "w", encoding="utf-8") as file:
        json.dump(model, file, separators=(",", ":"))
        file.write("\n")


def cornet():
    # As loud as the other flutes of the organ (flute4). A wide stopped or open flute is nearly a sine, and more so towards the treble
    for number, (pitch, feet, low, high) in enumerate(
            ((1, "8", -24, -32), (2, "4", -25, -33), (3, "2 2/3", -26.5, -33.5), (4, "2", -28, -34), (5, "1 3/5", -31, -36.5)), 1):
        levels = {h: line(-20 * math.log2(h), -28 * math.log2(h)) for h in range(1, 7)}
        write(f"II_cornet{number}", "Cornet$" + feet, "Flute rank of a cornet", pitch, line(low, high), levels, line(0.036, 0.02))


def mixture(name, title, sounds):
    """sounds: (first key, harmonic of the 8' tone that the rank sounds). A narrow principal has every harmonic."""
    levels = {}
    for i in range(POINTS):
        key = 36 + 6 * i
        now = [pitch for first, pitch in sounds if first <= key][-1]
        # The break is a quick crossfade: the neighbour's pitch is already, or still, there quietly
        near = {pitch for first, pitch in sounds if first == key + 6}
        near |= {sounds[n - 1][1] for n in range(1, len(sounds)) if sounds[n][0] == key}
        for pitch, lower in [(now, 0)] + [(p, 18) for p in near]:
            for k in range(1, 9):
                level = -13 * math.log2(k) - 1.2 * (k - 1) - lower
                if k * pitch <= 64 and level > -60:
                    values = levels.setdefault(k * pitch, [SILENT] * POINTS)
                    values[i] = round(max(values[i], level), 3)
    write(name, title, "Principal rank that falls back every octave", 1, line(-31, -35), levels, line(0.026, 0.016))


cornet()
mixture("mixtur1", "Mixtur$Chor 1", ((36, 4), (60, 3), (72, 2)))
mixture("mixtur2", "Mixtur$Chor 2", ((36, 6), (60, 4), (72, 3), (84, 2)))
mixture("mixtur3", "Mixtur$Chor 3", ((36, 8), (60, 6), (72, 4), (84, 3)))

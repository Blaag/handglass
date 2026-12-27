"""Original synth score for the showcase, rendered without samples."""

from array import array
from math import exp, pi, sin
import random
import sys
import wave

RATE = 32_000
BEAT = 60 / 112
TAU = 2 * pi


def write_score(path, seconds):
    track = array("f", [0]) * round(RATE * seconds)
    rng = random.Random(81)

    def mix(start, duration, sound):
        offset = round(start * RATE)
        for i in range(min(round(duration * RATE), len(track) - offset)):
            track[offset + i] += sound(i / RATE)

    def note(start, midi, duration, volume, pluck=False):
        omega = TAU * 440 * 2 ** ((midi - 69) / 12)

        def oscillator(t):
            envelope = min(1, t / 0.012, (duration - t) / 0.12)
            if pluck:
                envelope *= exp(-5 * t)
            return volume * envelope * (sin(omega * t) + 0.23 * sin(2.003 * omega * t)
                                        + 0.11 * sin(3 * omega * t))

        mix(start, duration, oscillator)

    progression = ((45, (57, 64, 71, 72)), (41, (57, 60, 64, 67)),
                   (48, (55, 59, 62, 64)), (43, (55, 62, 69, 71)))
    for bar in range(int(seconds / (4 * BEAT)) + 1):
        root, voicing = progression[bar % len(progression)]
        start = bar * 4 * BEAT
        for pitch in voicing:
            note(start, pitch, 3.95 * BEAT, 0.023)
        for beat in range(4):
            at = start + beat * BEAT
            note(at, root + (12 if beat == 3 else 0), 0.51, 0.18, pluck=True)
            if beat in (0, 2):
                mix(at, 0.19, lambda t: 0.23 * sin(TAU * (45 * t + 1.9 * (1 - exp(-28 * t)))) * exp(-22 * t))
            mix(at + BEAT / 2, 0.075, lambda t: 0.05 * rng.uniform(-1, 1) * exp(-49 * t))
        if bar > 0:
            for index, step in enumerate((0, 2, 3, 1, 2, 0, 3)):
                note(start + (index + 1) * BEAT / 2, voicing[step] + 12, 0.43, 0.085, pluck=True)

    pcm = array("h", (round(32767 * max(-1, min(1, amplitude * min(1, i / 2400,
                   (len(track) - i - 1) / 24500)))) for i, amplitude in enumerate(track)))
    if sys.byteorder != "little":
        pcm.byteswap()
    with wave.open(str(path), "wb") as file:
        file.setparams((1, 2, RATE, 0, "NONE", "not compressed"))
        file.writeframes(pcm.tobytes())

"""
Placeholder weapon and explosion sounds, synthesised here (T-0078). No downloads, no licences.

  py -3 Tools/Sound/make_effect_wavs.py [output folder]
  UnrealEditor-Cmd.exe ETM.uproject -run=pythonscript -script="<full path>/Tools/Sound/import_effects.py" -unattended -nullrhi

Headset speakers play almost nothing below about 300 Hz, so every sound here keeps most of its energy above that.
"""
import array, math, random, sys, wave
from pathlib import Path

RATE = 32000
random.seed(78)


def band(samples, low, high):
    """Keeps low..high Hz; high may be a function of time in seconds."""
    a = b = 0.0
    k_low = 1 - math.exp(-2 * math.pi * low / RATE)
    out = []
    for i, x in enumerate(samples):
        top = high(i / RATE) if callable(high) else high
        a += (1 - math.exp(-2 * math.pi * top / RATE)) * (x - a)
        b += k_low * (a - b)
        out.append(a - b)
    return out


def noise(seconds):
    return [random.uniform(-1, 1) for _ in range(int(seconds * RATE))]


def sweep(seconds, start, end, harmonics):
    phase, out, count = 0.0, [], int(seconds * RATE)
    for i in range(count):
        phase += start * (end / start) ** (i / count) / RATE
        out.append(sum(math.sin(2 * math.pi * phase * h) / h for h in harmonics))
    return out


def finish(samples, envelope, drive, peak):
    shaped = [math.tanh(drive * x * envelope(i / RATE)) for i, x in enumerate(samples)]
    fade = int(0.01 * RATE)
    for i in range(fade):
        shaped[-1 - i] *= i / fade
    top = max(map(abs, shaped))
    return [peak * x / top for x in shaped]


def mix(*parts):
    return [sum(gain * p[i] for gain, p in parts) for i in range(min(len(p) for _, p in parts))]


def shot():  # a hard crack with a falling zap; short, because each cannon fires ten a second
    return finish(mix((1.6, band(noise(0.13), 500, 6000)), (0.7, sweep(0.13, 1500, 350, (1, 2, 3)))),
                  lambda t: math.exp(-t / 0.032), 2.5, 0.6)


def launch():  # a thump, then a rising rush
    return finish(mix((2.0, band(noise(0.6), 350, lambda t: 1200 + 6000 * t)), (0.6, sweep(0.6, 300, 700, (1, 2, 3)))),
                  lambda t: min(1, t / 0.01) * math.exp(-t / 0.2), 2.5, 0.8)


def blast():  # a crack that rolls off into a rumble with enough middle to be heard
    return finish(mix((2.6, band(noise(1.3), 180, lambda t: 500 + 6500 * math.exp(-t / 0.12))), (0.5, sweep(1.3, 260, 70, (1, 2, 3, 4)))),
                  lambda t: math.exp(-t / 0.33), 3.0, 0.95)


def overheat():  # two falling buzzes and a hiss: this gun has stopped
    buzz = sweep(0.4, 900, 500, (1, 3, 5)) + sweep(0.4, 700, 350, (1, 3, 5))
    return finish(mix((0.8, buzz), (0.6, band(noise(0.8), 2000, 7000))), lambda t: math.exp(-(t % 0.4) / 0.22), 2.0, 0.85)


def share_heard(samples):
    """Part of the energy above 300 Hz."""
    return sum(x * x for x in band(samples, 300, 15000)) / sum(x * x for x in samples)


def main():
    out = Path(sys.argv[1]) if len(sys.argv) > 1 else Path(__file__).resolve().parents[2] / "Saved/Effects"
    out.mkdir(parents=True, exist_ok=True)
    for make in (shot, launch, blast, overheat):
        samples = make()
        heard = share_heard(samples)
        rms = 20 * math.log10(math.sqrt(sum(x * x for x in samples) / len(samples)))
        print(f"SFX_{make.__name__.title()}: {len(samples) / RATE:.2f} s, {rms:.1f} dB, {heard:.0%} above 300 Hz")
        assert heard > 0.5, "a headset would hardly play this"
        with wave.open(str(out / f"SFX_{make.__name__.title()}.wav"), "wb") as w:
            w.setnchannels(1); w.setsampwidth(2); w.setframerate(RATE)
            w.writeframes(array.array("h", (int(32767 * x) for x in samples)).tobytes())


if __name__ == "__main__":
    main()

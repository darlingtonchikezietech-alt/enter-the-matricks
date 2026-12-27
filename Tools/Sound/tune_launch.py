"""
The missile launch, tuned from the owner's recording Tools/Sound/missile-launch.wav (T-0078).

  py -3 Tools/Sound/tune_launch.py      writes Saved/Effects/SFX_Launch.wav; import with import_effects.py

The recording is a four-second roar. Five missiles can launch within a couple of seconds, so it is cut to the punch
and the rush, the rumble that headset speakers cannot play is removed, and the middle is lifted.
"""
import array, math, wave
from pathlib import Path

HERE = Path(__file__).resolve().parent
OUT = HERE.parents[1] / "Saved/Effects/SFX_Launch.wav"
SECONDS, HOLD, FALL = 1.7, 0.5, 0.38   # length; full strength until; then how fast it falls away
LOW_CUT, PRESENCE = 110.0, 1.3         # Hz; lift of everything above 1200 Hz
PEAK = 0.92


def high_pass(samples, cutoff, rate):
    k, low, out = 1 - math.exp(-2 * math.pi * cutoff / rate), 0.0, []
    for x in samples:
        low += k * (x - low)
        out.append(x - low)
    return out


def main():
    with wave.open(str(HERE / "missile-launch.wav")) as w:
        rate, channels = w.getframerate(), w.getnchannels()
        raw = array.array("h", w.readframes(w.getnframes()))
    mono = [sum(raw[i:i + channels]) / channels / 32768 for i in range(0, len(raw), channels)]
    start = next(i for i, x in enumerate(mono) if abs(x) > 0.05)  # no delay after the trigger
    x = mono[start:start + int(SECONDS * rate)]
    x = high_pass(x, LOW_CUT, rate)
    x = [a + (PRESENCE - 1) * b for a, b in zip(x, high_pass(x, 1200, rate))]
    for i in range(len(x)):
        t = i / rate
        x[i] *= min(1, t / 0.004) * (1.25 if t < 0.12 else 1 + 0.25 * math.exp(-(t - 0.12) / 0.08))
        x[i] *= math.exp(-max(0, t - HOLD) / FALL) * min(1, (SECONDS - t) / 0.08)
    top = max(map(abs, x))
    x = [math.tanh(1.5 * v / top) for v in x]  # evens out the peaks
    top = max(map(abs, x))
    x = [PEAK * v / top for v in x]
    body = x[:int(HOLD * rate)]
    heard = sum(v * v for v in high_pass(x, 300, rate)) / sum(v * v for v in x)
    print(f"SFX_Launch: {len(x) / rate:.2f} s, {20 * math.log10(math.sqrt(sum(v * v for v in body) / len(body))):.1f} dB in the punch, {heard:.0%} above 300 Hz")
    assert heard > 0.5, "a headset would hardly play this"
    OUT.parent.mkdir(parents=True, exist_ok=True)
    with wave.open(str(OUT), "wb") as w:
        w.setnchannels(1); w.setsampwidth(2); w.setframerate(rate)
        w.writeframes(array.array("h", (int(32767 * v) for v in x)).tobytes())


if __name__ == "__main__":
    main()

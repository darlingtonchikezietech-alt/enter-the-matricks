"""
The cannon shots, tuned from the owner's recordings laser-gun-single-shot.wav and laser-gun-burst.wav (T-0078).

  py -3 Tools/Sound/tune_shots.py      writes Saved/Effects/SFX_Shot*.wav; import with import_effects.py

SFX_Shot is the single shot, for the first round of a trigger pull. SFX_Shot2 to 5 are four different shots cut from the
burst; the cannon goes round them while the trigger is held. They are cut because the recording fires 8 times a second
and the cannon 10 (P-34): played whole, it would drift away from the rounds.
"""
import array, math, wave
from pathlib import Path

HERE = Path(__file__).resolve().parent
OUT = HERE.parents[1] / "Saved/Effects"
BURST_STARTS = (0.127, 0.254, 0.381, 0.508)  # seconds
LOUDNESS, PEAK = -11.5, 0.62                 # dB over the first 0.1 s; highest sample, so two cannons stay clean


def one_pole(samples, cutoff, rate, high):
    k, low, out = 1 - math.exp(-2 * math.pi * cutoff / rate), 0.0, []
    for x in samples:
        low += k * (x - low)
        out.append(x - low if high else low)
    return out


def load(name):
    with wave.open(str(HERE / name)) as w:
        rate, channels = w.getframerate(), w.getnchannels()
        raw = array.array("h", w.readframes(w.getnframes()))
    return [sum(raw[i:i + channels]) / channels / 32768 for i in range(0, len(raw), channels)], rate


def tune(samples, start, seconds, rate):
    first = int(start * rate)
    x = samples[first:first + int(seconds * rate)]
    x = one_pole(one_pole(x, 130, rate, True), 8000, rate, False)  # no rumble, less fizz: this is heard ten times a second
    x = [v * min(1, i / rate / 0.001) * min(1, (len(x) - i) / rate / (0.3 * seconds)) for i, v in enumerate(x)]
    body = int(0.1 * rate)
    drive = 1.0
    for _ in range(40):  # squeeze the peaks until it is loud enough without going over PEAK
        y = [PEAK * math.tanh(drive * v) for v in x]
        level = 10 * math.log10(sum(v * v for v in y[:body]) / body)
        if abs(level - LOUDNESS) < 0.05:
            break
        drive *= 10 ** ((LOUDNESS - level) / 20)
    return y, level


def main():
    single, rate = load("laser-gun-single-shot.wav")
    burst, burst_rate = load("laser-gun-burst.wav")
    assert rate == burst_rate
    OUT.mkdir(parents=True, exist_ok=True)
    cuts = [("SFX_Shot", single, 0.0, 0.28)] + [(f"SFX_Shot{i + 2}", burst, s, 0.125) for i, s in enumerate(BURST_STARTS)]
    for name, samples, start, seconds in cuts:
        y, level = tune(samples, start, seconds, rate)
        heard = sum(v * v for v in one_pole(y, 300, rate, True)) / sum(v * v for v in y)
        print(f"{name}: {seconds:.3f} s, {level:.1f} dB, {heard:.0%} above 300 Hz")
        assert heard > 0.5, "a headset would hardly play this"
        assert abs(level - LOUDNESS) < 1, "too squeezed"
        with wave.open(str(OUT / f"{name}.wav"), "wb") as w:
            w.setnchannels(1); w.setsampwidth(2); w.setframerate(rate)
            w.writeframes(array.array("h", (int(32767 * v) for v in y)).tobytes())


if __name__ == "__main__":
    main()

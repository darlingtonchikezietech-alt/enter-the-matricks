"""
Placeholder recordings for the lines in Source/ETM/Dialogue/DialogueModel.cpp (T-0032).

  py -3 Tools/Voice/make_voice_wavs.py [output folder]      (Windows, no downloads)
  UnrealEditor-Cmd.exe ETM.uproject -run=pythonscript -script="<full path>/Tools/Voice/import_voice.py" -unattended -nullrhi

PLACEHOLDER ONLY. The voices are the ones built into Windows. They are here to try timing, ducking and wording, and
must be replaced by recorded or licensed voices before the game is released.
Mara gets a radio band; RIG-6 is slower, lower and slightly metallic.
"""
import array, math, re, subprocess, sys, tempfile, wave
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
SOURCE = ROOT / "Source/ETM/Dialogue/DialogueModel.cpp"
WATCHER = ROOT / "Source/ETM/Dialogue/DialogueSubsystem.cpp"
RATE = 22050
ROW = re.compile(r'\{ TEXT\("(\w+)"\),\s*([MR]), \w+,\s*[\d.]+f,\s*TEXT\("([^"]*)"\) \}')


def lines():
    return ROW.findall(SOURCE.read_text(encoding="utf-8"))


def speak(rows, folder):
    script = ["Add-Type -AssemblyName System.Speech", "$s = New-Object System.Speech.Synthesis.SpeechSynthesizer",
              f"$f = New-Object System.Speech.AudioFormat.SpeechAudioFormatInfo({RATE}, 'Sixteen', 'Mono')"]
    for name, who, text in rows:
        voice, rate = ("Microsoft Zira Desktop", 1) if who == "M" else ("Microsoft David Desktop", 1)
        said = text.replace("RIG-6", "Rig Six").replace("'", "''")
        script += [f"$s.SelectVoice('{voice}'); $s.Rate = {rate}", f"$s.SetOutputToWaveFile('{folder / (name + '.wav')}', $f)",
                   f"$s.Speak('{said}')"]
    script.append("$s.Dispose()")
    path = folder / "speak.ps1"
    path.write_text("\n".join(script), encoding="utf-8-sig")
    subprocess.run(["powershell.exe", "-NoProfile", "-ExecutionPolicy", "Bypass", "-File", str(path)], check=True)


def one_pole(samples, cutoff, high):
    """First-order filter: low pass, or high pass when high is set."""
    k = 1.0 - math.exp(-2.0 * math.pi * cutoff / RATE)
    low, out = 0.0, []
    for x in samples:
        low += k * (x - low)
        out.append(x - low if high else low)
    return out


def treat(samples, who):
    if who == "M":  # a radio: no lows, no highs, a little drive
        for _ in range(2):
            samples = one_pole(one_pole(samples, 350, True), 3200, False)
        samples = [math.tanh(2.2 * x) for x in samples]
    else:  # a machine: lower and slower, with a short metallic echo
        stretched, position = [], 0.0
        while position < len(samples) - 1:
            i = int(position)
            stretched.append(samples[i] + (samples[i + 1] - samples[i]) * (position - i))
            position += 0.9
        delay = int(RATE * 0.011)
        samples = [x + (0.45 * stretched[i - delay] if i >= delay else 0.0) for i, x in enumerate(stretched)]
    # Trim the silence the synthesiser leaves at both ends, then level.
    loud = [i for i, x in enumerate(samples) if abs(x) > 0.01]
    samples = samples[max(0, loud[0] - 400):loud[-1] + 1500]
    peak = max(abs(x) for x in samples)
    return [0.85 * x / peak for x in samples]


def main():
    rows = lines()
    names = [r[0] for r in rows]
    watcher = WATCHER.read_text(encoding="utf-8")
    unused = [n for n in names if f'"{n}"' not in watcher]
    assert len(set(names)) == len(names) and 35 <= len(names) <= 45, f"{len(names)} lines; the bible asks for 35 to 45"
    assert not unused, f"nothing in the game says: {unused}"
    out = Path(sys.argv[1]) if len(sys.argv) > 1 else ROOT / "Saved/Voice"
    out.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory() as temp:
        speak(rows, Path(temp))
        for name, who, _ in rows:
            with wave.open(str(Path(temp) / f"{name}.wav")) as w:
                raw = array.array("h", w.readframes(w.getnframes()))
            samples = treat([x / 32768 for x in raw], who)
            with wave.open(str(out / f"VO_{name}.wav"), "wb") as w:
                w.setnchannels(1); w.setsampwidth(2); w.setframerate(RATE)
                w.writeframes(array.array("h", (int(32767 * x) for x in samples)).tobytes())
            print(f"VO_{name}: {len(samples) / RATE:.1f} s")


if __name__ == "__main__":
    main()

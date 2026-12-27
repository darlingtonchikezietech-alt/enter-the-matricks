#!/usr/bin/env python3
"""Measures the game on a connected Quest and checks it against bible section 14 (T-0024).

  py -3 Tools/Perf/perf_capture.py --minutes 5            someone is playing
  py -3 Tools/Perf/perf_capture.py --soak                 30 minutes, the game plays itself
  py -3 Tools/Perf/perf_capture.py --analyse FOLDER       redo the report from saved data

Writes report.md, report.json and the raw data to Saved/Perf/<time>/.
Exit code: 0 within budget, 1 over budget, 2 not enough data to say. See Tools/Perf/README.md.
"""
import argparse, csv, datetime, gzip, hashlib, json, os, re, shutil, statistics, subprocess, sys, threading, time
from pathlib import Path

PACKAGE = "com.etm.prototype"
ACTIVITY = PACKAGE + "/com.epicgames.unreal.GameActivity"
SAVED = f"/sdcard/Android/data/{PACKAGE}/files/UnrealGame/ETM/ETM/Saved"
ROOT = Path(__file__).resolve().parents[2]

# Bible section 14.
REFRESH_HZ = 72
BUDGET_MS = 11.0
BUDGET_MEMORY_MB = 1.8 * 1024
# The bible gives no number for these two; they are this tool's reading of it.
MISSED_LIMIT_PERCENT = 1.0    # "stable native 72 Hz"
GROWTH_LIMIT_MB = 60.0        # "no progressive memory growth", over a whole soak
UNLOCK_MINUTES = 30
WARM_UP_SECONDS = 30          # loading and shader warm-up, left out of the frame numbers


# ------------------------------------------------------------------ parsing (no device needed; see tests)

def percentile(values, p):
    """Nearest-rank percentile: a value that was really measured."""
    ordered = sorted(values)
    if not ordered:
        return None
    return ordered[max(0, -(-len(ordered) * p // 100) - 1)]


def parse_vrapi(line):
    """The headset's own once-a-second line, or None."""
    if "FPS=" not in line or "Stale=" not in line:
        return None
    def number(pattern):
        found = re.search(pattern, line)
        return float(found.group(1)) if found else None
    fps = re.search(r"FPS=(\d+)/(\d+)", line)
    if not fps:
        return None
    return {
        "fps": int(fps.group(1)), "refresh": int(fps.group(2)),
        "stale": int(number(r"[,\s]Stale=(\d+)") or 0),
        "gpu_ms": number(r"[,\s]App=([\d.]+)ms"),
        "temp_c": number(r"Temp=([\d.]+)C"),
        "cpu_level": number(r"CPU\d?/GPU=(\d+)/"), "gpu_level": number(r"CPU\d?/GPU=\d+/(\d+)"),
    }


def parse_meminfo(text):
    found = re.search(r"TOTAL PSS:\s+(\d+)", text) or re.search(r"^\s*TOTAL\s+(\d+)", text, re.M)
    return round(int(found.group(1)) / 1024, 1) if found else None


def parse_thermal(text):
    """Throttling status (0 none .. 6 shutdown) and the current chip, skin and battery temperatures."""
    status = re.search(r"Thermal Status:\s*(\d+)", text)
    # Prefer the live readings: the cached block above them can be old.
    live = text.split("Current temperatures from HAL:")[-1]
    out = {"status": int(status.group(1)) if status else None}
    for key, name in (("soc_c", "soc-usr"), ("skin_c", "surf-virt-usr"), ("battery_c", "battery")):
        found = re.search(r"mValue=([\d.]+), mType=\d+, mName=" + re.escape(name) + ",", live)
        out[key] = round(float(found.group(1)), 1) if found else None
    return out


def read_frames(path):
    """Unreal's per-frame CSV: one dict per frame of the columns we use. Tolerates a cut-off file."""
    path = Path(path)
    opener = gzip.open if path.suffix == ".gz" else open
    wanted = {"FrameTime": "frame", "GameThreadTime": "game", "RenderThreadTime": "render", "RHIThreadTime": "rhi",
              "GPUTime": "gpu", "RHI/DrawCalls": "draws", "RHI/PrimitivesDrawn": "triangles",
              "Exclusive/GameThread/WorldTickMisc": "wait"}
    columns, frames = {}, []
    try:
        with opener(path, "rt", encoding="utf-8", errors="replace", newline="") as handle:
            for row in csv.reader(handle):
                # The header is repeated at the end, where new columns may have joined.
                if "FrameTime" in row:
                    if columns:
                        break
                    columns = {row.index(name): key for name, key in wanted.items() if name in row}
                    continue
                if not columns or (row and row[0].startswith("[")):
                    continue
                frame = {}
                for index, key in columns.items():
                    try:
                        frame[key] = float(row[index])
                    except (IndexError, ValueError):
                        pass
                # Unreal counts the wait for the headset's next frame (xrWaitFrame, inside WorldTickMisc) as game thread work.
                if "game" in frame:
                    frame["game"] = max(0.0, frame["game"] - frame.pop("wait", 0.0))
                if "frame" in frame:
                    frames.append(frame)
    except (EOFError, OSError, csv.Error) as error:
        print(f"note: {path.name} ends early ({error}); using the {len(frames)} frames before that")
    return frames


def memory_growth(samples):
    """Median of the last fifth minus median of the second fifth, in MB: the first fifth is still loading."""
    values = [s["mb"] for s in samples if s.get("mb")]
    if len(values) < 10:
        return None
    fifth = len(values) // 5
    return round(statistics.median(values[-fifth:]) - statistics.median(values[fifth:2 * fifth]), 1)


def analyse(run):
    """run: seconds, soak, frames, vrapi, memory, thermal, crashed, levels. Returns the summary with a verdict."""
    frames, elapsed = [], 0.0
    for frame in run["frames"]:
        elapsed += frame["frame"] / 1000
        if elapsed > WARM_UP_SECONDS:
            frames.append(frame)
    vrapi = run["vrapi"][WARM_UP_SECONDS:]

    # The threads run side by side, so the slowest one is the CPU cost of a frame.
    cpu = [max(f.get("game", 0), f.get("render", 0), f.get("rhi", 0)) for f in frames]
    cpu = [c for c in cpu if c > 0]
    gpu = [f["gpu"] for f in frames if f.get("gpu", 0) > 0]
    gpu_source = "every frame (Unreal)"
    if len(gpu) < len(frames) / 2 or not gpu:
        gpu = [v["gpu_ms"] for v in vrapi if v["gpu_ms"]]
        gpu_source = "one average a second (headset)"

    shown = sum(v["fps"] for v in vrapi)
    stale = sum(v["stale"] for v in vrapi)
    missed = round(100 * stale / max(1, shown + stale), 2) if vrapi else None
    memory = [m["mb"] for m in run["memory"] if m.get("mb")]
    growth = memory_growth(run["memory"])
    draws = [f["draws"] for f in frames if f.get("draws")]
    triangles = [f["triangles"] for f in frames if f.get("triangles")]
    statuses = [t["status"] for t in run["thermal"] if t.get("status") is not None]
    def peak(key):
        values = [t[key] for t in run["thermal"] if t.get(key)]
        return max(values) if values else None

    out = {
        "seconds": round(run["seconds"]), "frames": len(frames), "headset_seconds": len(vrapi),
        "cpu_p95_ms": percentile(cpu, 95), "gpu_p95_ms": percentile(gpu, 95), "gpu_source": gpu_source,
        "fps_average": round(shown / len(vrapi), 1) if vrapi else None,
        "refresh_hz": min((v["refresh"] for v in vrapi), default=None),
        "missed_frames": stale if vrapi else None, "missed_percent": missed,
        "memory_peak_mb": max(memory, default=None), "memory_growth_mb": growth,
        "thermal_status_worst": max(statuses, default=None),
        "soc_peak_c": peak("soc_c"), "skin_peak_c": peak("skin_c"), "battery_peak_c": peak("battery_c"),
        "draw_calls_p95": percentile(draws, 95), "triangles_p95": percentile(triangles, 95),
        "levels_finished": run["levels"], "crashed": run["crashed"],
    }

    checks = []
    def check(name, value, limit, good, unit=""):
        result = "NO DATA" if value is None else ("PASS" if good(value) else "FAIL")
        shown_value = "-" if value is None else (f"{value:.2f}" if isinstance(value, float) else str(value))
        checks.append({"name": name, "value": shown_value + (unit if value is not None else ""), "limit": limit, "result": result})
    check("CPU p95", out["cpu_p95_ms"], "<= 11 ms", lambda v: v <= BUDGET_MS, " ms")
    check("GPU p95", out["gpu_p95_ms"], "<= 11 ms", lambda v: v <= BUDGET_MS, " ms")
    check("Refresh rate", out["refresh_hz"], "72 Hz", lambda v: v >= REFRESH_HZ, " Hz")
    check("Missed frames", missed, f"<= {MISSED_LIMIT_PERCENT:g}% *", lambda v: v <= MISSED_LIMIT_PERCENT, "%")
    check("Peak memory", out["memory_peak_mb"], "<= 1843 MB", lambda v: v <= BUDGET_MEMORY_MB, " MB")
    check("Thermal throttling", out["thermal_status_worst"], "0 (none) *", lambda v: v == 0)
    check("Crashes", int(run["crashed"]), "0", lambda v: v == 0)
    if run["soak"]:
        check("Memory growth", growth, f"<= {GROWTH_LIMIT_MB:g} MB *", lambda v: v <= GROWTH_LIMIT_MB, " MB")
        check("Levels finished", run["levels"], ">= 1", lambda v: v >= 1)
    out["checks"] = checks
    results = [c["result"] for c in checks]
    # A run cut short must never read as a pass.
    complete = run["seconds"] >= 0.95 * run.get("asked_seconds", run["seconds"])
    out["complete"] = complete
    out["verdict"] = "FAIL" if "FAIL" in results else ("INCOMPLETE" if "NO DATA" in results or not complete else "PASS")
    return out


def write_report(folder, summary, build):
    folder = Path(folder)
    (folder / "report.json").write_text(json.dumps({"build": build, "summary": summary}, indent=2), encoding="utf-8")
    lines = [f"# Performance run: {summary['verdict']}", ""]
    lines += [f"- {key}: {value}" for key, value in build.items()]
    lines += [f"- length: {summary['seconds'] // 60} min {summary['seconds'] % 60} s" + ("" if summary["complete"] else " (cut short)"),
              "", "| Check | Measured | Budget | Result |", "|---|---|---|---|"]
    lines += [f"| {c['name']} | {c['value']} | {c['limit']} | {c['result']} |" for c in summary["checks"]]
    lines += ["", "\\* The bible gives no number for this one; the limit is this tool's (see README).", "",
              f"- CPU is the slowest of the game, render and RHI threads in each of {summary['frames']} frames. The game thread's wait for the headset is not counted.",
              f"- GPU: {summary['gpu_source']}.",
              f"- Average {summary['fps_average']} FPS; {summary['missed_frames']} missed frames over {summary['headset_seconds']} s.",
              f"- Hottest: chip {summary['soc_peak_c']} C, skin {summary['skin_peak_c']} C, battery {summary['battery_peak_c']} C.",
              ("- Draw calls: this build does not count them." if summary["draw_calls_p95"] is None else f"- Draw calls p95 {summary['draw_calls_p95']} (target 120, look into it above 150); triangles p95 {summary['triangles_p95']}"
              " (target 300,000). Unreal's own counters, for information."),
              f"- The first {WARM_UP_SECONDS} s are left out of the frame numbers.",
              "- Raw data: vrapi.log, frames.csv(.gz), memory.csv, thermal.csv, game.log.", ""]
    (folder / "report.md").write_text("\n".join(lines), encoding="utf-8")


def load_run(folder):
    folder = Path(folder)
    meta = json.loads((folder / "run.json").read_text(encoding="utf-8"))
    def rows(name):
        if not (folder / name).exists():
            return []
        with open(folder / name, newline="", encoding="utf-8") as handle:
            return [{k: (float(v) if v else None) for k, v in row.items()} for row in csv.DictReader(handle)]
    log = (folder / "vrapi.log").read_text(encoding="utf-8", errors="replace") if (folder / "vrapi.log").exists() else ""
    frames = next((folder / n for n in ("frames.csv.gz", "frames.csv") if (folder / n).exists()), None)
    game = (folder / "game.log").read_text(encoding="utf-8", errors="replace") if (folder / "game.log").exists() else ""
    levels = [int(n) for n in re.findall(r"Soak pilot: (\d+) levels finished", game)]
    return {**meta["run"], "frames": read_frames(frames) if frames else [],
            "vrapi": [v for v in map(parse_vrapi, log.splitlines()) if v],
            "memory": rows("memory.csv"), "thermal": rows("thermal.csv"), "levels": max(levels, default=0)}, meta["build"]


# ------------------------------------------------------------------ the headset

class Device:
    def __init__(self, adb, serial):
        self.base = [adb] + (["-s", serial] if serial else [])

    def run(self, *args, timeout=30):
        try:
            return subprocess.run(self.base + list(args), capture_output=True, text=True, encoding="utf-8",
                                  errors="replace", timeout=timeout).stdout
        except subprocess.TimeoutExpired:
            return ""

    def shell(self, command, timeout=30):
        return self.run("shell", command, timeout=timeout)

    def console(self, command):
        """An Unreal console command. Development builds only."""
        self.shell(f"am broadcast -a android.intent.action.RUN -p {PACKAGE} -e cmd '{command}'")

    def pid(self):
        """The game's process. A helper it started can share the name, so take the oldest."""
        return min((int(p) for p in self.shell(f"pidof {PACKAGE}").split() if p.isdigit()), default=None)

    def awake(self):
        return "mWakefulness=Awake" in self.shell("dumpsys power | grep mWakefulness=")

    def in_front(self):
        return PACKAGE in self.shell("dumpsys activity activities | grep topResumedActivity") and not self.locked()

    def locked(self):
        return "vrlockscreen" in self.shell("dumpsys window | grep mCurrentFocus")


def find_adb():
    found = shutil.which("adb")
    if found:
        return found
    for base in (os.environ.get("ANDROID_HOME"), os.environ.get("ANDROID_SDK_ROOT"), Path.home() / "Android/Sdk",
                 Path(os.environ.get("LOCALAPPDATA", "")) / "Android/Sdk"):
        for name in ("adb.exe", "adb"):
            if base and (Path(base) / "platform-tools" / name).exists():
                return str(Path(base) / "platform-tools" / name)
    sys.exit("adb not found. Install the Android platform tools or set ANDROID_HOME.")


def describe_build(device):
    def git(*args):
        return subprocess.run(["git", *args], cwd=ROOT, capture_output=True, text=True).stdout.strip()
    installed = device.shell(f"md5sum $(pm path {PACKAGE} | head -1 | sed s/package://)").split(" ")[0].strip()
    match = "no local APK has this checksum"
    for apk in ROOT.glob("builds/**/*.apk"):
        if hashlib.md5(apk.read_bytes()).hexdigest() == installed:
            match = str(apk.relative_to(ROOT)).replace("\\", "/")
    info = device.shell(f"dumpsys package {PACKAGE} | grep lastUpdateTime").strip()
    return {
        "date": datetime.datetime.now().isoformat(timespec="seconds"),
        "headset": device.shell("getprop ro.product.model").strip() + ", system " + device.shell("getprop ro.build.version.incremental").strip(),
        "installed APK (md5)": f"{installed} = {match}",
        "installed": info.replace("lastUpdateTime=", ""),
        "local source (may be newer than the APK)": git("rev-parse", "--short", "HEAD") + " on " + git("branch", "--show-current")
            + (" with uncommitted changes" if git("status", "--porcelain", "--untracked-files=no") else ""),
    }


def capture(args):
    device = Device(find_adb(), args.serial)
    if "device" not in device.run("get-state"):
        sys.exit("No headset found over USB (or it has not allowed this PC).")
    seconds = args.minutes * 60
    folder = Path(args.out) if args.out else ROOT / "Saved/Perf" / datetime.datetime.now().strftime("%Y%m%d-%H%M%S")
    folder.mkdir(parents=True, exist_ok=True)
    build = describe_build(device)
    if args.keep_awake:
        # Makes the headset believe it is being worn. Undone below.
        device.shell("am broadcast -a com.oculus.vrpowermanager.prox_close")
        time.sleep(3)
    started, crashed, stop = None, False, threading.Event()
    log_process, readers = None, []
    remote_csv = f"{SAVED}/Profiling/CSV/perf_capture.csv"
    try:
        if not device.awake():
            sys.exit("The headset is asleep. Put it on, or pass --keep-awake to run it on a desk.")
        if device.locked():
            print(f"The headset is locked. Unlock it within {UNLOCK_MINUTES} minutes and the run starts by itself.")
            give_up = time.time() + UNLOCK_MINUTES * 60
            while device.locked():
                if time.time() > give_up:
                    sys.exit("The headset was not unlocked in time.")
                time.sleep(3)
            time.sleep(5)
        if not device.pid() or not device.in_front():
            device.shell(f"am start -n {ACTIVITY}")
            for _ in range(30):
                time.sleep(2)
                if device.pid() and device.in_front():
                    break
            else:
                sys.exit("The game did not come to the front. Close any headset pop-up and try again.")
            time.sleep(10)
        pid = device.pid()

        device.run("logcat", "-G", "16M")
        log_process = subprocess.Popen(device.base + ["logcat", "-T", "1", "-v", "time", "VrApi:I", "UE:V", "*:S"],
                                       stdout=subprocess.PIPE, text=True, encoding="utf-8", errors="replace")
        def read_log():
            with open(folder / "vrapi.log", "w", encoding="utf-8") as vr, open(folder / "game.log", "w", encoding="utf-8") as game:
                for line in log_process.stdout:
                    out = vr if "VrApi" in line else game
                    out.write(line)
                    out.flush()
        readers.append(threading.Thread(target=read_log, daemon=True))

        device.shell(f"rm -f '{remote_csv}' '{remote_csv}.gz'")
        started = time.time()

        def sample(name, fields, every, take):
            with open(folder / name, "w", newline="", encoding="utf-8") as handle:
                writer = csv.DictWriter(handle, ["t"] + fields)
                writer.writeheader()
                while True:
                    writer.writerow({"t": round(time.time() - started, 1), **take()})
                    handle.flush()
                    if stop.wait(every):
                        return
        readers.append(threading.Thread(target=sample, daemon=True, args=(
            "thermal.csv", ["status", "soc_c", "skin_c", "battery_c"], 10, lambda: parse_thermal(device.shell("dumpsys thermalservice")))))
        # Reading memory costs the headset a little time, so not often.
        readers.append(threading.Thread(target=sample, daemon=True, args=(
            "memory.csv", ["mb"], 30, lambda: {"mb": parse_meminfo(device.shell(f"dumpsys meminfo {PACKAGE}"))})))
        for reader in readers:
            reader.start()

        if args.soak:
            device.console("ETM.Soak 1")
        device.console("CsvProfile STARTFILE=perf_capture.csv")
        device.console("CsvProfile START")
        print(f"Recording {args.minutes:g} minutes to {folder}")
        next_note = 60
        while time.time() - started < seconds:
            time.sleep(5)
            now = device.pid()
            if now != pid:
                # No answer can be a loose cable; a different or missing process is a crash.
                time.sleep(3)
                if device.run("get-state").strip() != "device":
                    print("The USB connection dropped.")
                    break
                if device.pid() != pid:
                    crashed = True
                    print("The game closed or crashed.")
                    break
            if not device.awake():
                print("The headset went to sleep; stopping.")
                break
            if time.time() - started >= next_note:
                print(f"  {next_note // 60} min")
                next_note += 60
    except KeyboardInterrupt:
        print("Stopped early.")
    finally:
        # Always put the headset and the game back as they were.
        ran = time.time() - started if started else 0
        stop.set()
        if started:
            device.console("CsvProfile STOP")
            if args.soak:
                device.console("ETM.Soak 0")
            time.sleep(5)
        if args.keep_awake:
            device.shell("am broadcast -a com.oculus.vrpowermanager.automation_disable")
        if log_process:
            log_process.terminate()
        for reader in readers:
            if reader.ident:
                reader.join(timeout=35)

    for name in ("frames.csv.gz", "frames.csv"):
        source = remote_csv + (".gz" if name.endswith(".gz") else "")
        if "yes" in device.shell(f"test -f '{source}' && echo yes"):
            device.run("pull", source, str(folder / name), timeout=600)
            break
    device.run("pull", f"{SAVED}/Logs/ETM.log", str(folder / "ETM.log"), timeout=120)
    (folder / "run.json").write_text(json.dumps({"build": build, "run": {
        "seconds": ran, "asked_seconds": seconds, "soak": args.soak, "crashed": crashed}}, indent=2), encoding="utf-8")
    return folder


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--minutes", type=float, help="length (default 5, or 30 with --soak)")
    parser.add_argument("--soak", action="store_true", help="the game plays itself on a loop")
    parser.add_argument("--keep-awake", action="store_true", help="run with nobody wearing the headset; undone at the end")
    parser.add_argument("--serial", help="which headset, when several are connected")
    parser.add_argument("--out", help="folder for the results")
    parser.add_argument("--analyse", metavar="FOLDER", help="redo the report from an earlier run")
    args = parser.parse_args()
    if args.minutes is None:
        args.minutes = 30 if args.soak else 5
    if args.minutes <= 0:
        parser.error("--minutes must be above 0")
    folder = Path(args.analyse) if args.analyse else capture(args)
    run, build = load_run(folder)
    summary = analyse(run)
    write_report(folder, summary, build)
    print((folder / "report.md").read_text(encoding="utf-8"))
    return {"PASS": 0, "FAIL": 1}.get(summary["verdict"], 2)


if __name__ == "__main__":
    sys.exit(main())

"""py -3 Tools/Perf/test_perf_capture.py   (no headset needed)"""
import gzip, json, sys, tempfile, unittest
from pathlib import Path
sys.path.insert(0, str(Path(__file__).parent))
import perf_capture as perf

# A real line from the Quest 3, 26 December 2026.
VRAPI = ("12-26 19:30:11.000 I/VrApi   (30907): FPS=73/72,Prd=29ms,Tear=0,Early=0,Stale=3,Stale2/5/10/max=0/0/0/0,VSnc=1,"
         "Lat=-4,Fov=0,CPU4/GPU=2/3,1382/456MHz,OC=3F,TA=0/0/0,SP=N/N/N,Mem=3196MHz,Free=2469MB,PLS=0,Temp=43.0C/0.0C,"
         "TW=1.35ms,App=6.42ms,GD=0.36ms,SPC=0.00ms,CPU&GPU=15.21ms,LCnt=2(DR72,LM2),GPU%=0.61,CPU%=0.39(W0.41)")


def make_run(**changes):
    run = {"seconds": 1800, "asked_seconds": 1800, "soak": True, "crashed": False, "levels": 20,
           "frames": [{"frame": 13.9, "game": 4.0, "render": 6.0, "rhi": 3.0, "gpu": 7.0}] * 10000,
           "vrapi": [{"fps": 72, "refresh": 72, "stale": 0, "gpu_ms": 7.0}] * 1800,
           "memory": [{"mb": 600.0}] * 60, "thermal": [{"status": 0, "soc_c": 50.0, "skin_c": 38.0, "battery_c": 40.0}] * 180}
    run.update(changes)
    return run


class PerfTests(unittest.TestCase):
    def result(self, summary, name):
        return next(c["result"] for c in summary["checks"] if c["name"] == name)

    def test_percentile(self):
        self.assertEqual(perf.percentile(list(range(1, 101)), 95), 95)
        self.assertEqual(perf.percentile([5], 95), 5)
        self.assertIsNone(perf.percentile([], 95))

    def test_headset_line(self):
        v = perf.parse_vrapi(VRAPI)
        self.assertEqual((v["fps"], v["refresh"], v["stale"], v["gpu_ms"], v["temp_c"]), (73, 72, 3, 6.42, 43.0))
        self.assertEqual((v["cpu_level"], v["gpu_level"]), (2, 3))
        self.assertIsNone(perf.parse_vrapi("VrApi: something else"))

    def test_memory_and_heat(self):
        self.assertEqual(perf.parse_meminfo("  TOTAL PSS:   584530    TOTAL RSS: 741200"), 570.8)
        self.assertIsNone(perf.parse_meminfo("No process found"))
        t = perf.parse_thermal("Thermal Status: 2\nCached temperatures:\n Temperature{mValue=99.0, mType=3, mName=soc-usr, mStatus=0}\n"
                               "Current temperatures from HAL:\n Temperature{mValue=45.98, mType=3, mName=soc-usr, mStatus=0}\n"
                               " Temperature{mValue=41.0, mType=2, mName=battery, mStatus=0}")
        self.assertEqual((t["status"], t["soc_c"], t["battery_c"], t["skin_c"]), (2, 46.0, 41.0, None))

    def test_frames_file(self):
        text = ("EVENTS,FrameTime,GameThreadTime,RenderThreadTime,GPUTime\n,13.9,4,6,7\n\"a,b\",14,5,6,8\n"
                "EVENTS,FrameTime,GameThreadTime,RenderThreadTime,GPUTime,Late\n[Platform],Android\n")
        with tempfile.TemporaryDirectory() as folder:
            plain, packed = Path(folder) / "f.csv", Path(folder) / "f.csv.gz"
            plain.write_text(text)
            packed.write_bytes(gzip.compress(text.encode()))
            for path in (plain, packed):
                frames = perf.read_frames(path)
                self.assertEqual(len(frames), 2)
                self.assertEqual(frames[1]["game"], 5)
            packed.write_bytes(gzip.compress(text.encode() * 500)[:-20])
            perf.read_frames(packed)  # a cut-off file must not raise

    def test_waiting_for_the_headset_is_not_work(self):
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / "frames.csv"
            path.write_text("FrameTime,GameThreadTime,Exclusive/GameThread/WorldTickMisc\n13.9,13.9,10.9\n13.9,4,\n")
            frames = perf.read_frames(path)
        self.assertAlmostEqual(frames[0]["game"], 3.0)
        self.assertEqual(frames[1]["game"], 4.0)

    def test_good_run_passes(self):
        s = perf.analyse(make_run())
        self.assertEqual(s["verdict"], "PASS")
        self.assertEqual(s["cpu_p95_ms"], 6.0)  # slowest thread, not the sum

    def test_each_budget_can_fail(self):
        slow = [{"frame": 13.9, "game": 12.0, "gpu": 12.0}] * 10000
        for name, change in {
            "CPU p95": {"frames": slow}, "GPU p95": {"frames": slow},
            "Missed frames": {"vrapi": [{"fps": 70, "refresh": 72, "stale": 2, "gpu_ms": 7.0}] * 1800},
            "Refresh rate": {"vrapi": [{"fps": 60, "refresh": 60, "stale": 0, "gpu_ms": 7.0}] * 1800},
            "Peak memory": {"memory": [{"mb": 1900.0}] * 60},
            "Memory growth": {"memory": [{"mb": 600.0 + 3 * i} for i in range(60)]},
            "Thermal throttling": {"thermal": [{"status": 1}]},
            "Crashes": {"crashed": True}, "Levels finished": {"levels": 0},
        }.items():
            s = perf.analyse(make_run(**change))
            self.assertEqual((name, self.result(s, name), s["verdict"]), (name, "FAIL", "FAIL"))

    def test_missing_or_short_never_passes(self):
        self.assertEqual(perf.analyse(make_run(frames=[]))["verdict"], "INCOMPLETE")
        self.assertEqual(perf.analyse(make_run(vrapi=[]))["verdict"], "INCOMPLETE")
        self.assertEqual(perf.analyse(make_run(memory=[]))["verdict"], "INCOMPLETE")
        self.assertEqual(perf.analyse(make_run(seconds=600))["verdict"], "INCOMPLETE")

    def test_gpu_falls_back_to_the_headset(self):
        s = perf.analyse(make_run(frames=[{"frame": 13.9, "game": 4.0, "gpu": 0.0}] * 10000))
        self.assertEqual(s["gpu_p95_ms"], 7.0)
        self.assertIn("headset", s["gpu_source"])

    def test_report_from_a_saved_folder(self):
        with tempfile.TemporaryDirectory() as name:
            folder = Path(name)
            (folder / "run.json").write_text(json.dumps({"build": {"headset": "Quest 3"}, "run": {
                "seconds": 60, "asked_seconds": 60, "soak": True, "crashed": False}}))
            (folder / "vrapi.log").write_text((VRAPI + "\n") * 60)
            (folder / "game.log").write_text("UE: Soak pilot: 1 levels finished\nUE: Soak pilot: 2 levels finished\n")
            (folder / "frames.csv").write_text("FrameTime,GameThreadTime,GPUTime\n" + "13.9,4,0\n" * 4000)
            (folder / "memory.csv").write_text("t,mb\n" + "1,600\n" * 12)
            (folder / "thermal.csv").write_text("t,status,soc_c,skin_c,battery_c\n1,0,46,,41\n")
            run, build = perf.load_run(folder)
            summary = perf.analyse(run)
            perf.write_report(folder, summary, build)
            self.assertEqual(summary["levels_finished"], 2)
            self.assertIn("Quest 3", (folder / "report.md").read_text(encoding="utf-8"))


if __name__ == "__main__":
    unittest.main()

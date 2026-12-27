# Performance runs (T-0024)

Measures a packaged Development build on a Quest over USB and checks it against bible section 14.

```
py -3 Tools/Perf/perf_capture.py --minutes 5          # you play
py -3 Tools/Perf/perf_capture.py --soak               # 30 minutes, the game plays itself; wear the headset
py -3 Tools/Perf/perf_capture.py --soak --keep-awake  # the same with the headset on a desk
py -3 Tools/Perf/perf_capture.py --analyse Saved/Perf/<run>
py -3 Tools/Perf/test_perf_capture.py                 # checks the maths, no headset
```

The results go to `Saved/Perf/<time>/` (not committed): `report.md`, `report.json` and the raw data.
Exit code 0 = within budget, 1 = over budget, 2 = not enough data. A run cut short never passes.

| Number | Where it comes from |
|---|---|
| CPU p95 | Unreal's per-frame CSV: the slowest of the game, render and RHI threads. `WorldTickMisc` is taken off the game thread: it is where Unreal waits for the headset's next frame. Checked on a Quest 3 on 27 Dec 2026: 3.2 ms left, against 3.0 ms the kernel says the thread ran. Real work hidden in there would still show as missed frames |
| GPU p95 | The same CSV. If this device reports none, the headset's once-a-second `App` time, which hides short spikes; the report says which |
| Missed frames | `Stale` in the headset's `VrApi` line |
| Memory | `dumpsys meminfo`, total PSS, every 30 s |
| Heat | `dumpsys thermalservice` every 10 s |

Three limits are this tool's own, because the bible gives no number: missed frames at most 1%, memory growth at most
60 MB across a soak, and no thermal throttling.

`--soak` sends the console command `ETM.Soak 1` (`UETMSoakPilotSubsystem`). The pilot plays the campaign on a loop
with real aiming, heat and missiles. It does not touch the player's saved scores, and Shipping builds do not have the
command. `--keep-awake` tells the headset it is being worn and undoes that at the end. If the script is killed, undo it with
`adb shell am broadcast -a com.oculus.vrpowermanager.automation_disable`.

A locked headset cannot run the game. The script says so and waits up to 30 minutes for you to unlock it; it cannot do
that for you.

With the headset on a desk the view does not move, so use a worn run as well before trusting the GPU number.

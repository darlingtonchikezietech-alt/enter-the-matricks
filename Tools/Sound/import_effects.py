"""Imports the sounds made by make_effect_wavs.py, tune_launch.py and tune_shots.py into /Game/ETM/Audio/SFX (T-0078). make_effect_wavs.py has the command."""
import glob
import os
import unreal

FOLDER = "/Game/ETM/Audio/SFX"
wavs = sorted(glob.glob(os.path.join(unreal.Paths.project_saved_dir(), "Effects", "SFX_*.wav")))
assert wavs, "run make_effect_wavs.py first"
tasks = []
for wav in wavs:
    task = unreal.AssetImportTask()
    task.filename = wav
    task.destination_path = FOLDER
    task.automated = True
    task.replace_existing = True
    task.save = False
    tasks.append(task)
unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks(tasks)
unreal.EditorAssetLibrary.save_directory(FOLDER, only_if_is_dirty=False, recursive=True)
unreal.log(f"Effects import: {len(wavs)} sounds")

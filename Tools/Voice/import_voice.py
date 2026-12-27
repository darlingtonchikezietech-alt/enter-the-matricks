"""
Imports the recordings made by make_voice_wavs.py into /Game/ETM/Audio/VO and builds the ducking (T-0032).

  UnrealEditor-Cmd.exe ETM.uproject -run=pythonscript -script="<full path>/Tools/Voice/import_voice.py" -unattended -nullrhi

Ducking: every VO sound has the class SC_Dialogue. While one plays, Unreal applies the mix SM_RadioDuck, which turns
the default class (Master, used by every other sound) down. SC_Dialogue is not under Master, so the voice stays up.
"""
import glob
import os
import unreal

FOLDER = "/Game/ETM/Audio/VO"
DUCKED_VOLUME = 0.55
wavs = sorted(glob.glob(os.path.join(unreal.Paths.project_saved_dir(), "Voice", "VO_*.wav")))
assert wavs, "run make_voice_wavs.py first"

tools = unreal.AssetToolsHelpers.get_asset_tools()
library = unreal.EditorAssetLibrary


def make(name, cls, factory):
    path = f"{FOLDER}/{name}"
    return library.load_asset(path) if library.does_asset_exist(path) else tools.create_asset(name, FOLDER, cls, factory)


voice = make("SC_Dialogue", unreal.SoundClass, unreal.SoundClassFactory())
duck = make("SM_RadioDuck", unreal.SoundMix, unreal.SoundMixFactory())

adjuster = unreal.SoundClassAdjuster()
adjuster.set_editor_property("sound_class_object", unreal.load_asset("/Engine/EngineSounds/Master"))
adjuster.set_editor_property("volume_adjuster", DUCKED_VOLUME)
adjuster.set_editor_property("pitch_adjuster", 1.0)
adjuster.set_editor_property("apply_to_children", True)
duck.set_editor_property("sound_class_effects", [adjuster])
duck.set_editor_property("fade_in_time", 0.12)
duck.set_editor_property("fade_out_time", 0.35)
duck.set_editor_property("duration", -1.0)  # for as long as the voice plays

passive = unreal.PassiveSoundMixModifier()
passive.set_editor_property("sound_mix", duck)
passive.set_editor_property("min_volume_threshold", 0.01)
passive.set_editor_property("max_volume_threshold", 10.0)
voice.set_editor_property("passive_sound_mix_modifiers", [passive])

tasks = []
for wav in wavs:
    task = unreal.AssetImportTask()
    task.filename = wav
    task.destination_path = FOLDER
    task.automated = True
    task.replace_existing = True
    task.save = False
    tasks.append(task)
tools.import_asset_tasks(tasks)
for wav in wavs:
    sound = library.load_asset(f"{FOLDER}/{os.path.splitext(os.path.basename(wav))[0]}")
    sound.set_editor_property("sound_class_object", voice)
library.save_directory(FOLDER, only_if_is_dirty=False, recursive=True)
unreal.log(f"Voice import: {len(wavs)} lines")

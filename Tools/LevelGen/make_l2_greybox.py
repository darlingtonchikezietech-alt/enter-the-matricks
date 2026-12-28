"""
Level 2 "The Last Signal" greybox generator (T-0027). Spec: PRODUCT_BIBLE.md section 10, P-22.

Builds /Game/ETM/Maps/L2_Junction from engine basic shapes, the same way make_l1_greybox.py builds Level 1.
Hand edits made to the map in the editor are lost on regeneration: once the layout settles, stop
regenerating and edit the map directly.

Run (headless, from the game repo root):
  UnrealEditor-Cmd.exe ETM.uproject -run=pythonscript -script="Tools/LevelGen/make_l2_greybox.py" -unattended -nullrhi

Frame: centimetres. The rig sits at the origin on a 1 m stabilizer mount facing +X (down the centre lane).
Lanes run at yaw -35 (left), 0 (centre) and +35 (right), inside the cannons' +/-65 degree envelope.
  Left:   railway service trench (Siphons, ground pressure). Beyond a safety barrier the evacuation train
          stands on its track, visible over the barrier.
  Centre: the relay shaft in the far wall with the Conductor's silhouette hanging in it; the power junction
          (the objective) in the lower foreground (P-22).
  Right:  damaged transformer balcony, elevated attack positions for drones and bombers.
Nothing the player must see or shoot is behind them.
"""
import math
import os
import sys
import unreal

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import greybox_palette as palette  # noqa: E402  (shared colours, T-0066)

MAP_PATH = "/Game/ETM/Maps/L2_Junction"
CUBE = unreal.load_asset("/Engine/BasicShapes/Cube.Cube")
CYLINDER = unreal.load_asset("/Engine/BasicShapes/Cylinder.Cylinder")

RIG_BASE = 100.0          # stabilizer mount height
FAR_WALL_X = 2800.0
SIDE_WALL_Y = 1900.0
WALL_HEIGHT = 1300.0
LANE_YAW = {"Left": -35.0, "Centre": 0.0, "Right": 35.0}

# Colour by role (T-0066): first matching label prefix wins.
PAINT_RULES = [
    ("Floor", "Floor"), ("StabilizerMount", "Rig"),
    ("RelayShaft_Back", "GlowBackdrop"), ("RelayShaft_", "Trim"),
    ("Conductor_Tether", "GlowAlien"), ("Conductor_", "Silhouette"),
    ("EmergencyShutter", "Hazard"),
    ("PowerJunction", "Machine"), ("JunctionCable", "GlowObjective"),
    ("Trench_Wall", "Rust"), ("AlienCable", "GlowAlien"),
    ("SafetyBarrier", "Hazard"), ("Track_Rail", "Trim"),
    ("Train_Windows", "GlowWindow"), ("Train_Carriage", "Train"),
    ("TunnelPortal", "Rust"), ("CarriageCounter", "GlowEvac"),
    ("Balcony_Deck", "Rust"), ("Balcony_Leg", "Trim"), ("Balcony_", "Hazard"),
    ("Transformer", "Machine"),
    ("DroneGantry_Beam", "GlowEnemy"), ("DroneGantry_", "Trim"),
]

actors = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
levels = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)


def along(yaw, distance, lateral=0.0, z=0.0):
    """A point `distance` cm down the lane at `yaw`, `lateral` cm to its right."""
    r = math.radians(yaw)
    return unreal.Vector(distance * math.cos(r) - lateral * math.sin(r),
                         distance * math.sin(r) + lateral * math.cos(r), z)


def block(label, folder, centre, size, yaw=0.0, roll=0.0, mesh=None, pitch=0.0):
    """A static mesh box (or cylinder) `size` cm big, centred at `centre`."""
    actor = actors.spawn_actor_from_class(unreal.StaticMeshActor, centre, unreal.Rotator(roll, pitch, yaw))
    comp = actor.static_mesh_component
    comp.set_static_mesh(mesh or CUBE)
    comp.set_cast_shadow(False)  # no real-time shadows in the Quest baseline (bible section 14)
    actor.set_actor_scale3d(unreal.Vector(size[0] / 100.0, size[1] / 100.0, size[2] / 100.0))
    actor.set_actor_label(label)
    actor.set_folder_path(folder)
    palette.paint_by_rules(actor, label, PAINT_RULES)
    return actor


def accent(label, folder, centre, size, key, yaw=0.0):
    """A thin glowing strip or panel (no collision): colour coding that costs no light."""
    actor = block(label, folder, centre, size, yaw)
    palette.paint(actor, key)
    actor.static_mesh_component.set_collision_profile_name("NoCollision")
    return actor


def build():
    if unreal.EditorAssetLibrary.does_asset_exist(MAP_PATH):
        # Rebuild in place: open the map and clear it (keeps the asset and its references).
        if not levels.load_level(MAP_PATH):
            raise RuntimeError("Could not open " + MAP_PATH)
        for actor in actors.get_all_level_actors():
            if not isinstance(actor, unreal.WorldSettings):
                actors.destroy_actor(actor)
    elif not levels.new_level(MAP_PATH):
        raise RuntimeError("Could not create " + MAP_PATH)

    # --- Shell: floor, walls, the stabilizer mount ----------------------------------------------------------
    depth = FAR_WALL_X + 600.0
    block("Floor", "Greybox/Shell", unreal.Vector(FAR_WALL_X - depth / 2 + 400, 0, -5), (depth + 800, SIDE_WALL_Y * 2 + 200, 10))
    for side, y in (("L", -SIDE_WALL_Y), ("R", SIDE_WALL_Y)):
        block("SideWall_" + side, "Greybox/Shell", unreal.Vector(FAR_WALL_X - depth / 2, y, WALL_HEIGHT / 2), (depth, 40, WALL_HEIGHT))
    block("RearWall", "Greybox/Shell", unreal.Vector(-600, 0, WALL_HEIGHT / 2), (40, SIDE_WALL_Y * 2, WALL_HEIGHT))
    block("StabilizerMount", "Greybox/Rig", unreal.Vector(-30, 0, RIG_BASE / 2), (120, 160, RIG_BASE))

    # --- Centre: relay shaft in the far wall, the Conductor hanging in it, the power junction ----------------
    shaft_half = 450.0
    seg = SIDE_WALL_Y - shaft_half
    for side, sign in (("L", -1), ("R", 1)):
        block("FarWall_" + side, "Greybox/Centre", unreal.Vector(FAR_WALL_X, sign * (shaft_half + seg / 2), WALL_HEIGHT / 2), (40, seg, WALL_HEIGHT))
    shaft_back = FAR_WALL_X + 700.0
    block("RelayShaft_Back", "Greybox/Centre", unreal.Vector(shaft_back, 0, 1000), (40, shaft_half * 2 + 80, 2000))
    for side, sign in (("L", -1), ("R", 1)):
        block("RelayShaft_Side" + side, "Greybox/Centre", unreal.Vector((FAR_WALL_X + shaft_back) / 2, sign * (shaft_half + 20), 1000), (shaft_back - FAR_WALL_X, 40, 2000))
    block("RelayShaft_Floor", "Greybox/Centre", unreal.Vector((FAR_WALL_X + shaft_back) / 2, 0, -5), (shaft_back - FAR_WALL_X, shaft_half * 2, 10))
    # The Conductor (T-0028 builds the boss): a suspended relay engine with folded antenna limbs, high in the shaft.
    # It sleeps here during the waves. The boss itself (AConductor) hides these when it wakes and comes out.
    conductor = unreal.Vector(FAR_WALL_X + 380, 0, 1050)
    sleeping = [block("Conductor_Silhouette", "Greybox/Centre", conductor, (300, 420, 260)),
                block("Conductor_Tether", "Greybox/Centre", unreal.Vector(conductor.x, 0, 1650), (40, 40, 900))]
    for side, sign in (("L", -1), ("R", 1)):
        sleeping.append(block("Conductor_Limb" + side, "Greybox/Centre", unreal.Vector(conductor.x - 60, sign * 300, 900), (60, 60, 380), 0.0, sign * 25.0))
    for actor in sleeping:
        actor.set_editor_property("tags", ["ETM.ConductorSilhouette"])
    block("EmergencyShutter_Housing", "Greybox/Centre", unreal.Vector(FAR_WALL_X - 40, 0, WALL_HEIGHT - 60), (80, shaft_half * 2 + 120, 120))

    objective = actors.spawn_actor_from_class(unreal.MissionObjective, unreal.Vector(350, 0, 0), unreal.Rotator(0, 0, 0))
    objective.set_actor_label("PowerJunction_Objective")
    objective.set_folder_path("Gameplay")
    block("PowerJunction_Bulk", "Greybox/Centre", unreal.Vector(350, 0, 45), (180, 240, 90))
    # Power cables from the junction out to the track and to the shaft.
    block("JunctionCable_Track", "Greybox/Centre", unreal.Vector(350, -900, 5), (20, 1500, 10))
    for i, y in enumerate((-120.0, 120.0)):
        block("JunctionCable_Shaft_%d" % i, "Greybox/Centre", unreal.Vector(1550, y, 5), (2200, 20, 10))

    # --- Left: railway service trench, safety barrier, the evacuation train ----------------------------------
    yaw = LANE_YAW["Left"]
    trench_from, trench_to, trench_half, trench_wall_h = 800.0, 2300.0, 210.0, 60.0
    trench_len = trench_to - trench_from
    for side, lat in (("L", -trench_half), ("R", trench_half)):
        block("Trench_Wall" + side, "Greybox/Left", along(yaw, (trench_from + trench_to) / 2, lat, trench_wall_h / 2), (trench_len, 30, trench_wall_h), yaw)
    # Alien cables piercing the trench (bible: 00:30 beat), standing just outside its inner wall so they never hide the train.
    for i, d in enumerate((1100.0, 1600.0, 2000.0)):
        block("AlienCable_%d" % i, "Greybox/Left", along(yaw, d, trench_half + 60, 260), (30, 30, 600), yaw, 0.0, CYLINDER, 0.0)

    barrier_y, track_y = -1450.0, -1680.0
    barrier_from, barrier_to = 0.0, FAR_WALL_X - 40
    block("SafetyBarrier_Rail", "Greybox/Left", unreal.Vector((barrier_from + barrier_to) / 2, barrier_y, 110), (barrier_to - barrier_from, 12, 12))
    block("SafetyBarrier_MidRail", "Greybox/Left", unreal.Vector((barrier_from + barrier_to) / 2, barrier_y, 60), (barrier_to - barrier_from, 8, 8))
    for i in range(12):
        x = barrier_from + 50 + i * (barrier_to - barrier_from - 100) / 11
        block("SafetyBarrier_Post%02d" % i, "Greybox/Left", unreal.Vector(x, barrier_y, 60), (12, 12, 120))
    for side, off in (("L", -70.0), ("R", 70.0)):
        block("Track_Rail" + side, "Greybox/Left", unreal.Vector(FAR_WALL_X / 2, track_y + off, 8), (FAR_WALL_X + 1200, 10, 16))
    # The train: carriages on the track, tall enough to read over the barrier from the seat.
    carriage_len, carriage_gap, carriage_h = 620.0, 60.0, 330.0
    for i in range(4):
        x = 150 + carriage_len / 2 + i * (carriage_len + carriage_gap)
        body = block("Train_Carriage%d" % i, "Greybox/Left/Train", unreal.Vector(x, track_y, 40 + carriage_h / 2), (carriage_len, 260, carriage_h))
        windows = block("Train_Windows%d" % i, "Greybox/Left/Train", unreal.Vector(x, track_y + 131, 40 + carriage_h * 0.65), (carriage_len - 80, 4, 70))
        # ALevel2Signal drives them out during the level, the one nearest the tunnel first.
        for part in (body, windows):
            part.static_mesh_component.set_mobility(unreal.ComponentMobility.MOVABLE)
            part.set_editor_property("tags", ["ETM.TrainCarriage.%d" % (3 - i)])
    # Tunnel portal where the track leaves through the far wall (the train's exit, bible 08:00 beat).
    block("TunnelPortal_Lintel", "Greybox/Left", unreal.Vector(FAR_WALL_X - 60, track_y, 520), (80, 420, 80))
    # Its dark mouth on the wall's face: the carriages pass into it and out of sight.
    accent("TunnelPortal_Mouth", "Greybox/Left", unreal.Vector(FAR_WALL_X - 22, track_y, 240), (4, 380, 480), "Silhouette").set_editor_property("tags", ["ETM.TrainTunnel"])
    # Carriage counter on the side wall above the track (train progress, P-14).
    for i in range(8):
        lamp = block("CarriageCounter_%d" % i, "Greybox/Left", unreal.Vector(400 + i * 280, -SIDE_WALL_Y + 40, 620), (30, 30, 30))
        lamp.set_editor_property("tags", ["ETM.CarriageCounter"])  # ALevel2Signal lights them as carriages clear

    # --- Right: damaged transformer balcony --------------------------------------------------------------------
    yaw = LANE_YAW["Right"]
    deck_z, deck_from, deck_to, deck_w = 450.0, 1100.0, 2300.0, 420.0  # starts 11 m out so it never hides the drone entrance
    deck_len = deck_to - deck_from
    block("Balcony_Deck", "Greybox/Right", along(yaw, (deck_from + deck_to) / 2, 0, deck_z - 20), (deck_len, deck_w, 40), yaw)
    for i, d in enumerate(range(int(deck_from) + 100, int(deck_to), 400)):
        for side, lat in (("L", -deck_w / 2 + 30), ("R", deck_w / 2 - 30)):
            block("Balcony_Leg%d%s" % (i, side), "Greybox/Right", along(yaw, d, lat, (deck_z - 40) / 2), (40, 40, deck_z - 40), yaw)
    # Transformers along the outer edge of the deck, clear of the lane centre line.
    for i, d in enumerate((1300.0, 1700.0, 2100.0)):
        block("Transformer_%d" % i, "Greybox/Right", along(yaw, d, deck_w / 2 - 50, deck_z + 100), (160, 80, 200), yaw)
    block("Balcony_BrokenRail", "Greybox/Right", along(yaw, deck_from + 150, -deck_w / 2 + 10, deck_z + 50), (300, 10, 10), yaw - 12, 18.0)
    block("Balcony_Rail", "Greybox/Right", along(yaw, (deck_from + deck_to) / 2 + 200, -deck_w / 2 + 10, deck_z + 90), (deck_len - 400, 10, 10), yaw)
    gantry_d = 2300.0
    for side, lat in (("L", -280.0), ("R", 280.0)):
        block("DroneGantry_Pillar" + side, "Greybox/Right", along(yaw, gantry_d, lat, 600), (60, 60, 1200), yaw)
    block("DroneGantry_Beam", "Greybox/Right", along(yaw, gantry_d, 0, 1180), (60, 620, 40), yaw)

    # --- Gameplay: rig start, entrances, encounter director, light ------------------------------------------
    start = actors.spawn_actor_from_class(unreal.PlayerStart, unreal.Vector(0, 0, RIG_BASE), unreal.Rotator(0, 0, 0))
    start.set_actor_label("RigStart")
    start.set_folder_path("Gameplay")

    # Entrance 0 left trench mouth, 1 centre (under the relay shaft), 2 right, above the balcony.
    entrance_points = [
        ("Entrance_0_Trench", along(LANE_YAW["Left"], trench_to - 200, 0, 0), LANE_YAW["Left"]),
        ("Entrance_1_RelayShaft", unreal.Vector(FAR_WALL_X - 400, 0, 0), 0.0),
        ("Entrance_2_Balcony", along(LANE_YAW["Right"], gantry_d - 150, 0, deck_z + 300), LANE_YAW["Right"]),
    ]
    entrances = []
    for label, at, lane_yaw in entrance_points:
        point = actors.spawn_actor_from_class(unreal.TargetPoint, at, unreal.Rotator(0, 0, lane_yaw + 180.0))
        point.set_actor_label(label)
        point.set_folder_path("Gameplay/Entrances")
        entrances.append(point)

    director = actors.spawn_actor_from_class(unreal.EncounterDirector, unreal.Vector(0, 0, 0), unreal.Rotator(0, 0, 0))
    director.set_actor_label("EncounterDirector")
    director.set_folder_path("Gameplay")
    director.set_editor_property("entrances", entrances)
    director.set_editor_property("entrance_scatter", 120.0)
    # Phases stay empty: the game mode plays Level 2's schedule from code (ETMLevel2::MakeSchedule, T-0029).

    sun = actors.spawn_actor_from_class(unreal.DirectionalLight, unreal.Vector(0, 0, 1500), unreal.Rotator(0, -50, 20))  # from behind the rig: faces toward the player are lit
    sun.set_actor_label("JunctionLight")
    sun.set_folder_path("Lighting")
    light = sun.get_component_by_class(unreal.DirectionalLightComponent)
    light.set_mobility(unreal.ComponentMobility.MOVABLE)
    light.set_cast_shadows(False)
    light.set_intensity(6.0)

    # --- Colour accents and backdrop (T-0066) -------------------------------------------------------------
    # Red frame around the relay shaft mouth: enemies come from red.
    accent("RelayShaft_GlowTop", "Colour/Centre", unreal.Vector(FAR_WALL_X - 25, 0, WALL_HEIGHT - 140), (10, shaft_half * 2, 20), "GlowEnemy")
    for side, sign in (("L", -1), ("R", 1)):
        accent("RelayShaft_Glow" + side, "Colour/Centre", unreal.Vector(FAR_WALL_X - 25, sign * (shaft_half - 10), (WALL_HEIGHT - 150) / 2), (10, 20, WALL_HEIGHT - 150), "GlowEnemy")
    # Cyan band on the power junction: the thing you protect.
    accent("PowerJunction_Glow", "Colour/Centre", unreal.Vector(350, 0, 92), (190, 250, 6), "GlowObjective").set_editor_property("tags", ["ETM.JunctionGlow"])  # red while it is drained
    # Amber warning glow on each transformer face toward the rig.
    for i, d in enumerate((1300.0, 1700.0, 2100.0)):
        accent("Transformer_Glow%d" % i, "Colour/Right", along(LANE_YAW["Right"], d - 82, deck_w / 2 - 50, deck_z + 140), (4, 60, 40), "GlowHazard", LANE_YAW["Right"])
    # Wall light strips so the room's size reads in the dark.
    for side, y in (("L", -SIDE_WALL_Y + 22), ("R", SIDE_WALL_Y - 22)):
        accent("WallStrip_" + side, "Colour/Shell", unreal.Vector(FAR_WALL_X / 2 - 300, y, WALL_HEIGHT - 150), (FAR_WALL_X + 400, 6, 14), "GlowEvac" if side == "L" else "GlowHazard")
    palette.sky_dome("L2", actors)
    # Three coloured pools (movable, no shadows): junction, the Conductor's shaft, the balcony.
    palette.glow_light("JunctionGlow", unreal.Vector(350, 0, 260), (0.2, 0.85, 1.0), 6000.0, 700.0, actors)
    palette.glow_light("ShaftGlow", unreal.Vector(FAR_WALL_X + 200, 0, 900), (0.9, 0.15, 1.0), 25000.0, 1500.0, actors)
    palette.glow_light("BalconyGlow", along(LANE_YAW["Right"], 1700, 0, deck_z + 250), (1.0, 0.6, 0.15), 10000.0, 1100.0, actors)
    light.set_light_color(unreal.LinearColor(1.0, 0.88, 0.78, 1.0))  # warm, late-evening key light

    if not levels.save_current_level():
        raise RuntimeError("Could not save " + MAP_PATH)
    unreal.log("L2 greybox generated: " + MAP_PATH)


build()

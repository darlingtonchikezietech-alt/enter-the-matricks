"""
Shared colour palette for the greybox arenas (T-0066). A placeholder look that makes the layout readable in the
headset before the final environment art (T-0035): structure, hazards, the objective, enemy entrances and lane
landmarks are told apart by colour, and glowing accents replace real lights where possible.

Creates (or updates) two parent materials and one material instance per palette entry under
/Game/ETM/Environments/Greybox, so both level generators share them:
  M_GreyboxLit    default lit, BaseColor + Emissive vector parameters (Emissive lifts faces the light misses)
  M_GreyboxGlow   unlit, two-sided, Emissive only: light strips, signs, and the sky backdrop
Quest budget (bible section 14): no textures, no shadows, two shaders in all.

Used by make_l1_greybox.py and make_l2_greybox.py: call ensure() once, then paint(actor, key).
"""
import unreal

FOLDER = "/Game/ETM/Environments/Greybox"

# key: (parent, base colour, emissive colour). Linear colours. Lit entries carry a little emissive so walls
# facing away from the single directional light are dark-tinted rather than black.
PALETTE = {
    # Structure
    "Floor":       ("Lit", (0.035, 0.040, 0.050), (0.004, 0.005, 0.007)),
    "Wall":        ("Lit", (0.120, 0.135, 0.165), (0.010, 0.012, 0.018)),
    "Trim":        ("Lit", (0.300, 0.320, 0.350), (0.015, 0.015, 0.020)),
    "Rig":         ("Lit", (0.080, 0.085, 0.095), (0.004, 0.004, 0.005)),
    # Industrial dressing
    "Rust":        ("Lit", (0.380, 0.150, 0.050), (0.020, 0.008, 0.002)),
    "Hazard":      ("Lit", (0.850, 0.550, 0.020), (0.060, 0.035, 0.000)),
    "Machine":     ("Lit", (0.060, 0.150, 0.110), (0.004, 0.010, 0.008)),
    "Train":       ("Lit", (0.050, 0.160, 0.450), (0.004, 0.012, 0.035)),
    "Door":        ("Lit", (0.180, 0.050, 0.050), (0.030, 0.004, 0.004)),
    "Silhouette":  ("Lit", (0.010, 0.010, 0.012), (0.000, 0.000, 0.000)),
    # Glow accents (unlit)
    "GlowObjective": ("Glow", None, (0.10, 1.60, 2.20)),   # cyan: the thing you protect
    "GlowEnemy":     ("Glow", None, (2.40, 0.15, 0.10)),   # red: where enemies come from
    "GlowEvac":      ("Glow", None, (0.20, 2.00, 0.35)),   # green: evacuation progress
    "GlowAlien":     ("Glow", None, (1.20, 0.10, 1.40)),   # magenta: alien growth and the Conductor
    "GlowWindow":    ("Glow", None, (1.60, 1.30, 0.70)),   # warm: lit train windows
    "GlowHazard":    ("Glow", None, (2.00, 1.10, 0.05)),   # amber: warnings and transformers
    "GlowBackdrop":  ("Glow", None, (0.30, 0.04, 0.36)),   # dim magenta: behind the Conductor, so its silhouette reads
}

SKY = {  # per level: the backdrop dome colour (unlit), dark so it reads as a sky, not a wall
    "L1": (0.010, 0.030, 0.060),
    "L2": (0.045, 0.015, 0.050),
}

_materials = {}
assets = unreal.AssetToolsHelpers.get_asset_tools()
mel = unreal.MaterialEditingLibrary


def _parent(name, lit):
    path = FOLDER + "/" + name
    if unreal.EditorAssetLibrary.does_asset_exist(path):
        return unreal.load_asset(path)
    material = assets.create_asset(name, FOLDER, unreal.Material, unreal.MaterialFactoryNew())
    if lit:
        base = mel.create_material_expression(material, unreal.MaterialExpressionVectorParameter, -400, 0)
        base.set_editor_property("parameter_name", "BaseColor")
        base.set_editor_property("default_value", unreal.LinearColor(0.2, 0.2, 0.2, 1))
        mel.connect_material_property(base, "", unreal.MaterialProperty.MP_BASE_COLOR)
        rough = mel.create_material_expression(material, unreal.MaterialExpressionConstant, -400, 200)
        rough.set_editor_property("r", 0.75)
        mel.connect_material_property(rough, "", unreal.MaterialProperty.MP_ROUGHNESS)
    else:
        material.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
        material.set_editor_property("two_sided", True)
    glow = mel.create_material_expression(material, unreal.MaterialExpressionVectorParameter, -400, 400)
    glow.set_editor_property("parameter_name", "Emissive")
    glow.set_editor_property("default_value", unreal.LinearColor(0, 0, 0, 1))
    mel.connect_material_property(glow, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    mel.recompile_material(material)
    unreal.EditorAssetLibrary.save_loaded_asset(material)
    return material


def _instance(name, parent, base, emissive):
    path = FOLDER + "/" + name
    if unreal.EditorAssetLibrary.does_asset_exist(path):
        instance = unreal.load_asset(path)
    else:
        instance = assets.create_asset(name, FOLDER, unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
    mel.set_material_instance_parent(instance, parent)
    if base is not None:
        mel.set_material_instance_vector_parameter_value(instance, "BaseColor", unreal.LinearColor(*base, 1.0))
    mel.set_material_instance_vector_parameter_value(instance, "Emissive", unreal.LinearColor(*emissive, 1.0))
    mel.update_material_instance(instance)
    unreal.EditorAssetLibrary.save_loaded_asset(instance)
    return instance


def ensure():
    """Creates or refreshes every palette material. Safe to call on each generation."""
    if _materials:
        return
    lit = _parent("M_GreyboxLit", True)
    glow = _parent("M_GreyboxGlow", False)
    for key, (kind, base, emissive) in PALETTE.items():
        _materials[key] = _instance("MI_Greybox_" + key, lit if kind == "Lit" else glow, base, emissive)
    for level, colour in SKY.items():
        _materials["Sky" + level] = _instance("MI_Greybox_Sky" + level, glow, None, colour)


def paint(actor, key):
    """Gives a StaticMeshActor the palette material `key`."""
    ensure()
    actor.static_mesh_component.set_material(0, _materials[key])
    return actor


def paint_by_rules(actor, label, rules, default="Wall"):
    """Paints by the first (label prefix, key) rule that matches; the default otherwise."""
    for prefix, key in rules:
        if label.startswith(prefix):
            return paint(actor, key)
    return paint(actor, default)


def sky_dome(level, actors_subsystem, radius=12000.0):
    """A huge unlit sphere around the arena so the open roof shows a tinted sky instead of black."""
    ensure()
    sphere = unreal.load_asset("/Engine/BasicShapes/Sphere.Sphere")
    dome = actors_subsystem.spawn_actor_from_class(unreal.StaticMeshActor, unreal.Vector(0, 0, 0), unreal.Rotator(0, 0, 0))
    comp = dome.static_mesh_component
    comp.set_static_mesh(sphere)
    comp.set_material(0, _materials["Sky" + level])
    comp.set_cast_shadow(False)
    comp.set_collision_profile_name("NoCollision")  # a solid sphere would block every trace from inside
    dome.set_actor_scale3d(unreal.Vector(radius / 50.0, radius / 50.0, radius / 50.0))  # engine sphere is 100 cm across
    dome.set_actor_label("SkyDome")
    dome.set_folder_path("Lighting")
    return dome


def glow_light(label, location, colour, intensity, radius, actors_subsystem):
    """A movable, shadowless point light: a coloured pool around a landmark. Keep to a few per level."""
    actor = actors_subsystem.spawn_actor_from_class(unreal.PointLight, location, unreal.Rotator(0, 0, 0))
    light = actor.get_component_by_class(unreal.PointLightComponent)
    light.set_mobility(unreal.ComponentMobility.MOVABLE)
    light.set_cast_shadows(False)
    light.set_light_color(unreal.LinearColor(*colour, 1.0))
    light.set_intensity(intensity)
    light.set_attenuation_radius(radius)
    actor.set_actor_label(label)
    actor.set_folder_path("Lighting")
    return actor

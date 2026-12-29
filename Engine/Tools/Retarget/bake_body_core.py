"""Bake or check the shipped reference with Blender 4.3.2. See Runtime/Retarget/README.md."""
import json
import sys
from pathlib import Path

import bpy
from mathutils import Matrix, Quaternion, Vector

HERE = Path(__file__).resolve().parent
OUTPUT = HERE.parents[1] / "Runtime/Retarget/Runtime/Data/humanoid_reference.json"
# Blender world X,Y,Z -> Afterlight X,Z,-Y. Local bone frames stay intact.
BASIS = Matrix(((1, 0, 0, 0), (0, 0, 1, 0), (0, -1, 0, 0), (0, 0, 0, 1)))
aims = {}
roles = {"root": "root"}
follows = {}


def chain(kind, names, suffix=""):
    joints = [name + suffix for name in names.split()]
    roles.update(dict.fromkeys(joints, kind))
    aims.update(zip(joints, joints[1:]))


chain("body", "pelvis spine_01 spine_02 spine_03 spine_04 spine_05 neck_01 neck_02 head")
for side in ("_l", "_r"):
    chain("body", "clavicle upper_arm forearm hand", side)
    chain("body", "thigh shin foot toes", side)
    aims["hand" + side] = "middle_meta" + side
    for digit in ("thumb", "index", "middle", "ring", "little"):
        segments = ["01", "02", "03"]
        if digit != "thumb":
            segments.insert(0, "meta")
        chain("finger", " ".join(digit + "_" + s for s in segments), side)
    for part in ("hand", "foot"):
        follows[part + "_ik" + side] = part + side


def role(name):
    if name in roles:
        return roles[name]
    if "_ik" in name or "_pole_" in name:
        return "ik"
    if "_twist_" in name:
        return "twist"
    if name.startswith("tag_") or "_socket_" in name or name in ("mass_center", "ground"):
        return "socket"
    if "_corrective_" in name or name.split("_")[0] in {
        "biceps", "triceps", "back", "pectoral", "abdomen", "calf", "quadriceps", "glute"
    }:
        return "corrective"
    if name.startswith(("heel_roll_", "toe_roll_", "shoulder_pivot_")):
        return "ik"
    if name.startswith(("palm_", "wrist_", "scapula_", "ankle_", "patella_")):
        return "corrective"
    return "body"


bpy.ops.wm.read_factory_settings(use_empty=True)
bpy.ops.import_scene.fbx(filepath=str(Path(sys.argv[sys.argv.index("--") + 1]).resolve()),
                         automatic_bone_orientation=False, ignore_leaf_bones=False)
rig, = [obj for obj in bpy.context.scene.objects if obj.type == "ARMATURE"]
world = {b.name: BASIS @ rig.matrix_world @ b.matrix_local for b in rig.data.bones}
assert len(world) == 187 and set(roles).issubset(world)
bones = []
for bone in rig.data.bones:
    name = bone.name
    parent = bone.parent.name if bone.parent else ""
    local = world[parent].inverted() @ world[name] if parent else world[name]
    q = local.to_quaternion()
    entry = dict(name=name, parent=parent, kind=role(name),
                 position=list(local.translation), rotation=[q.x, q.y, q.z, q.w])
    if name in aims:
        entry["aim"] = aims[name]
    if name in follows:
        entry["follows"] = follows[name]
    bones.append(entry)

floor = min(world[n].translation.y for n in ("foot_l", "foot_r", "toes_l", "toes_r"))
data = dict(format="ae-humanoid-v1", name="AfterlightEngine Humanoid",
            units="metres, +Y up, facing +Z, left toward +X, relaxed A-pose",
            hipsHeight=world["pelvis"].translation.y - floor, bones=bones)
encoded = json.dumps(data, indent="\t", allow_nan=False) + "\n"
if "--check" in sys.argv:
    encoded = OUTPUT.read_text()
stored = json.loads(encoded)
assert len(stored["bones"]) == len(world)
rebuilt = {}
errors = []
for entry in stored["bones"]:
    name, parent = entry["name"], entry["parent"]
    x, y, z, w = entry["rotation"]
    local = Matrix.Translation(Vector(entry["position"])) @ Quaternion((w, x, y, z)).to_matrix().to_4x4()
    rebuilt[name] = rebuilt[parent] @ local if parent else local
    # Each column is one of the three oriented unit axes or the joint origin.
    for col in range(4):
        error = (rebuilt[name].col[col] - world[name].col[col]).length
        assert error < 1e-5, (name, col, error)
        errors.append(error)
assert stored == data, "Body Core hierarchy, metadata or transforms have changed"
print(f"{len(rebuilt)} origins, {3*len(rebuilt)} axes verified, max column error {max(errors):.3g}")
if "--check" not in sys.argv:
    OUTPUT.write_text(encoded)

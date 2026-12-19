# Writes rig.json (a small character with physics, IK, a deforming mesh, events and several clips) and scripts.json (what the
# runtimes have to play exactly like the editor's engine: crossfades, layers, masks, blends, state machines, physics).
# Run it again after changing it: python make_rig.py
import json, os, random

here = os.path.dirname(os.path.abspath(__file__))
rnd = random.Random(7)


def rot(*keys): return [{"time": t, "value": v} for t, v in keys]


def curved(*keys):
    out = []
    for i, (t, v) in enumerate(keys):
        k = {"time": t, "value": v}
        if i + 1 < len(keys):
            t1, v1 = keys[i + 1]
            k["curve"] = [t + (t1 - t) * .3, v, t + (t1 - t) * .7, v1]
        out.append(k)
    return out


bones = [{"name": "root"}, {"name": "body", "parent": "root", "length": 60, "y": 80, "rotation": 90},
         {"name": "arm", "parent": "body", "length": 40, "x": 50, "rotation": -150}, {"name": "hand", "parent": "arm", "length": 20, "x": 40},
         {"name": "thigh", "parent": "root", "length": 40, "y": 80, "rotation": -80}, {"name": "shin", "parent": "thigh", "length": 40, "x": 40, "rotation": -20},
         {"name": "foot", "parent": "root", "x": 10, "y": 2}]
for i in range(4):
    bones.append({"name": f"tail{i}", "parent": f"tail{i-1}" if i else "body", "length": 25, "x": 25 if i else 5, "rotation": 8 if i else 100})
bones.append({"name": "badge", "parent": "body", "length": 15, "x": 30, "y": 6})
bones.append({"name": "look", "parent": "body", "x": 60, "rotation": 5})
bones.append({"name": "wheel", "parent": "root", "length": 10, "x": -60})

physics = [{"name": f"tail{i}", "order": 2 + i, "bone": f"tail{i}", "rotate": 1, "inertia": .5 + i * .1, "strength": 70, "damping": .86,
            "mass": 1 + i * .2, **({"gravity": 2} if i == 3 else {}), **({"shearX": .3} if i == 2 else {})} for i in range(4)]
physics.append({"name": "badge", "order": 7, "bone": "badge", "x": 1, "y": .8, "rotate": .5, "scaleX": .6, "inertia": .8, "strength": 110, "damping": .9,
                "wind": 1, "gravity": -1, "limit": 2000, "fps": 45, "mix": .9, "windGlobal": True})

mesh = {"type": "mesh", "uvs": [0, 1, 0, 0, 1, 0, 1, 1], "triangles": [0, 1, 2, 2, 3, 0], "hull": 4, "width": 30, "height": 20,
        "vertices": [0, -10, 0, 10, 30, 10, 30, -10]}
tail = {"type": "mesh", "uvs": [0, 1, 0, 0, 1, 0, 1, 1], "triangles": [0, 1, 2, 2, 3, 0], "hull": 4, "width": 50, "height": 10,
        "vertices": [1, 7, 0, -5, 1, 1, 7, 0, 5, 1, 2, 8, 20, 5, .5, 9, -5, 5, .5, 2, 8, 20, -5, .5, 9, -5, -5, .5]}

rig = {
    "skeleton": {"spine": "4.2.00", "width": 100, "height": 200},
    "bones": bones,
    "slots": [{"name": "tail", "bone": "tail0", "attachment": "tail"}, {"name": "body", "bone": "body", "attachment": "body"},
              {"name": "hand", "bone": "hand", "attachment": "hand"}, {"name": "badge", "bone": "badge", "attachment": "badge", "color": "ff8040c0"}],
    "ik": [{"name": "leg", "order": 0, "bones": ["thigh", "shin"], "target": "foot", "bendPositive": False}],
    "transform": [{"name": "look", "order": 1, "bones": ["look"], "target": "hand", "mixRotate": .4, "mixX": 0, "mixScaleX": 0, "mixShearY": 0}],
    "physics": physics,
    "skins": [{"name": "default", "attachments": {
        "tail": {"tail": tail}, "body": {"body": {"x": 30, "rotation": -90, "width": 40, "height": 60}},
        "hand": {"hand": mesh, "fist": {"x": 8, "width": 16, "height": 16}}, "badge": {"badge": {"x": 7, "width": 14, "height": 14}}}}],
    "events": {"step": {}, "swing": {"int": 3}, "land": {"string": "hard"}},
    "animations": {
        "idle": {"bones": {"body": {"rotate": curved((0, 0), (.6, 3), (1.2, 0))}, "arm": {"rotate": curved((0, 0), (.6, 8), (1.2, 0))}}},
        "walk": {"bones": {"body": {"rotate": rot((0, -4), (.4, 4), (.8, -4)), "translate": [{"time": 0}, {"time": .2, "y": 5}, {"time": .4}, {"time": .6, "y": 5}, {"time": .8}]},
                           "arm": {"rotate": rot((0, 30), (.4, -30), (.8, 30))},
                           "foot": {"translate": [{"time": 0, "x": 20}, {"time": .4, "x": -20}, {"time": .6, "y": 12}, {"time": .8, "x": 20}]}},
                 "events": [{"time": .2, "name": "step"}, {"time": .6, "name": "step"}]},
        "run": {"bones": {"body": {"rotate": rot((0, -14), (.25, -8), (.5, -14))}, "arm": {"rotate": rot((0, 80), (.25, -60), (.5, 80))},
                          "hand": {"rotate": rot((0, 40), (.5, 40))},
                          "foot": {"translate": [{"time": 0, "x": 35}, {"time": .25, "x": -35}, {"time": .4, "y": 25}, {"time": .5, "x": 35}]}},
                "events": [{"time": .1, "name": "step"}, {"time": .35, "name": "step"}]},
        "jump": {"bones": {"root": {"translate": [{"time": 0}, {"time": .3, "y": 70}, {"time": .6}]}, "body": {"scale": [{"time": 0}, {"time": .1, "x": .8, "y": 1.2}, {"time": .6}]},
                           "wheel": {"rotate": rot((0, 0), (.6, 300))}},
                 "physics": {"badge": {"reset": [{"time": .3}]}},
                 "events": [{"time": .6, "name": "land"}]},
        "attack": {"bones": {"arm": {"rotate": rot((0, 0), (.15, 175), (.4, -175)), "shear": [{"time": 0}, {"time": .2, "x": 10, "y": 4}, {"time": .4}]}, "wheel": {"rotate": rot((0, -170), (.4, -100))}},
                   "slots": {"hand": {"attachment": [{"time": 0, "name": "fist"}, {"time": .35, "name": "hand"}], "rgba": [{"time": 0, "color": "ffffffff"}, {"time": .2, "color": "ff000080"}, {"time": .4, "color": "ffffffff"}]}},
                   "ik": {"leg": [{"time": 0, "mix": 1, "bendPositive": False}, {"time": .2, "mix": .2, "bendPositive": False}, {"time": .4, "mix": 1, "bendPositive": False}]},
                   "drawOrder": [{"time": .1, "offsets": [{"slot": "tail", "offset": 2}]}, {"time": .3}],
                   "events": [{"time": .15, "name": "swing", "int": 9}]},
        "squash": {"bones": {"hand": {"rotate": rot((0, 20), (.5, -20), (1, 20))}},
                   "transform": {"look": [{"time": 0, "mixRotate": 1, "mixX": 0, "mixScaleX": 0, "mixShearY": 0}, {"time": 1, "mixRotate": 0, "mixX": 0, "mixScaleX": 0, "mixShearY": 0}]},
                   "attachments": {"default": {"hand": {"hand": {"deform": [{"time": 0}, {"time": .5, "offset": 2, "vertices": [6, -3, 8, 2]}, {"time": 1}]}}}}},
        "windy": {"physics": {"": {"wind": [{"time": 0, "value": 0}, {"time": .5, "value": 8}, {"time": 1, "value": -4}]},
                              "tail1": {"strength": [{"time": 0, "value": 30}, {"time": 1, "value": 150}], "mix": [{"time": 0, "value": 1}, {"time": 1, "value": .4}]}}},
    },
}
json.dump(rig, open(os.path.join(here, "rig.json"), "w", newline="\n"), indent=1)

clips = list(rig["animations"])
F = .01663  # not a whole number of frames per key: rounding must not decide whether an event is reached
S = ["sample"]
machine = {
    "osteonStateMachine": 1, "entry": "Move",
    "parameters": [{"name": "speed", "type": "float", "default": 0}, {"name": "attack", "type": "trigger"}, {"name": "air", "type": "bool"}, {"name": "hp", "type": "int", "default": 3}],
    "states": [{"name": "Move", "blendParameter": "speed", "blend": [{"animation": "idle", "at": 0}, {"animation": "walk", "at": 1}, {"animation": "run", "at": 3}]},
               {"name": "Attack", "animation": "attack", "loop": False, "speed": 1.5}, {"name": "Jump", "animation": "jump", "loop": False}, {"name": "Down", "animation": ""}],
    "transitions": [{"anyState": True, "to": "Down", "conditions": [{"param": "hp", "op": "==", "value": 0}], "mix": .3},
                    {"anyState": True, "to": "Attack", "conditions": [{"param": "attack", "op": "triggered"}], "mix": .1, "interruptible": True},
                    {"from": "Attack", "to": "Move", "exitTime": 1, "conditions": [], "mix": .2},
                    {"from": "Move", "to": "Jump", "conditions": [{"param": "air", "op": "true"}], "mix": .15},
                    {"from": "Jump", "to": "Move", "exitTime": .9, "conditions": [{"param": "air", "op": "false"}], "mix": .25, "interruptible": True},
                    {"from": "Down", "to": "Move", "conditions": [{"param": "hp", "op": ">", "value": 0}, {"param": "speed", "op": "<", "value": 2}], "mix": 0}]}

scripts = [
    {"name": "physics alone", "steps": [["play", 0, "walk", True], ["update", F, 20], S, ["update", .0331, 20], S, ["update", .00697, 100], S]},
    {"name": "physics keys", "steps": [["play", 0, "windy", True], ["update", F, 25], S, ["update", F, 25], S, ["play", 0, "jump", False], ["update", F, 25], S]},
    {"name": "fade back old bones", "mix": .3, "steps": [["play", 0, "run", True], ["update", F, 9], ["play", 0, "squash", True], ["update", F, 5], S, ["update", F, 8], S, ["update", F, 8], S]},
    {"name": "cut short twice", "mix": .4, "steps": [["play", 0, "attack", False], ["update", F, 12], ["play", 0, "run", True], ["update", F, 6], S, ["play", 0, "jump", False], ["update", F, 6], S, ["play", 0, "walk", True], ["update", F, 6], S, ["update", F, 30], S]},
    {"name": "speeds", "mix": .3, "steps": [["play", 0, "walk", True], ["speed", 0, 2], ["update", F, 10], ["play", 0, "run", True], ["speed", 0, 0], ["update", F, 6], S, ["update", F, 20], S]},
    {"name": "short way round", "mix": .5, "steps": [["play", 0, "attack", False], ["update", F, 9], ["play", 0, "jump", False], ["update", F, 5], S, ["update", F, 10], S, ["update", F, 10], S]},
    {"name": "queue", "steps": [["play", 0, "attack", False], ["queue", 0, "walk", True, 0], ["queue", 0, "run", True, .5], ["update", F, 20], S, ["update", F, 20], S, ["update", F, 40], S]},
    {"name": "additive and mask", "steps": [["additive", 1, True], ["mask", 2, ["arm"]], ["play", 0, "walk", True], ["play", 1, "squash", True], ["play", 2, "attack", True], ["alpha", 2, .7], ["update", F, 15], S,
                                            ["play", 2, "run", True], ["update", F, 5], S, ["empty", 2, .2], ["update", F, 6], S, ["empty", 0, .1], ["update", F, 3], S, ["update", F, 12], S]},
    {"name": "blend", "steps": [["blend", 0, [["run", 3], ["idle", 0], ["walk", 1]], .3, True], ["update", F, 20], S, ["blendValue", 0, 2.2], ["update", F, 12], S, ["play", 0, "jump", False], ["update", F, 5], S,
                                ["blend", 0, [["idle", 0], ["walk", 1]], 5, True], ["update", F, 40], S]},
    {"name": "state machine", "machine": machine, "steps": [["update", F, 10], S, ["float", "speed", .6], ["update", F, 30], S, ["trigger", "attack"], ["update", F, 4], S, ["trigger", "attack"], ["update", F, 6], S, ["update", F, 30], S,
                                                            ["float", "speed", 3], ["bool", "air", True], ["update", F, 12], S, ["bool", "air", False], ["update", F, 25], S, ["float", "hp", 0], ["update", F, 12], S, ["update", F, 12], S,
                                                            ["float", "hp", 2], ["update", F, 5], S, ["float", "speed", 1], ["update", F, 30], S]},
]
# Random play: whatever a game may do.
for n in range(30):
    steps = [["additive", 2, True], ["mask", 1, [rnd.choice(["arm", "tail0", "body"])]]]
    for t in range(3): steps.append(["play", t, rnd.choice(clips), rnd.random() < .7])
    for _ in range(14):
        t = rnd.randrange(3)
        op = rnd.choice(["play", "play", "play", "queue", "empty", "speed", "alpha", "blend"])
        if op == "play": steps.append(["play", t, rnd.choice(clips + [None]), rnd.random() < .7])
        elif op == "queue": steps.append(["queue", t, rnd.choice(clips), True, rnd.choice([0, .2])])
        elif op == "empty": steps.append(["empty", t, rnd.choice([0, .15, .4])])
        elif op == "speed": steps.append(["speed", t, rnd.choice([0, .5, 1.7])])
        elif op == "alpha": steps.append(["alpha", t, rnd.choice([.3, .8])])
        else: steps.append(["blend", t, [[c, i] for i, c in enumerate(rnd.sample(clips, 3))], round(rnd.uniform(-.2, 2.2), 2), True])
        steps += [["update", rnd.choice([F, .0331, .00697]), rnd.randrange(1, 14)], S]
    scripts.append({"name": f"random {n}", "mix": rnd.choice([.1, .25, .5]), "steps": steps})
ops = [["trigger", "attack"], ["bool", "air", True], ["bool", "air", False]] + [["float", "speed", v] for v in (0, .5, 1, 1.8, 3)] + [["float", "hp", v] for v in (0, 2)]
for n in range(10):
    steps = []
    for _ in range(20): steps += [rnd.choice(ops), ["update", rnd.choice([F, .0331]), rnd.randrange(1, 20)], S]
    scripts.append({"name": f"random machine {n}", "machine": machine, "steps": steps})
json.dump(scripts, open(os.path.join(here, "scripts.json"), "w", newline="\n"), indent=None, separators=(",", ":"))

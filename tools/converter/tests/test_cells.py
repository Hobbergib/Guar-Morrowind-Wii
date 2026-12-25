"""Tests for cells in the pack (.gcl files)."""

import contextlib
import io
import math
import struct
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))

import cells  # noqa: E402
import guarconv  # noqa: E402
from esm import ContentFile, Header, Record, write_content_file, zstring  # noqa: E402
from loadorder import merge  # noqa: E402
from pack import PackReader  # noqa: E402
from test_loadorder import exterior, named, sub  # noqa: E402
from test_nif import barrel  # noqa: E402
from test_texture import dds  # noqa: E402


def placed(number, obj, pos=(0.0, 0.0, 0.0), rot=(0.0, 0.0, 0.0), scale=None, door_to=None):
    group = [
        sub("FRMR", struct.pack("<I", number)),
        sub("NAME", zstring(obj)),
    ]
    if scale is not None:
        group.append(sub("XSCL", struct.pack("<f", scale)))
    if door_to is not None:
        name, dest_pos, dest_yaw = door_to
        group.append(sub("DODT", struct.pack("<6f", *dest_pos, 0.0, 0.0, dest_yaw)))
        if name is not None:  # None: to the exterior the destination is in
            group.append(sub("DNAM", zstring(name)))
    group.append(sub("DATA", struct.pack("<6f", *pos, *rot)))
    return group


def interior_with_light(name, ambient, sunlight, *refs):
    subs = [
        sub("NAME", zstring(name)),
        sub("DATA", struct.pack("<Iii", 1, 0, 0)),
        sub("AMBI", struct.pack("<IIIf", ambient, sunlight, 0x00102030, 0.5)),
    ]
    for r in refs:
        subs.extend(r)
    return Record("CELL", 0, subs)


class RotationTest(unittest.TestCase):
    def test_z_turns_clockwise_seen_from_above(self):
        # OpenMW turns objects about -Z: a quarter turn takes +X to -Y.
        r = cells.rotation_matrix((0.0, 0.0, math.pi / 2), actor=False)
        x_axis = [r[i][0] for i in range(3)]
        for got, want in zip(x_axis, (0.0, -1.0, 0.0)):
            self.assertAlmostEqual(got, want)

    def test_order_z_then_y_then_x(self):
        rot = (0.3, -0.7, 1.1)
        r = cells.rotation_matrix(rot, actor=False)
        # Apply the three turns one by one to a vector, Z first.
        v = [1.0, 2.0, 3.0]
        for axis, angle in ((2, rot[2]), (1, rot[1]), (0, rot[0])):
            a = -angle
            c, s = math.cos(a), math.sin(a)
            i, j = [(1, 2), (2, 0), (0, 1)][axis]
            v[i], v[j] = c * v[i] - s * v[j], s * v[i] + c * v[j]
        got = [sum(r[i][k] * [1.0, 2.0, 3.0][k] for k in range(3)) for i in range(3)]
        for a, b in zip(got, v):
            self.assertAlmostEqual(a, b)

    def test_actors_only_turn_about_z(self):
        self.assertEqual(
            cells.rotation_matrix((0.5, 0.5, 0.0), actor=True),
            cells.rotation_matrix((0.0, 0.0, 0.0), actor=False),
        )

    def test_place_scales_and_moves_the_sphere(self):
        p = cells.place((10.0, 20.0, 30.0), (0.0, 0.0, 0.0), 2.0, False, (1.0, 0.0, 0.0), 5.0)
        self.assertEqual(p.center, (12.0, 20.0, 30.0))
        self.assertEqual(p.radius, 10.0)
        self.assertEqual(p.matrix[0], [2.0, 0.0, 0.0, 10.0])


class BrightnessTest(unittest.TestCase):
    def test_dark_ambient_brightened(self):
        self.assertEqual(cells._brighten((0, 0, 0, 255)), (20, 20, 20, 255))
        r, g, b, _ = cells._brighten((10, 0, 0, 255))
        self.assertGreater(r, 10)
        self.assertEqual((g, b), (0, 0))

    def test_bright_enough_kept(self):
        self.assertEqual(cells._brighten((80, 80, 80, 255)), (80, 80, 80, 255))


def light(name, radius, color, flags=0, model=None):
    extra = [sub("LHDT", struct.pack("<fiii4Bi", 1.0, 10, 100, radius, *color, flags))]
    if model:
        extra.append(sub("MODL", zstring(model)))
    return named("LIGH", name, *extra)


class LightTest(unittest.TestCase):
    def test_attenuation_from_ini_defaults(self):
        from ini_keys import DEFAULTS

        # Morrowind.ini's defaults: linear only, 3 / radius.
        self.assertEqual(cells.light_attenuation(DEFAULTS, 100.0, False), (0.0, 0.03, 0.0))
        # The smallest radius is 16.
        self.assertEqual(cells.light_attenuation(DEFAULTS, 4.0, False), (0.0, 3.0 / 16, 0.0))

    def test_quadratic_outside_only(self):
        values = {
            "LightAttenuation_UseQuadratic": 1,
            "LightAttenuation_QuadraticMethod": 2,
            "LightAttenuation_QuadraticValue": 16.0,
            "LightAttenuation_QuadraticRadiusMult": 1.0,
            "LightAttenuation_OutQuadInLin": 1,
        }
        self.assertEqual(cells.light_attenuation(values, 100.0, True), (0.0, 0.0, 16.0 / 10000))
        self.assertEqual(cells.light_attenuation(values, 100.0, False), (1.0, 0.0, 0.0))

    def build(self, records, skinned=None):
        from esm import ContentFile
        from loadorder import merge

        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "Morrowind.esm"
            write_content_file(path, Header(), records)
            world = merge([ContentFile.load(path)])
        bounds = {"meshes/o/barrel.gmd": ((0.0, 0.0, 0.0), 10.0)}
        for model in skinned or ():
            bounds[model] = ((0.0, 0.0, 0.0), 10.0)
        attach = {"meshes/l/lamp.gmd": (0.0, 0.0, 50.0)}
        return {
            c.label: c for c in cells.build_cells(world, bounds, attach, skinned=set(skinned or ()))
        }

    def test_actors_with_skinned_models_wait(self):
        # drawn, they'd stand frozen in their bind pose; a skinned banner is
        # placed, and so is an actor whose model isn't skinned
        records = [
            named("STAT", "banner", sub("MODL", zstring("f\\banner.nif"))),
            named("CREA", "rat", sub("MODL", zstring("r\\rat.nif"))),
            named("CREA", "sphere", sub("MODL", zstring("o\\barrel.nif"))),
            interior_with_light(
                "Room", 0, 0, placed(1, "banner"), placed(2, "rat"), placed(3, "sphere")
            ),
        ]
        room = self.build(records, skinned={"meshes/f/banner.gmd", "meshes/r/rat.gmd"})["Room"]
        self.assertEqual(sorted(room.models), ["meshes/f/banner.gmd", "meshes/o/barrel.gmd"])

    def test_interiors_that_behave_like_exteriors(self):
        square = interior_with_light("Square", 0, 0, placed(1, "barrel"))
        square.subrecords[1] = sub("DATA", struct.pack("<Iii", 0x81, 0, 0))  # Mournhold's
        records = [
            named("STAT", "barrel", sub("MODL", zstring("o\\barrel.nif"))),
            square,
            interior_with_light("Room", 0, 0, placed(1, "barrel")),
        ]
        from esm import ContentFile
        from loadorder import merge

        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "Morrowind.esm"
            write_content_file(path, Header(), records)
            world = merge([ContentFile.load(path)])
        headers = {c.header.string("NAME"): c.header for c in world.cells.values()}
        self.assertTrue(cells.quasi_exterior(headers["Square"]))
        self.assertFalse(cells.quasi_exterior(headers["Room"]))
        # the canvas's choice sees the same: Square isn't an ordinary interior
        by_model = cells.placements_by_model(world)
        ordinary = {label: plain for label, plain, _ref, _pos in by_model["meshes/o/barrel.gmd"]}
        self.assertEqual(ordinary, {"Square": False, "Room": True})

    def test_lights_placed_and_assigned(self):
        records = [
            named("STAT", "barrel", sub("MODL", zstring("o\\barrel.nif"))),
            light("candle", 100, (255, 200, 100, 0)),
            light("lamp", 300, (100, 100, 255, 0), model="l\\lamp.nif"),
            light("dark", 300, (255, 255, 255, 0), flags=cells.LIGHT_NEGATIVE),
            light("unlit", 300, (255, 255, 255, 0), flags=cells.LIGHT_OFF_BY_DEFAULT),
            interior_with_light(
                "Room",
                0,
                0,
                placed(1, "barrel", (0.0, 0.0, 0.0)),
                placed(2, "candle", (50.0, 0.0, 0.0)),
                placed(3, "lamp", (0.0, 100.0, 0.0), rot=(0.0, 0.0, 1.0)),
                placed(4, "dark", (0.0, 0.0, 0.0)),
                placed(5, "unlit", (0.0, 0.0, 0.0)),
                placed(6, "barrel", (5000.0, 0.0, 0.0)),  # out of reach
            ),
        ]
        room = self.build(records)["Room"]
        self.assertEqual(len(room.lights), 2)  # negative and off-by-default left out
        candle, lamp = room.lights
        self.assertEqual(candle.position, (50.0, 0.0, 0.0))
        self.assertEqual(lamp.position, (0.0, 100.0, 50.0))  # at its AttachLight node
        self.assertAlmostEqual(candle.reach, 100 * cells.LIGHT_RADIUS_MULT)
        self.assertNotEqual(candle.slot, lamp.slot)  # they share the near barrel
        near, far = room.models["meshes/o/barrel.gmd"]
        self.assertEqual(sorted(i for i in near.slots if i != cells.NO_LIGHT), [0, 1])
        self.assertEqual(near.slots[candle.slot], 0)
        self.assertEqual(near.slots[7], cells.NO_LIGHT)  # slot 7 is the sun's
        self.assertEqual(far.slots, (cells.NO_LIGHT,) * 8)

        gcl = cells.read_gcl(room.data)
        self.assertEqual(len(gcl["lights"]), 2)
        self.assertEqual(gcl["lights"][1][:3], (0.0, 100.0, 50.0))

    def test_hidden_markers_left_out(self):
        records = [
            named("STAT", "barrel", sub("MODL", zstring("o\\barrel.nif"))),
            named("STAT", "PrisonMarker", sub("MODL", zstring("o\\barrel.nif"))),
            interior_with_light(
                "Room", 0, 0, placed(1, "barrel", (0.0, 0.0, 0.0)), placed(2, "PrisonMarker")
            ),
        ]
        room = self.build(records)["Room"]
        self.assertEqual(len(room.models["meshes/o/barrel.gmd"]), 1)  # as OpenMW: not placed

    def test_items_have_no_collision(self):
        records = [
            named("STAT", "barrel", sub("MODL", zstring("o\\barrel.nif"))),
            named("MISC", "bowl", sub("MODL", zstring("o\\barrel.nif"))),
            named("LIGH", "lamp", sub("MODL", zstring("o\\barrel.nif"))),
            interior_with_light(
                "Room",
                0,
                0,
                placed(1, "barrel"),
                placed(2, "bowl"),
                placed(3, "lamp"),
            ),
        ]
        gcl = cells.read_gcl(self.build(records)["Room"].data)
        flags = {number: f for number, _file, f in gcl["ids"]}
        self.assertEqual(flags[1], 0)
        self.assertEqual(flags[2], cells.REF_ID_NO_COLLISION)  # as OpenMW: items don't collide
        self.assertEqual(flags[3], 0)  # lights do

    def test_door_destinations(self):
        records = [
            named(
                "DOOR",
                "trapdoor",
                sub("MODL", zstring("o\\barrel.nif")),
                sub("FNAM", zstring("Trapdoor")),
            ),
            named("REGN", "Bitter Coast Region", sub("FNAM", zstring("Bitter Coast Region"))),
            interior_with_light(
                "Room",
                0,
                0,
                placed(1, "trapdoor", door_to=(None, (-16000.0, -70000.0, 5.0), 1.0)),
                placed(2, "trapdoor", door_to=("Room", (0.0, 0.0, 0.0), 0.0))
                + [sub("FLTV", struct.pack("<i", 30))],
                placed(3, "trapdoor", door_to=("Room", (0.0, 0.0, 0.0), 0.0))
                + [sub("KNAM", zstring("key_room"))],
                placed(4, "trapdoor", (50.0, 0.0, 0.0)),  # leads nowhere: swings
                placed(5, "trapdoor", (90.0, 0.0, 0.0)) + [sub("TNAM", zstring("trap_fire00"))],
                placed(6, "trapdoor", door_to=("Room", (0.0, 0.0, 0.0), 0.0))
                + [sub("TNAM", zstring(""))],  # no spell: no trap
            ),
            exterior(-2, -9),
        ]
        outside = next(r for r in records if r.type == "CELL" and r.first("NAME").data == b"\0")
        outside.subrecords.insert(2, sub("RGNN", zstring("Bitter Coast Region")))
        gcl = cells.read_gcl(self.build(records)["Room"].data)
        out, locked, keyed, swings, trapped, untrapped = gcl["doors"]
        self.assertEqual(out["flags"], cells.DOOR_EXTERIOR)
        self.assertEqual(out["interior"], "")
        self.assertEqual(out["name"], "Trapdoor")
        self.assertEqual(out["label"], "Bitter Coast Region")  # no name: the region's
        self.assertEqual((locked["flags"], locked["lock"]), (cells.DOOR_LOCKED, 30))
        self.assertEqual((keyed["flags"], keyed["lock"]), (cells.DOOR_LOCKED, 0xFFFF))
        self.assertEqual(swings["flags"], cells.DOOR_SWINGS)
        self.assertEqual((swings["name"], swings["label"]), ("Trapdoor", ""))
        self.assertEqual(trapped["flags"], cells.DOOR_SWINGS | cells.DOOR_TRAPPED)
        self.assertEqual(untrapped["flags"], 0)

    def test_too_many_lights_keep_the_strongest(self):
        records = [named("STAT", "barrel", sub("MODL", zstring("o\\barrel.nif")))]
        refs = [placed(1, "barrel", (0.0, 0.0, 0.0))]
        for i in range(10):
            records.append(light(f"l{i}", 200, (25 * (i + 1), 0, 0, 0)))
            refs.append(placed(10 + i, f"l{i}", (float(i), 0.0, 0.0)))
        records.append(interior_with_light("Room", 0, 0, *refs))
        room = self.build(records)["Room"]
        (barrel,) = room.models["meshes/o/barrel.gmd"]
        kept = sorted(i for i in barrel.slots if i != cells.NO_LIGHT)
        self.assertEqual(kept, [3, 4, 5, 6, 7, 8, 9])  # the 7 brightest


class InteriorPositionTest(unittest.TestCase):
    """OpenMW's World::findInteriorPosition."""

    def world(self, *records):
        return merge([ContentFile(Path("Morrowind.esm"), Header(), list(records))])

    def test_door_back_in_from_where_its_doors_lead(self):
        world = self.world(
            named("DOOR", "b_door"),
            named("DOOR", "a_door"),
            named("DOOR", "in_door"),
            named("DOOR", "hall_door"),
            interior_with_light(
                "Office",
                0,
                0,
                # Sorted by ID, a_door comes first: the hall is looked in, not outside.
                placed(1, "b_door", door_to=(None, (-16000.0, -70000.0, 0.0), 0.0)),
                placed(2, "a_door", door_to=("Hall", (5.0, 5.0, 5.0), 0.0)),
            ),
            interior_with_light(
                "Hall", 0, 0, placed(3, "hall_door", door_to=("Office", (7.0, 8.0, 9.0), 1.5))
            ),
            exterior(-2, -9, placed(4, "in_door", door_to=("Office", (1.0, 2.0, 3.0), 0.5))),
        )
        kinds = cells.object_kinds(world)
        pos, yaw, how = cells.interior_position(world, "office", kinds)
        self.assertEqual((pos, yaw), ((7.0, 8.0, 9.0), 1.5))
        self.assertIn("hall_door in hall", how)

    def test_hidden_markers_are_not_doors(self):
        world = self.world(
            named("DOOR", "prisonmarker"),
            named("DOOR", "a_door"),
            named("DOOR", "in_door"),
            interior_with_light(
                "Office",
                0,
                0,
                placed(1, "a_door", door_to=(None, (-16000.0, -70000.0, 0.0), 0.0)),
            ),
            exterior(
                -2,
                -9,
                placed(2, "prisonmarker", door_to=("Office", (9.0, 9.0, 9.0), 0.0)),
                placed(3, "in_door", door_to=("Office", (1.0, 2.0, 3.0), 0.5)),
            ),
        )
        pos, _yaw, how = cells.interior_position(world, "office", cells.object_kinds(world))
        self.assertEqual(pos, (1.0, 2.0, 3.0))  # the real door, not the marker before it
        self.assertIn("in_door", how)

    def test_other_records_with_a_doors_id(self):
        world = self.world(
            named("DOOR", "office_door"),
            named("SPEL", "office_door"),  # a spell with the door's ID, after it
            named("DOOR", "in_door"),
            interior_with_light(
                "Office",
                0,
                0,
                placed(1, "office_door", door_to=(None, (-16000.0, -70000.0, 0.0), 0.0)),
            ),
            exterior(-2, -9, placed(2, "in_door", door_to=("Office", (1.0, 2.0, 3.0), 0.5))),
        )
        kinds = cells.object_kinds(world)
        self.assertEqual(kinds["office_door"], "DOOR")
        pos, _yaw, _how = cells.interior_position(world, "office", kinds)
        self.assertEqual(pos, (1.0, 2.0, 3.0))

    def test_first_static_without_doors(self):
        world = self.world(
            named("STAT", "wall", sub("MODL", zstring("w.nif"))),
            interior_with_light(
                "Cave", 0, 0, placed(1, "wall", (10.0, 20.0, 30.0), rot=(0.0, 0.0, 2.0))
            ),
        )
        pos, yaw, how = cells.interior_position(world, "Cave", cells.object_kinds(world))
        self.assertEqual((pos, yaw), ((10.0, 20.0, 30.0), 2.0))
        self.assertIn("first static", how)

    def test_nothing(self):
        world = self.world(interior_with_light("Void", 0, 0))
        self.assertIsNone(cells.interior_position(world, "Void", cells.object_kinds(world)))


class PackCellsTest(unittest.TestCase):
    def setUp(self):
        self._tmp = tempfile.TemporaryDirectory()
        tmp = Path(self._tmp.name)
        self.data = tmp / "Data Files"
        (self.data / "meshes" / "o").mkdir(parents=True)
        (self.data / "textures").mkdir()
        (self.data / "meshes" / "o" / "barrel.nif").write_bytes(barrel())
        pixels = bytes([0, 0, 255, 255]) * 64
        (self.data / "textures" / "tx_barrel_01.dds").write_bytes(dds(8, 8, None, [pixels]))
        records = [
            named(
                "CONT",
                "barrel_01",
                sub("MODL", zstring("o\\Barrel.nif")),
                sub("SCRI", zstring("BarrelScript")),
            ),
            named(  # not in the pack
                "CREA", "Rat", sub("MODL", zstring("r\\rat.nif")), sub("SCRI", zstring("RatScript"))
            ),
            named("NPC_", "guard", sub("SCRI", zstring("GuardScript"))),  # no model
            named("SSCR", "StartMe", sub("DATA", zstring("1"))),
            named("DOOR", "door", sub("MODL", zstring("o\\Barrel.nif"))),
            named("DOOR", "shop_exit"),  # no model: not drawn, but it leads out
            named("LEVC", "random_rat"),  # no model
            interior_with_light(
                "Seyda Neen, Shop",
                0x00000000,
                0x00FF8040,
                placed(1, "barrel_01", (100.0, 0.0, 0.0), scale=2.0),
                placed(2, "barrel_01", (200.0, 0.0, 0.0), rot=(0.0, 0.0, math.pi)),
                placed(3, "rat"),
                placed(4, "random_rat"),
                placed(6, "shop_exit", door_to=(None, (-16000.0, -70000.0, 0.0), 0.0)),
            ),
            exterior(
                -2,
                -9,
                placed(5, "door", door_to=("Seyda Neen, Shop", (1.0, 2.0, 3.0), 0.5)),
            ),
            exterior(5, 5),
            exterior(6, 6, placed(7, "guard", (49200.0, 49300.0, 10.0))),
            exterior(7, 7, [sub("RGNN", zstring("Hirstaang Forest Region"))]),  # land or sea only
            named("REGN", "Hirstaang Forest Region", sub("WEAT", bytes([20] * 8 + [15, 5]))),
        ]
        outside = next(r for r in records if r.type == "CELL" and r.first("NAME").data == b"\0")
        outside.subrecords.insert(2, sub("RGNN", zstring("Hirstaang Forest Region")))
        write_content_file(self.data / "Morrowind.esm", Header(), records)
        self.pack = tmp / "guar.pak"
        self.out = io.StringIO()
        with contextlib.redirect_stdout(self.out), contextlib.redirect_stderr(io.StringIO()):
            status = guarconv.main(
                ["pack", "build", "--data", str(self.data), "--out", str(self.pack)]
            )
        self.assertEqual(status, 0)
        self.reader = PackReader(self.pack)

    def tearDown(self):
        self._tmp.cleanup()

    def test_interior(self):
        gcl = cells.read_gcl(self.reader.read("cells/int/seyda neen, shop.gcl"))
        self.assertEqual(gcl["version"], 9)
        self.assertEqual(gcl["display_name"], "Seyda Neen, Shop")
        self.assertEqual(
            gcl["flags"],
            cells.GCL_FLAG_INTERIOR | cells.GCL_FLAG_HAS_ENTRANCE | cells.GCL_FLAG_HAS_LIGHTING,
        )
        self.assertEqual(gcl["models"], [("meshes/o/barrel.gmd", 0, 2)])
        first, second = gcl["refs"]
        self.assertAlmostEqual(first[0], 2.0)  # scaled
        self.assertEqual(first[3], 100.0)  # x translation
        self.assertAlmostEqual(second[0], -1.0)  # half a turn
        self.assertEqual(gcl["start"], (1.0, 2.0, 3.0))  # where the door leads
        self.assertAlmostEqual(gcl["yaw"], 0.5)
        self.assertEqual(gcl["ambient"], (20, 20, 20, 255))  # black, brightened as OpenMW does
        self.assertEqual(gcl["sunlight"], (0x40, 0x80, 0xFF, 255))
        self.assertAlmostEqual(gcl["fog_density"], 0.5)

    def test_data_start(self):
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            status = guarconv.main(["data", "start", "shop", "--data", str(self.data)])
        self.assertEqual(status, 0)
        text = out.getvalue()
        self.assertIn("Seyda Neen, Shop: starts at 1 2 3, facing 0.50: door door in -2,-9", text)
        self.assertIn("shop_exit -> exterior -2,-9", text)
        self.assertIn("door in", text)

    def test_exterior_and_empty_cells(self):
        gcl = cells.read_gcl(self.reader.read("cells/ext/-2,-9.gcl"))
        self.assertEqual(
            gcl["flags"], cells.GCL_FLAG_SNOWY | cells.GCL_FLAG_WATER
        )  # in a snowy region
        self.assertEqual(len(gcl["refs"]), 1)
        # its name for GetPCCell: no name of its own, so its region's (here
        # the region's ID: it has no FNAM)
        self.assertEqual(gcl["display_name"], "Hirstaang Forest Region")
        # no name and no region: sDefaultCellname, Morrowind.esm's if the
        # load order hasn't one
        guard = cells.read_gcl(self.reader.read("cells/ext/6,6.gcl"))
        self.assertEqual(guard["display_name"], "Wilderness")
        self.assertIsNone(self.reader.find("cells/ext/5,5.gcl"))  # nothing to draw
        # the cells without a file: their names in pack/extnames.txt, the
        # default first (5,5, in no region, takes it; 7,7 is in one)
        self.assertEqual(
            self.reader.read(cells.EXTERIOR_NAMES_NAME),
            b"default\tWilderness\n7\t7\tHirstaang Forest Region\n",
        )

    def test_scripted_objects(self):
        gcl = cells.read_gcl(self.reader.read("cells/int/seyda neen, shop.gcl"))
        # OpenMW's order: containers before creatures, whatever the file's
        got = [(s["object"], s["script"], s["ref"], s["ref_id"]) for s in gcl["scripted"]]
        self.assertEqual(
            got,
            [
                ("barrel_01", "BarrelScript", 0, (1, 0)),
                ("barrel_01", "BarrelScript", 1, (2, 0)),
                ("Rat", "RatScript", cells.NO_REF, (3, 0)),  # not drawn, but scripted
            ],
        )
        self.assertEqual(gcl["scripted"][2]["flags"], cells.REF_ID_ACTOR)
        # each one's XSCL, for GetScale
        self.assertEqual([x["scale"] for x in gcl["scripted"]], [2.0, 1.0, 1.0])
        # A cell with nothing to draw but a scripted object is written.
        guard = cells.read_gcl(self.reader.read("cells/ext/6,6.gcl"))
        self.assertEqual(guard["refs"], [])
        (s,) = guard["scripted"]
        self.assertEqual(
            (s["object"], s["script"], s["pos"]), ("guard", "GuardScript", (49200.0, 49300.0, 10.0))
        )

    def test_names(self):
        gcl = cells.read_gcl(self.reader.read("cells/int/seyda neen, shop.gcl"))
        self.assertEqual([n for _h, n in gcl["names"]], ["barrel_01", "barrel_01"])
        # the engine's hash (scriptlocals_hash): FNV-1a, ASCII lowercased
        self.assertEqual(gcl["names"][0][0], cells.name_hash("BARREL_01"))
        self.assertEqual(cells.name_hash(""), 2166136261)
        self.assertEqual(cells.name_hash("a"), 0xE40C292C)

    def test_start_scripts(self):
        self.assertEqual(self.reader.read("pack/startscripts.txt"), b"main\nStartMe\n")
        # none of them compiled here: nothing they start
        self.assertEqual(self.reader.read("pack/startedscripts.txt"), b"")

    def test_doors(self):
        outside = cells.read_gcl(self.reader.read("cells/ext/-2,-9.gcl"))
        self.assertEqual(len(outside["doors"]), 1)
        door = outside["doors"][0]
        self.assertEqual(door["ref"], 0)
        self.assertEqual(door["position"], (1.0, 2.0, 3.0))
        self.assertAlmostEqual(door["rotation"][2], 0.5)
        self.assertEqual(door["flags"], 0)  # to an interior, not locked
        self.assertEqual(door["interior"], "Seyda Neen, Shop")
        self.assertEqual(door["label"], "Seyda Neen, Shop")
        shop = cells.read_gcl(self.reader.read("cells/int/seyda neen, shop.gcl"))
        self.assertEqual(shop["doors"], [])  # its way out has no model: not placed

    def test_cells_list(self):
        text = self.reader.read(cells.CELLS_LIST_NAME).decode("latin-1")
        self.assertEqual(
            text,
            "ext\tcells/ext/-2,-9.gcl\t-2,-9\n"
            "ext\tcells/ext/6,6.gcl\t6,6\n"  # only a scripted guard, not drawn
            "int\tcells/int/seyda neen, shop.gcl\tSeyda Neen, Shop\n",
        )
        self.assertRegex(
            self.out.getvalue(),
            r"cells: 1 interiors and 2 exteriors, 3 placed objects and 0 lights, in \d+ s; 1 more",
        )
        self.assertIn("snowy: 1 exteriors in regions with snow or blizzards", self.out.getvalue())
        self.assertRegex(self.out.getvalue(), r"collision: 1 models, \d+ triangles")

    def test_snowy_regions(self):
        records = [
            named("REGN", "Bitter Coast Region", sub("WEAT", bytes([60, 20, 10, 10, 0, 0, 0, 0]))),
            named("REGN", "Ascadian Isles Region", sub("WEAT", bytes([60] + [5] * 7 + [0, 0]))),
            named("REGN", "Moesring Mountains Region", sub("WEAT", bytes([0] * 9 + [40]))),
        ]
        world = merge([ContentFile(Path("Bloodmoon.esm"), Header(), records)])
        self.assertEqual(cells.snowy_regions(world), {"moesring mountains region"})

    def test_refs_32_byte_aligned(self):
        data = self.reader.read("cells/int/seyda neen, shop.gcl")
        refs_offset = cells.GCL_HEADER.unpack_from(data)[6]
        self.assertEqual(refs_offset % 32, 0)
        lights_offset = cells.GCL_HEADER.unpack_from(data)[31]
        self.assertEqual(lights_offset, refs_offset + 2 * cells.GCL_REF.size)
        # the identities, then (4-byte aligned) the scripted objects
        scripts_offset = cells.GCL_HEADER.unpack_from(data)[34]
        self.assertEqual(scripts_offset, lights_offset + 2 * cells.GCL_REF_ID.size)
        self.assertEqual(scripts_offset % 4, 0)
        # then (4-byte aligned) every placed object's name
        names_offset = cells.GCL_HEADER.unpack_from(data)[35]
        self.assertGreater(names_offset, scripts_offset)
        self.assertEqual(names_offset % 4, 0)

    def test_stable_ids(self):
        gcl = cells.read_gcl(self.reader.read("cells/int/seyda neen, shop.gcl"))
        # The barrels are references 1 and 2 of Morrowind.esm, the first content file.
        self.assertEqual(sorted(gcl["ids"]), [(1, 0, 0), (2, 0, 0)])
        first, second = gcl["refs"]
        by_number = dict(zip((i[0] for i in gcl["ids"]), (first, second)))
        self.assertEqual(by_number[1][3], 100.0)  # number 1 is the barrel at x 100
        self.assertEqual(by_number[2][3], 200.0)
        door = cells.read_gcl(self.reader.read("cells/ext/-2,-9.gcl"))
        self.assertEqual(door["ids"], [(5, 0, 0)])


if __name__ == "__main__":
    unittest.main()

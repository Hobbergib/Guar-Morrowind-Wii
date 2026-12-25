"""solids.py: the tree of a cell's solid objects finds everything near a box,
wherever and however turned the objects are."""

import random
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))

import cells  # noqa: E402
import solids  # noqa: E402
from collision import CollisionMesh, collision_section  # noqa: E402
from esm import ContentFile, Header, write_content_file, zstring  # noqa: E402
from loadorder import merge  # noqa: E402
from mesh import GMD_HEADER  # noqa: E402
from test_cells import interior_with_light, placed  # noqa: E402
from test_loadorder import named, sub  # noqa: E402


def overlap(lo, hi, other_lo, other_hi) -> bool:
    return all(lo[k] <= other_hi[k] and hi[k] >= other_lo[k] for k in range(3))


def down(tree: dict, lo, hi) -> tuple[set, int]:
    """The objects in the leaves a box meets, and the nodes looked at."""
    found, looked = set(), 0
    stack = [0]
    while stack:
        i = stack.pop()
        looked += 1
        n = tree["nodes"][i]
        box = [tree["center"][k % 3] + tree["scale"] * n[k] for k in range(6)]
        if not overlap(lo, hi, box[:3], box[3:]):
            continue
        if n[7]:
            found.update(ref for ref, _model in tree["things"][n[6] : n[6] + n[7]])
        else:
            stack += [n[6], i + 1]
    return found, looked


class SolidsTest(unittest.TestCase):
    def test_finds_all_that_a_box_meets(self):
        rng = random.Random(1)
        for count in (1, 2, 3, 57, 800):
            objects = []
            for ref in range(count):
                at = [rng.uniform(-200000, -190000), rng.uniform(150000, 158000), rng.gauss(0, 500)]
                turn = cells.rotation_matrix([rng.uniform(-7, 7) for _ in range(3)], False)
                size = rng.choice((0.5, 1.0, 1.3, 4.0))
                matrix = [[turn[i][j] * size for j in range(3)] + [at[i]] for i in range(3)]
                box = ([rng.uniform(-9, 9)] * 3, [rng.uniform(1, 300) for _ in range(3)])
                objects.append(solids.Solid(ref * 3, ref % 7, *solids.placed_box(matrix, box)))
            data = bytes(64) + solids.pack_tree(objects, 64)
            tree = solids.unpack_tree(data, 64)
            self.assertEqual(sorted(tree["things"]), sorted((o.ref, o.model) for o in objects))
            looked = met = 0
            for _ in range(60):
                middle = rng.choice(objects)
                at = [middle.lo[k] + rng.uniform(-300, 300) for k in range(3)]
                lo, hi = [a - 100 for a in at], [a + 100 for a in at]
                want = {o.ref for o in objects if overlap(lo, hi, o.lo, o.hi)}
                found, nodes = down(tree, lo, hi)
                self.assertLessEqual(want, found)
                looked += nodes
                met += len(want)
            if count == 800:  # a few of them, not all
                self.assertLess(looked / 60, 120)

    def test_boxes_of_placed_models(self):
        # turned a quarter and doubled: 10 wide and 40 deep becomes 80 by 20
        matrix = [[0.0, 2.0, 0.0, 100.0], [-2.0, 0.0, 0.0, 0.0], [0.0, 0.0, 2.0, 5.0]]
        lo, hi = solids.placed_box(matrix, ((0.0, 0.0, 10.0), (5.0, 20.0, 10.0)))
        self.assertEqual((lo, hi), ((60.0, -10.0, 5.0), (140.0, 10.0, 45.0)))
        self.assertEqual(solids.sphere_box((1.0, 2.0, 3.0), 2.0), ((-1, 0, 1), (3, 4, 5)))

    def test_nothing_solid(self):
        self.assertEqual(solids.pack_tree([], 0), b"")

    def test_box_of_a_models_collision(self):
        mesh = CollisionMesh()
        mesh.vertices = [(-10.0, 0.0, 0.0), (30.0, 0.0, 0.0), (0.0, 50.0, 8.0)]
        mesh.triangles = [(0, 1, 2)]
        mesh.shapes = [0]
        section = collision_section(mesh)
        fields = list(GMD_HEADER.unpack(bytes(GMD_HEADER.size)))
        fields[0], fields[18], fields[19] = b"GMDL", GMD_HEADER.size, len(section)
        gmd = GMD_HEADER.pack(*fields) + section
        middle, half = solids.model_box(gmd)
        for k, (lo, hi) in enumerate(((-10, 30), (0, 50), (0, 8))):
            self.assertAlmostEqual(middle[k] - half[k], lo, delta=0.01)
            self.assertAlmostEqual(middle[k] + half[k], hi, delta=0.01)
        fields[18] = fields[19] = 0
        self.assertIsNone(solids.model_box(GMD_HEADER.pack(*fields)))

    def test_what_a_cell_has_in_its_tree(self):
        def model(stem):
            return sub("MODL", zstring(f"{stem}.nif"))

        records = [
            named("STAT", "rock", model("rock")),
            named("STAT", "sign", model("sign")),  # no collision
            named("MISC", "cup", model("cup")),  # has triangles, but it's an item
            named("CREA", "rat", model("rat")),
            named("DOOR", "gate", model("gate")),
            named("DOOR", "hole", model("sign")),  # nothing to bump into, but faced
            interior_with_light(
                "Room",
                0,
                0,
                placed(1, "sign", (0.0, 0.0, 0.0)),
                placed(2, "rock", (100.0, 0.0, 0.0), scale=2.0),
                placed(3, "cup", (200.0, 0.0, 0.0)),
                placed(4, "rat", (300.0, 0.0, 0.0)),
                placed(5, "gate", (400.0, 0.0, 0.0)),
                placed(6, "hole", (500.0, 0.0, 0.0)),
            ),
        ]
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "Morrowind.esm"
            write_content_file(path, Header(), records)
            world = merge([ContentFile.load(path)])
        stems = ("rock", "sign", "cup", "rat", "gate")
        bounds = {f"meshes/{s}.gmd": ((0.0, 0.0, 0.0), 40.0) for s in stems}
        box = ((0.0, 0.0, 10.0), (5.0, 5.0, 10.0))
        has = {f"meshes/{s}.gmd": box for s in ("rock", "cup", "rat", "gate")}
        [room] = cells.build_cells(world, bounds, solids=has)
        g = cells.read_gcl(room.data)
        models = [name for name, _first, _count in g["models"]]
        found = {}
        for lo, hi, things in g["solids"]["leaves"]:
            for ref, m in things:
                name, first, count = g["models"][m]
                self.assertTrue(first <= ref < first + count)
                found[g["names"][ref][1]] = (models[m], lo, hi)
        self.assertEqual(set(found), {"rock", "gate", "hole"})
        self.assertEqual(found["rock"][0], "meshes/rock.gmd")
        leaves = {o: (lo, hi) for o, (_m, lo, hi) in found.items()}
        for obj, lo, hi in (
            ("rock", (90, -10, 0), (110, 10, 40)),  # twice its size
            ("gate", (395, -5, 0), (405, 5, 20)),
            ("hole", (460, -40, -40), (540, 40, 40)),  # its sphere
        ):
            for k in range(3):
                self.assertLessEqual(leaves[obj][0][k], lo[k])
                self.assertGreaterEqual(leaves[obj][1][k], hi[k])
        self.assertLess(leaves["rock"][1][2], 41)
        # and one with nothing solid has none
        [empty] = cells.build_cells(world, bounds, solids={})
        refs = [ref for _lo, _hi, t in cells.read_gcl(empty.data)["solids"]["leaves"] for ref in t]
        self.assertEqual(len(refs), 2)  # its doors


if __name__ == "__main__":
    unittest.main()

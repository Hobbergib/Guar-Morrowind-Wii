"""Tests for the content file reader, load order merging, and the VFS.

The content files here are built by hand, so like test_bsa.py they mostly
prove the pieces agree with each other. The record layouts follow the
community documentation; check merges against real plugins too (see the
README).
"""

import contextlib
import io
import struct
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

import guarconv  # noqa: E402
from bsa import write_bsa  # noqa: E402
from esm import (  # noqa: E402
    FLAG_DELETED,
    ContentFile,
    EsmError,
    Header,
    Record,
    Subrecord,
    write_content_file,
    zstring,
)
from loadorder import LoadOrderError, flatten, merge, split_cell  # noqa: E402
from vfs import Vfs  # noqa: E402

# ---- record builders -------------------------------------------------------


def sub(tag, data):
    return Subrecord(tag, data)


def named(rtype, name, *extra, flags=0):
    return Record(rtype, flags, [sub("NAME", zstring(name)), *extra])


def weapon(name, damage):
    return named("WEAP", name, sub("WPDT", struct.pack("<i", damage)))


def interior(name, *refs, deleted=False):
    subs = [sub("NAME", zstring(name)), sub("DATA", struct.pack("<Iii", 1, 0, 0))]
    if deleted:
        subs.append(sub("DELE", struct.pack("<I", 0)))
    for r in refs:
        subs.extend(r)
    return Record("CELL", 0, subs)


def exterior(x, y, *refs):
    subs = [sub("NAME", zstring("")), sub("DATA", struct.pack("<Iii", 0, x, y))]
    for r in refs:
        subs.extend(r)
    return Record("CELL", 0, subs)


def ref(number, obj, master=0, deleted=False, pos=0.0):
    group = [
        sub("FRMR", struct.pack("<I", (master << 24) | number)),
        sub("NAME", zstring(obj)),
        sub("DATA", struct.pack("<6f", pos, 0, 0, 0, 0, 0)),
    ]
    if deleted:
        group.append(sub("DELE", struct.pack("<I", 0)))
    return group


def dial(name, deleted=False):
    extra = [sub("DATA", b"\0")]
    if deleted:
        extra.append(sub("DELE", struct.pack("<I", 0)))
    return named("DIAL", name, *extra)


def info(info_id, prev="", nxt="", text="", deleted=False):
    subs = [
        sub("INAM", zstring(info_id)),
        sub("PNAM", zstring(prev)),
        sub("NNAM", zstring(nxt)),
        sub("NAME", text.encode("cp1252")),
    ]
    if deleted:
        subs.append(sub("DELE", struct.pack("<I", 0)))
    return Record("INFO", 0, subs)


def info_ids(world, topic):
    return [i.id for i in world.dialogues[topic].infos]


class TempFiles(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.dir = Path(self.tmp.name)

    def tearDown(self):
        self.tmp.cleanup()

    def content(self, name, records, masters=()):
        path = self.dir / name
        header = Header(author="test", description=name, masters=[(m, 0) for m in masters])
        write_content_file(path, header, records)
        return ContentFile.load(path)


# ---- tests ------------------------------------------------------------------


class ContentFileTests(TempFiles):
    def test_round_trip(self):
        cf = self.content(
            "A.esp", [weapon("iron sword", 5), dial("greeting")], masters=["Morrowind.esm"]
        )
        self.assertEqual(cf.header.masters, [("Morrowind.esm", 0)])
        self.assertEqual(cf.header.author, "test")
        self.assertEqual([r.type for r in cf.records], ["WEAP", "DIAL"])
        self.assertEqual(cf.records[0].string("NAME"), "iron sword")

    def test_rejects_non_morrowind_files(self):
        bad = self.dir / "bad.esp"
        bad.write_bytes(b"TES4" + b"\0" * 12)
        with self.assertRaises(EsmError):
            ContentFile.load(bad)

    def test_rejects_truncated_records(self):
        cf_path = self.dir / "cut.esp"
        write_content_file(cf_path, Header(), [weapon("x", 1)])
        cf_path.write_bytes(cf_path.read_bytes()[:-3])
        with self.assertRaises(EsmError):
            ContentFile.load(cf_path)


class SimpleRecordTests(TempFiles):
    def test_last_file_wins_and_ids_ignore_case(self):
        master = self.content("M.esm", [weapon("Iron Sword", 5), weapon("steel axe", 8)])
        plugin = self.content("P.esp", [weapon("IRON SWORD", 9)], masters=["M.esm"])
        world = merge([master, plugin])
        dmg = struct.unpack("<i", world.get("WEAP", "iron sword").first("WPDT").data)[0]
        self.assertEqual(dmg, 9)
        self.assertIsNotNone(world.get("WEAP", "steel axe"))
        self.assertEqual(world.stats[1].overridden, 1)

    def test_deleted_record_is_removed(self):
        master = self.content("M.esm", [weapon("iron sword", 5)])
        plugin = self.content(
            "P.esp",
            [
                named("WEAP", "iron sword", sub("DELE", struct.pack("<I", 0))),
            ],
            masters=["M.esm"],
        )
        self.assertIsNone(merge([master, plugin]).get("WEAP", "iron sword"))

    def test_deleted_flag_also_counts(self):
        master = self.content("M.esm", [weapon("iron sword", 5)])
        plugin = self.content(
            "P.esp", [named("WEAP", "iron sword", flags=FLAG_DELETED)], masters=["M.esm"]
        )
        self.assertIsNone(merge([master, plugin]).get("WEAP", "iron sword"))

    def test_indexed_and_script_records(self):
        skill = Record("SKIL", 0, [sub("INDX", struct.pack("<i", 4)), sub("SKDT", b"a" * 24)])
        skill2 = Record("SKIL", 0, [sub("INDX", struct.pack("<i", 4)), sub("SKDT", b"b" * 24)])
        script = Record("SCPT", 0, [sub("SCHD", b"MyScript".ljust(32, b"\0") + b"\0" * 20)])
        world = merge(
            [
                self.content("M.esm", [skill, script]),
                self.content("P.esp", [skill2], masters=["M.esm"]),
            ]
        )
        self.assertEqual(world.get("SKIL", 4).first("SKDT").data, b"b" * 24)
        self.assertIsNotNone(world.get("SCPT", "myscript"))

    def test_missing_master_fails_unless_allowed(self):
        plugin = self.content("P.esp", [weapon("x", 1)], masters=["Tribunal.esm"])
        with self.assertRaises(LoadOrderError):
            merge([plugin])
        world = merge([plugin], allow_missing_masters=True)
        self.assertEqual(len(world.warnings), 1)

    def test_conflict_report(self):
        master = self.content("M.esm", [weapon("iron sword", 5)])
        a = self.content("A.esp", [weapon("iron sword", 6)], masters=["M.esm"])
        b = self.content("B.esp", [weapon("iron sword", 7)], masters=["M.esm"])
        conflicts = merge([master, a, b]).conflicts()
        self.assertEqual(conflicts, [(("WEAP", "iron sword"), [0, 1, 2])])


class CellTests(TempFiles):
    def test_split_cell_handles_moved_refs(self):
        moved = [sub("MVRF", struct.pack("<I", 7)), sub("CNDT", struct.pack("<ii", 1, 2))]
        cell = interior("Balmora", ref(1, "chair"), moved + ref(7, "table"))
        header, refs = split_cell(cell)
        self.assertEqual([s.tag for s in header], ["NAME", "DATA"])
        self.assertEqual(len(refs), 2)
        self.assertEqual([s.tag for s in refs[1]][:3], ["MVRF", "CNDT", "FRMR"])

    def test_plugins_merge_references_individually(self):
        master = self.content("M.esm", [interior("Balmora", ref(1, "chair"), ref(2, "table"))])
        # A moves the master's chair and adds a lamp; B deletes the table and adds a rug.
        a = self.content(
            "A.esp",
            [interior("balmora", ref(1, "chair", master=1, pos=5.0), ref(1, "lamp"))],
            masters=["M.esm"],
        )
        b = self.content(
            "B.esp",
            [interior("Balmora", ref(2, "table", master=1, deleted=True), ref(1, "rug"))],
            masters=["M.esm"],
        )
        world = merge([master, a, b])
        cell = world.cells[("CELL", "int", "balmora")]
        objects = sorted(r.subrecords[1].zstring() for r in cell.refs.values())
        self.assertEqual(objects, ["chair", "lamp", "rug"])
        chair = cell.refs[(0, 1)]
        self.assertEqual(struct.unpack("<6f", chair.subrecords[2].data)[0], 5.0)
        self.assertEqual(chair.source, 1)
        self.assertEqual(world.stats[2].refs_deleted, 1)

    def test_master_index_maps_through_the_plugins_own_master_list(self):
        # P lists its masters as [T, M], so "master 2" means M even though M loads first.
        m = self.content("M.esm", [exterior(0, 0, ref(1, "rock"))])
        t = self.content("T.esm", [exterior(0, 0, ref(1, "tree"))], masters=["M.esm"])
        p = self.content(
            "P.esp",
            [exterior(0, 0, ref(1, "rock", master=2, deleted=True))],
            masters=["T.esm", "M.esm"],
        )
        cell = merge([m, t, p]).cells[("CELL", "ext", 0, 0)]
        self.assertEqual([r.subrecords[1].zstring() for r in cell.refs.values()], ["tree"])

    def test_out_of_range_master_number_counts_as_own_reference(self):
        # Matches OpenMW: a bad master number is treated as the plugin's own addition.
        m = self.content("M.esm", [exterior(0, 0, ref(1, "rock"))])
        p = self.content("P.esp", [exterior(0, 0, ref(5, "tree", master=9))], masters=["M.esm"])
        cell = merge([m, p]).cells[("CELL", "ext", 0, 0)]
        self.assertEqual(len(cell.refs), 2)
        self.assertIn((1, 5), cell.refs)

    def test_exterior_cells_are_keyed_by_grid(self):
        m = self.content("M.esm", [exterior(-2, 5, ref(1, "rock"))])
        p = self.content("P.esp", [exterior(-2, 5, ref(1, "flower"))], masters=["M.esm"])
        world = merge([m, p])
        self.assertEqual(len(world.cells), 1)
        self.assertEqual(len(world.cells[("CELL", "ext", -2, 5)].refs), 2)


class DialogueTests(TempFiles):
    def master(self):
        return self.content(
            "M.esm",
            [
                dial("greeting"),
                info("1", "", "2"),
                info("2", "1", "3"),
                info("3", "2", ""),
            ],
        )

    def test_insert_after_previous(self):
        p = self.content("P.esp", [dial("greeting"), info("10", "1", "2")], masters=["M.esm"])
        self.assertEqual(info_ids(merge([self.master(), p]), "greeting"), ["1", "10", "2", "3"])

    def test_insert_at_front_and_unknown_previous(self):
        p = self.content(
            "P.esp",
            [dial("Greeting"), info("0", "", "1"), info("99", "missing", "")],
            masters=["M.esm"],
        )
        self.assertEqual(
            info_ids(merge([self.master(), p]), "greeting"), ["0", "1", "2", "3", "99"]
        )

    def test_edit_in_place_and_delete(self):
        p = self.content(
            "P.esp",
            [dial("greeting"), info("2", "1", "3", text="new"), info("3", "2", "", deleted=True)],
            masters=["M.esm"],
        )
        world = merge([self.master(), p])
        self.assertEqual(info_ids(world, "greeting"), ["1", "2"])
        self.assertEqual(world.dialogues["greeting"].infos[1].record.first("NAME").data, b"new")

    def test_a_deleted_response_keeps_its_place(self):
        # The plugin's own comes in its place, before the catch-all after it.
        p = self.content(
            "P.esp",
            [dial("GREETING"), info("2", "1", "3", deleted=True), info("9", "2", "3")],
            masters=["M.esm"],
        )
        world = merge([self.master(), p])
        self.assertEqual(info_ids(world, "greeting"), ["1", "9", "3"])
        # And the topic is spelled as the first file has it, as OpenMW shows it.
        self.assertEqual(world.dialogues["greeting"].name, "greeting")

    def test_two_plugins_interleave(self):
        a = self.content("A.esp", [dial("greeting"), info("a", "1", "2")], masters=["M.esm"])
        # B edits response 2 without knowing about A; A's response stays put.
        b = self.content(
            "B.esp",
            [dial("greeting"), info("2", "1", "3", text="b"), info("b", "3", "")],
            masters=["M.esm"],
        )
        self.assertEqual(
            info_ids(merge([self.master(), a, b]), "greeting"), ["1", "a", "2", "3", "b"]
        )

    def test_same_response_id_in_two_topics_is_not_a_conflict(self):
        # Morrowind.esm reuses some response IDs across topics.
        m = self.content(
            "M.esm", [dial("greeting"), info("7", "", ""), dial("rumors"), info("7", "", "")]
        )
        a = self.content(
            "A.esp", [dial("greeting"), info("7", "", "", text="a")], masters=["M.esm"]
        )
        b = self.content("B.esp", [dial("rumors"), info("7", "", "", text="b")], masters=["M.esm"])
        world = merge([m, a, b])
        self.assertEqual(world.conflicts(), [])
        self.assertEqual(world.dialogues["greeting"].infos[0].record.first("NAME").data, b"a")
        self.assertEqual(world.dialogues["rumors"].infos[0].record.first("NAME").data, b"b")

    def test_deleted_topic_drops_its_responses(self):
        p = self.content(
            "P.esp", [dial("greeting", deleted=True), info("4", "3", "")], masters=["M.esm"]
        )
        world = merge([self.master(), p])
        self.assertNotIn("greeting", world.dialogues)
        self.assertEqual(world.stats[1].skipped, 1)


class FlattenTests(TempFiles):
    def test_flattened_file_reloads_to_the_same_world(self):
        master = self.content(
            "M.esm",
            [
                weapon("iron sword", 5),
                interior("Balmora", ref(1, "chair")),
                dial("greeting"),
                info("1", "", ""),
            ],
        )
        plugin = self.content(
            "P.esp",
            [
                weapon("iron sword", 9),
                interior("Balmora", ref(1, "lamp")),
                dial("greeting"),
                info("2", "1", ""),
            ],
            masters=["M.esm"],
        )
        header, records = flatten(merge([master, plugin]))
        out = self.dir / "merged.esp"
        write_content_file(out, header, records)

        again = merge([ContentFile.load(out)])
        self.assertEqual(
            struct.unpack("<i", again.get("WEAP", "iron sword").first("WPDT").data)[0], 9
        )
        self.assertEqual(len(again.cells[("CELL", "int", "balmora")].refs), 2)
        self.assertEqual(info_ids(again, "greeting"), ["1", "2"])


class VfsTests(TempFiles):
    def test_loose_files_beat_archives_and_later_wins(self):
        write_bsa(self.dir / "base.bsa", {"textures\\rock.dds": b"base", "meshes\\a.nif": b"base"})
        write_bsa(self.dir / "mod.bsa", {"textures\\rock.dds": b"mod"})
        (self.dir / "loose1" / "Meshes").mkdir(parents=True)
        (self.dir / "loose1" / "Meshes" / "A.NIF").write_bytes(b"loose1")
        (self.dir / "loose2" / "meshes").mkdir(parents=True)
        (self.dir / "loose2" / "meshes" / "a.nif").write_bytes(b"loose2")

        vfs = Vfs()
        vfs.add_archive(self.dir / "base.bsa")
        vfs.add_archive(self.dir / "mod.bsa")
        vfs.add_dir(self.dir / "loose1")
        vfs.add_dir(self.dir / "loose2")
        self.assertEqual(vfs.read("Textures/Rock.dds"), b"mod")
        self.assertEqual(vfs.read("meshes\\a.nif"), b"loose2")
        self.assertEqual(vfs.find("meshes/a.nif").kind, "dir")
        self.assertNotIn("icons/missing.tga", vfs)


class OpenMwCfgTests(TempFiles):
    def test_parses_data_content_and_archives(self):
        cfg = self.dir / "openmw.cfg"
        cfg.write_text(
            "# comment\n"
            'data="/games/Morrowind/Data Files"\n'
            'data="/mods/Rock && Roll/&"quoted&""\n'
            "data-local=/home/me/local\n"
            "fallback-archive=Morrowind.bsa\n"
            "content=Morrowind.esm\n"
            "content=MyMod.esp\n"
        )
        dirs, content, archives = guarconv.parse_openmw_cfg(cfg)
        # Compared as Paths so the test also passes on Windows, where Path()
        # writes these with backslashes.
        self.assertEqual(
            dirs,
            [
                Path("/games/Morrowind/Data Files"),
                Path('/mods/Rock & Roll/"quoted"'),
                Path("/home/me/local"),
            ],
        )
        self.assertEqual(content, ["Morrowind.esm", "MyMod.esp"])
        self.assertEqual(archives, ["Morrowind.bsa"])

    def test_data_which_command(self):
        data = self.dir / "Data Files"
        (data / "textures").mkdir(parents=True)
        (data / "Morrowind.esm").write_bytes(b"")  # marks the install
        (data / "textures" / "loose.dds").write_bytes(b"x")
        write_bsa(data / "Morrowind.bsa", {"textures\\packed.dds": b"y"})
        report = io.StringIO()
        with contextlib.redirect_stdout(report):
            status = guarconv.main(
                ["data", "which", "--data", str(data), "textures/loose.dds", "textures/packed.dds"]
            )
        self.assertEqual(status, 0)
        self.assertIn("dir", report.getvalue())
        self.assertIn("Morrowind.bsa", report.getvalue())

    def test_check_command(self):
        good = self.dir / "Good.esp"
        write_content_file(good, Header(), [weapon("iron sword", 5)])
        no_id = self.dir / "NoId.esp"
        write_content_file(no_id, Header(), [Record("WEAP", 0, [sub("WPDT", b"\0" * 4)])])

        self.assertEqual(guarconv.check_content_file(good), [])
        self.assertEqual(
            guarconv.check_content_file(no_id), ["1 WEAP record(s) have no ID the merge can use"]
        )
        with contextlib.redirect_stdout(io.StringIO()):
            self.assertEqual(guarconv.main(["esm", "check", str(good)]), 0)
            self.assertEqual(guarconv.main(["esm", "check", str(good), str(no_id)]), 1)

    def test_merge_command_end_to_end(self):
        data = self.dir / "Data Files"
        data.mkdir()
        (data / "Morrowind.esm").write_bytes(b"")  # marks the install
        write_content_file(data / "Morrowind.esm", Header(), [weapon("iron sword", 5)])
        write_content_file(
            data / "MyMod.esp", Header(masters=[("Morrowind.esm", 0)]), [weapon("iron sword", 9)]
        )
        out = self.dir / "merged.esp"
        report = io.StringIO()
        with contextlib.redirect_stdout(report):
            status = guarconv.main(
                [
                    "plugins",
                    "merge",
                    "--data",
                    str(data),
                    "morrowind.esm",
                    "mymod.esp",
                    "--out",
                    str(out),
                ]
            )
        self.assertEqual(status, 0)
        self.assertIn("MyMod.esp", report.getvalue())
        self.assertTrue(out.exists())


class DataUsesTests(TempFiles):
    def test_lists_objects_and_cells(self):
        data = self.dir / "Data Files"
        data.mkdir()
        records = [
            named("STAT", "ex_trellis_vine", sub("MODL", zstring("x\\EX_Trellis_Vine.nif"))),
            named("STAT", "ex_other", sub("MODL", zstring("x\\other.nif"))),
            interior("Pelagiad, Shop", ref(1, "ex_trellis_vine"), ref(2, "ex_other")),
            exterior(2, -7, ref(3, "EX_TRELLIS_VINE"), ref(4, "ex_trellis_vine")),
            # Keyed by grid position (three parts), with no model.
            Record("LAND", 0, [sub("INTV", struct.pack("<ii", 2, -7))]),
        ]
        write_content_file(data / "Morrowind.esm", Header(), records)
        report = io.StringIO()
        with contextlib.redirect_stdout(report):
            status = guarconv.main(
                ["data", "uses", "--data", str(data), "meshes/x/ex_trellis_vine.nif"]
            )
        text = report.getvalue()
        self.assertEqual(status, 0)
        self.assertIn("used by: STAT ex_trellis_vine", text)
        self.assertIn("Placed 3 times in 2 cells", text)
        self.assertIn("coe 2 -7", text)
        self.assertIn('coc "Pelagiad, Shop"', text)
        # The exterior has two, so it's listed first.
        self.assertLess(text.index("coe 2 -7"), text.index("coc"))

        with contextlib.redirect_stdout(io.StringIO()) as report:
            self.assertEqual(
                guarconv.main(["data", "uses", "--data", str(data), "x\\ex_trellis_vin.nif"]),
                1,
            )
        self.assertIn("never places it", report.getvalue())
        self.assertIn(
            "similar names that objects do use: x\\ex_trellis_vine.nif", report.getvalue()
        )


if __name__ == "__main__":
    unittest.main()

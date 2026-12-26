"""Tests for scripts.py: the game's scripts through OpenMW's compiler
(tools/scriptc; the compiling tests are skipped when it isn't built)."""

import contextlib
import io
import os
import struct
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

import scripts  # noqa: E402
from esm import ContentFile, Header, Record, Subrecord, write_content_file, zstring  # noqa: E402
from loadorder import merge  # noqa: E402
from pack import PackReader, PackWriter  # noqa: E402


def sub(tag, data):
    return Subrecord(tag, data)


def script(name, text):
    schd = name.encode("cp1252").ljust(32, b"\0") + struct.pack("<5i", 0, 0, 0, 0, 0)
    return Record("SCPT", 0, [sub("SCHD", schd), sub("SCTX", text.encode("cp1252"))])


MAIN = """Begin MainScript
short x
float f
set x to TestGlobal
set TestGlobal to 3
if ( "My NPC"->GetDisposition > 50 )
    set x to 1
endif
set "My NPC".talked to 1
set f to NPCScript.mood
end
"""

NPC = """begin NPCScript
short talked
float mood
end NPCScript
"""

# OpenMW only warns about an unknown variable, and skips the line.
LENIENT = """begin Lenient
set nothing to 1
end
"""

BROKEN = """begin Broken
short x
set x to ( 1 +
end
"""


def glob(name, kind, value):
    return Record(
        "GLOB",
        0,
        [
            sub("NAME", zstring(name)),
            sub("FNAM", kind.encode()),
            sub("FLTV", struct.pack("<f", value)),
        ],
    )


def make_world(tmp: Path):
    records = [
        Record("GLOB", 0, [sub("NAME", zstring("TestGlobal")), sub("FNAM", b"s")]),
        glob("Wrap", "s", 40000.0),
        glob("Big", "l", 3e10),
        glob("Half", "f", 0.5),
        glob("Cut", "l", -2.75),
        Record("GLOB", 0, [sub("NAME", zstring("NoType"))]),  # OpenMW refuses it
        Record("NPC_", 0, [sub("NAME", zstring("My NPC")), sub("SCRI", zstring("NPCScript"))]),
        Record("STAT", 0, [sub("NAME", zstring("rock")), sub("MODL", zstring("r.nif"))]),
        script("MainScript", MAIN),
        script("NPCScript", NPC),
        script("Lenient", LENIENT),
        script("Broken", BROKEN),
    ]
    path = tmp / "Test.esm"
    write_content_file(path, Header(), records)
    return merge([ContentFile.load(path)])


# A stand-in scriptc (POSIX shells only): exits 0 and writes nothing, as
# one built before --out did, or exits 1.
OLD_SCRIPTC = "#!/bin/sh\nexit 0\n"
FAILING_SCRIPTC = "#!/bin/sh\necho broken >&2\nexit 1\n"


def fake_scriptc(tmp: Path, text: str) -> Path:
    path = tmp / "scriptc"
    path.write_text(text)
    path.chmod(0o755)
    return path


class InputTest(unittest.TestCase):
    def test_input(self):
        with tempfile.TemporaryDirectory() as tmp:
            data = scripts.scriptc_input(make_world(Path(tmp)))
        self.assertTrue(data.startswith(b"GUARSCRIPTS 1\n"))
        self.assertIn(b"global\tTestGlobal\ts\n", data)
        self.assertIn(b"object\tMy NPC\tNPCScript\n", data)  # spaces kept: tab-separated
        self.assertIn(b"object\trock\t-\n", data)
        self.assertNotIn(b"NoType", data)  # no type: not a global (as globals_list)
        body = NPC.encode()
        self.assertIn(b"script\tNPCScript\t%d\n" % len(body) + body, data)

    def test_parse_output(self):
        results, other = scripts.parse_output(
            "Error: Broken line 2, column 4 (nothing): bad\n"
            "failed\tBroken\t1\n"
            "ok\tMain\t40\t1\t0\t2\t0\n"
            "something else\n"
            "total\t2\t1\t1\t0\n"
        )
        self.assertEqual([r.name for r in results], ["Broken", "Main"])
        self.assertFalse(results[0].ok)
        self.assertEqual(results[0].messages, ["Error: Broken line 2, column 4 (nothing): bad"])
        self.assertEqual((results[1].instructions, results[1].locals), (40, (1, 0, 2)))
        self.assertEqual(other, ["something else"])


class NamesTest(unittest.TestCase):
    def test_pack_name_lowers_ascii_only(self):
        # The Wii lowercases ASCII only (scriptstore.c, pack.c).
        self.assertEqual(scripts.pack_name("\xc4Script"), "scripts/\xc4script.gsc")

    def test_bundle_names_keep_their_bytes(self):
        # cp1252's 0x92 (a right quote) and an undefined byte, as scriptc
        # writes them: the pack's name must have the same bytes.
        bundle = b"GSCB" + struct.pack(">I", 2)
        for name in (b"Bob\x92s", b"x\x81"):
            bundle += struct.pack(">H", len(name)) + name + struct.pack(">I", 4) + b"GSCR"
        found = scripts.read_bundle(bundle)
        writer = PackWriter()
        with tempfile.TemporaryDirectory() as tmp:
            for name, gsc in found.items():
                writer.add(scripts.pack_name(name), gsc)
            writer.write(Path(tmp) / "t.pak")
            reader = PackReader(Path(tmp) / "t.pak")
            self.assertEqual(reader.read(b"scripts/bob\x92s.gsc".decode("latin-1")), b"GSCR")


class ScriptIdsTest(unittest.TestCase):
    def test_script_ids(self):
        with tempfile.TemporaryDirectory() as tmp:
            data = scripts.script_ids(make_world(Path(tmp)))
        self.assertEqual(data[:4], b"GSID")
        version, _, count, names_size = struct.unpack_from(">HHII", data, 4)
        self.assertEqual(version, 1)
        names = data[16 + 12 * count :]
        self.assertEqual(len(names), names_size)
        entries = dict(scripts.SCRIPT_ID_ENTRY.unpack_from(data, 16 + 12 * i) for i in range(count))
        hashes = [scripts.SCRIPT_ID_ENTRY.unpack_from(data, 16 + 12 * i)[0] for i in range(count)]
        self.assertEqual(hashes, sorted(hashes))

        def script_of(id_):
            v = entries[scripts.id_hash(id_)]
            if v == scripts.NO_SCRIPT:
                return None, False
            at = v & ~scripts.IS_SCRIPT
            return names[at : names.index(b"\0", at)].decode(), bool(v & scripts.IS_SCRIPT)

        # the objects and the scripts are IDs, any case; an object's script
        self.assertEqual(script_of("MY NPC"), ("NPCScript", False))
        self.assertEqual(script_of("rock"), (None, False))
        self.assertEqual(script_of("npcscript"), ("NPCScript", True))  # a script: itself
        self.assertEqual(script_of("Broken"), ("Broken", True))
        self.assertNotIn(scripts.id_hash("TestGlobal"), entries)  # a global isn't an ID
        self.assertEqual(count, 6)  # 2 objects and 4 scripts

    def test_script_ids_hash_clash(self):
        # two IDs with one hash: both left out, with a warning, not a failed build
        real = scripts.id_hash

        def clash(name):
            return real("rock") if name.lower() == "my npc" else real(name)

        err = io.StringIO()
        with tempfile.TemporaryDirectory() as tmp:
            world = make_world(Path(tmp))
            with mock.patch.object(scripts, "id_hash", clash), contextlib.redirect_stderr(err):
                data = scripts.script_ids(world)
        _, _, count, _ = struct.unpack_from(">HHII", data, 4)
        hashes = {scripts.SCRIPT_ID_ENTRY.unpack_from(data, 16 + 12 * i)[0] for i in range(count)}
        self.assertEqual(count, 4)  # the 4 scripts
        self.assertNotIn(real("rock"), hashes)
        self.assertIn("have one hash", err.getvalue())

    def test_id_hash(self):
        # as core/pack.c's pack_hash: 64-bit FNV-1a, ASCII lowercased
        self.assertEqual(scripts.id_hash(""), 0xCBF29CE484222325)
        self.assertEqual(scripts.id_hash("A"), scripts.id_hash("a"))
        self.assertEqual(scripts.id_hash("a"), 0xAF63DC4C8601EC8C)


def gsc(*strings):
    """A compiled script with a code, an int, a float and these literals."""
    blob, offsets = b"", []
    for s in strings:
        offsets.append(len(blob))
        blob += s.encode("latin-1") + b"\0"
    header = b"GSCR" + struct.pack(">HH5I", 1, 0, 1, 1, 1, len(strings), len(blob))
    arrays = struct.pack(">IIf", 7, 8, 9.0) + b"".join(struct.pack(">I", o) for o in offsets)
    return header.ljust(scripts.GSC_HEADER, b"\0") + arrays + blob + b"local\0"


class StartedScriptsTest(unittest.TestCase):
    def test_strings(self):
        self.assertEqual(scripts.gsc_strings(gsc("a b", "", "c")), ["a b", "", "c"])
        self.assertEqual(scripts.gsc_strings(gsc()), [])

    def test_what_the_start_scripts_start(self):
        compiled = {
            "Main": gsc("bloodCheck", "not a script"),
            "StartMe": gsc("StartMe", "MAIN"),  # themselves: already read
            "BloodCheck": gsc("Deeper", "bloodcheck"),  # started by one that was started
            "Deeper": gsc("Main", "BloodCheck"),
            "Quest": gsc("Main"),  # nothing the start scripts start starts it
        }
        starts = b"main\nStartMe\nNotCompiled\n"
        self.assertEqual(scripts.started_scripts(starts, compiled), b"BloodCheck\nDeeper\n")
        self.assertEqual(scripts.started_scripts(starts, {}), b"")


class GlobalsTest(unittest.TestCase):
    def test_globals(self):
        with tempfile.TemporaryDirectory() as tmp:
            text = scripts.globals_list(make_world(Path(tmp))).decode()
        lines = dict(line.split("\t", 1) for line in text.splitlines())
        self.assertEqual(lines["TestGlobal"], "s\t0")  # no FLTV
        self.assertEqual(lines["Wrap"], "s\t-25536")  # 40000 as a short
        self.assertEqual(lines["Big"], "l\t-2147483648")  # outside a long: its lowest
        self.assertEqual(lines["Half"], "f\t0.5")
        self.assertEqual(lines["Cut"], "l\t-2")  # toward zero

    def test_float_cast(self):
        self.assertEqual(scripts.float_cast(float("nan"), 32), -(2**31))
        self.assertEqual(scripts.float_cast(65535.0, 16), -1)
        self.assertEqual(scripts.float_cast(1.9, 16), 1)


@unittest.skipUnless(scripts.find_scriptc(), "scriptc isn't built (make scriptc)")
class CompileTest(unittest.TestCase):
    def test_compile(self):
        with tempfile.TemporaryDirectory() as tmp:
            results, other = scripts.compile_all(make_world(Path(tmp)), scripts.find_scriptc())
        by_name = {r.name: r for r in results}
        self.assertEqual(set(by_name), {"MainScript", "NPCScript", "Lenient", "Broken"})
        main = by_name["MainScript"]
        self.assertTrue(main.ok, main.messages)
        self.assertEqual(main.locals, (1, 0, 1))
        self.assertGreater(main.instructions, 10)
        self.assertTrue(by_name["NPCScript"].ok)
        self.assertEqual(by_name["NPCScript"].locals, (1, 0, 1))
        lenient = by_name["Lenient"]
        self.assertTrue(lenient.ok)
        self.assertEqual(lenient.warnings, 1)
        self.assertTrue(any("Unknown variable" in m for m in lenient.messages), lenient.messages)
        broken = by_name["Broken"]
        self.assertFalse(broken.ok, broken.messages)
        self.assertTrue(any(m.startswith("Error: Broken line 3") for m in broken.messages))

    def test_compiled(self):
        compiled = {}
        with tempfile.TemporaryDirectory() as tmp:
            scripts.compile_all(make_world(Path(tmp)), scripts.find_scriptc(), None, compiled)
        self.assertEqual(set(compiled), {"MainScript", "NPCScript", "Lenient"})  # not Broken
        gsc = compiled["MainScript"]
        self.assertEqual(gsc[:4], b"GSCR")
        codes, ints, floats, strings, text = struct.unpack_from(">5I", gsc, 8)
        self.assertEqual(struct.unpack_from(">3H", gsc, 28), (1, 0, 1))  # x; f
        self.assertGreater(codes, 10)
        names = gsc[48 + 4 * (codes + ints + floats + strings) + text :]
        self.assertEqual(names, b"x\0f\0")
        self.assertEqual(scripts.pack_name("MainScript"), "scripts/mainscript.gsc")

    def test_functions(self):
        table = scripts.functions(scripts.find_scriptc())
        by_name = {(f.name, f.kind): f for f in table}
        journal = by_name[("getjournalindex", "function")]
        self.assertEqual((journal.segment, journal.opcode, journal.explicit), (5, 0x2000135, None))
        enable = by_name[("enable", "instruction")]
        self.assertEqual((enable.opcode, enable.explicit), (0x2000317, 0x200031A))
        text = scripts.functions_list(table).decode()
        # An instruction's with how many values it takes; the explicit one has
        # the object's ID too, and optional ones aren't counted.
        self.assertIn("5\t0x2000317\tenable\t0\n", text)
        self.assertIn("5\t0x200031a\tenable\t1\n", text)
        self.assertIn("5\t0x2000077\tadditem\t3\n", text)
        self.assertIn("3\t0x20016\tmodpcfacrep\t1\n", text)
        self.assertIn("5\t0x2000135\tgetjournalindex\n", text)  # a function: none
        rows = [line.split("\t") for line in text.splitlines()]
        keys = [(int(row[0]), int(row[1], 16)) for row in rows]
        self.assertEqual(keys, sorted(keys))  # by opcode, for the Wii's binary search
        # Guar's: those in include/script/opcodes.h
        have = scripts.guar_functions(table)
        self.assertIn("enable", have)
        self.assertIn("getdistance", have)
        self.assertNotIn("startcombat", have)
        with tempfile.TemporaryDirectory() as tmp:
            header = Path(tmp) / "opcodes.h"
            header.write_text("#define OP_X 0x200031a /* EnableExplicit */\n")
            self.assertEqual(scripts.guar_functions(table, header), {"enable"})
            header.write_text("#define OP3_X 0x20023\n#define OP_Y 0x20000\n")
            self.assertEqual(scripts.guar_functions(table, header), {"aifollow"})
            self.assertIsNone(scripts.guar_functions(table, Path(tmp) / "none.h"))

    def test_coverage(self):
        compiled = {}
        with tempfile.TemporaryDirectory() as tmp:
            scripts.compile_all(make_world(Path(tmp)), scripts.find_scriptc(), None, compiled)
        table = scripts.functions(scripts.find_scriptc())
        usage = scripts.function_usage(compiled, table)
        self.assertEqual(usage, {"getdisposition": {"MainScript"}})  # "My NPC"->GetDisposition
        c = scripts.coverage(compiled, table, {"enable"})
        self.assertEqual(c["missing"], [("getdisposition", 1)])
        self.assertEqual((c["used"], c["have"], c["scripts"], c["complete"]), (1, 0, 3, 2))
        c = scripts.coverage(compiled, table, {"getdisposition"})
        self.assertEqual((c["missing"], c["complete"]), ([], 3))

    def test_only_named(self):
        with tempfile.TemporaryDirectory() as tmp:
            results, _ = scripts.compile_all(
                make_world(Path(tmp)), scripts.find_scriptc(), ["npcscript"]
            )
        self.assertEqual([r.name for r in results], ["NPCScript"])


@unittest.skipIf(os.name == "nt", "the stand-in scriptc is a shell script")
class BrokenCompilerTest(unittest.TestCase):
    def test_old_scriptc(self):
        with tempfile.TemporaryDirectory() as tmp:
            old = fake_scriptc(Path(tmp), OLD_SCRIPTC)
            with self.assertRaises(RuntimeError) as caught:
                scripts.compile_all(make_world(Path(tmp)), old, None, {})
        self.assertIn("rebuild", str(caught.exception))

    def test_pack_build_survives(self):
        sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "tests" / "game"))
        import guarconv
        import make_world as game

        with tempfile.TemporaryDirectory() as tmp:
            data = Path(tmp) / "Data Files"
            with contextlib.redirect_stdout(io.StringIO()):
                game.main(data)
            out = Path(tmp) / "guar.pak"
            for text, says in ((OLD_SCRIPTC, "rebuild"), (FAILING_SCRIPTC, "broken")):
                report = io.StringIO()
                os.environ["GUAR_SCRIPTC"] = str(fake_scriptc(Path(tmp), text))
                try:
                    with (
                        contextlib.redirect_stdout(report),
                        contextlib.redirect_stderr(io.StringIO()),
                    ):
                        status = guarconv.main(
                            ["pack", "build", "--data", str(data), "--out", str(out)]
                        )
                finally:
                    del os.environ["GUAR_SCRIPTC"]
                self.assertEqual(status, 0, report.getvalue())
                self.assertIn("scripts: none in the pack: the compiler failed", report.getvalue())
                self.assertIn(says, report.getvalue())
                self.assertIsNotNone(PackReader(out).read("pack/globals.txt"))


if __name__ == "__main__":
    unittest.main()

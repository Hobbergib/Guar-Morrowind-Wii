"""Tests for scripts.py: the game's scripts through OpenMW's compiler
(tools/scriptc; the compiling tests are skipped when it isn't built)."""

import struct
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

import scripts  # noqa: E402
from esm import ContentFile, Header, Record, Subrecord, write_content_file, zstring  # noqa: E402
from loadorder import merge  # noqa: E402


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


def make_world(tmp: Path):
    records = [
        Record("GLOB", 0, [sub("NAME", zstring("TestGlobal")), sub("FNAM", b"s")]),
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


class InputTest(unittest.TestCase):
    def test_input(self):
        with tempfile.TemporaryDirectory() as tmp:
            data = scripts.scriptc_input(make_world(Path(tmp)))
        self.assertTrue(data.startswith(b"GUARSCRIPTS 1\n"))
        self.assertIn(b"global\tTestGlobal\ts\n", data)
        self.assertIn(b"object\tMy NPC\tNPCScript\n", data)  # spaces kept: tab-separated
        self.assertIn(b"object\trock\t-\n", data)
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

    def test_only_named(self):
        with tempfile.TemporaryDirectory() as tmp:
            results, _ = scripts.compile_all(
                make_world(Path(tmp)), scripts.find_scriptc(), ["npcscript"]
            )
        self.assertEqual([r.name for r in results], ["NPCScript"])


if __name__ == "__main__":
    unittest.main()

"""Tests for importing Morrowind.ini values the way OpenMW does."""

import contextlib
import io
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

import guarconv  # noqa: E402
import ini  # noqa: E402
from ini_keys import DEFAULTS, FALLBACK_KEYS, UNUSED_KEYS  # noqa: E402

SAMPLE = (
    "[General]\r\n"
    "Werewolf FOV=100\r\n"
    "[Weather Clear]\r\n"
    "Sky Sunrise Color=117,141,164 ; a comment\r\n"
    "Wind Speed=.1\r\n"
    "Max Raindrops=\r\n"  # empty: skipped
    "[LightAttenuation]\r\n"
    "UseLinear=1.9\r\n"  # whole numbers read only the start
    "LinearValue=3.0abc\r\n"
    "UseLinear=0\r\n"  # a repeat: the last one counts
    "[]\r\n"  # not a section
    "=orphan\r\n"
)


class IniTest(unittest.TestCase):
    def test_read(self):
        values = ini.read_ini(SAMPLE)
        self.assertEqual(values["Weather Clear:Sky Sunrise Color"], ["117,141,164 "])
        self.assertEqual(values["LightAttenuation:UseLinear"], ["1.9", "0"])
        self.assertNotIn("Weather Clear:Max Raindrops", values)

    def test_names(self):
        self.assertEqual(
            ini.fallback_name("Weather Clear:Sky Sunrise Color"), "Weather_Clear_Sky_Sunrise_Color"
        )

    def test_values_and_types(self):
        values, from_ini = ini.fallback_values(ini.read_ini(SAMPLE))
        self.assertEqual(from_ini, 5)
        typed = ini.typed(values)
        self.assertEqual(typed["LightAttenuation_UseLinear"], 0)
        self.assertEqual(typed["LightAttenuation_LinearValue"], 3.0)
        self.assertEqual(typed["Weather_Clear_Wind_Speed"], 0.1)
        self.assertEqual(typed["Weather_Clear_Sky_Sunrise_Color"], "117,141,164 ")
        # Everything else keeps OpenMW's default.
        self.assertEqual(
            typed["Weather_Clear_Sky_Day_Color"], DEFAULTS["Weather_Clear_Sky_Day_Color"]
        )
        # Unused keys are dropped.
        self.assertNotIn("Inventory_UniformScaling", typed)

    def test_number_parsing_matches_openmw(self):
        typed = ini.typed(
            {
                "Water_SurfaceTileCount": "1.5",
                "Water_MaxNumberRipples": " 7",  # from_chars doesn't skip spaces
                "General_Werewolf_FOV": "x",
                "Water_RippleLifetime": "-2e1",
            }
        )
        self.assertEqual(typed["Water_SurfaceTileCount"], 1)
        self.assertEqual(typed["Water_MaxNumberRipples"], 0)
        self.assertEqual(typed["General_Werewolf_FOV"], 0.0)
        self.assertEqual(typed["Water_RippleLifetime"], -20.0)

    def test_tables_agree(self):
        # Every key OpenMW imports has a type, so none is silently lost.
        names = [ini.fallback_name(k) for k in FALLBACK_KEYS]
        typed = ini.typed({n: "1" for n in names})
        self.assertTrue(set(names) - set(typed) <= UNUSED_KEYS)

    def test_no_game_prose_in_the_repository(self):
        self.assertFalse([k for k in DEFAULTS if k.startswith(("Level_Up_", "Question_"))])


class CommandTest(unittest.TestCase):
    def test_ini_command(self):
        with tempfile.TemporaryDirectory() as tmp:
            game = Path(tmp) / "Morrowind"
            data = game / "Data Files"
            data.mkdir(parents=True)
            (data / "Morrowind.esm").write_bytes(b"")
            report = io.StringIO()
            with contextlib.redirect_stdout(report):
                guarconv.main(["ini", "--data", str(data)])
            self.assertIn("no Morrowind.ini", report.getvalue())

            (game / "morrowind.INI").write_bytes(SAMPLE.encode("cp1252"))
            report = io.StringIO()
            with contextlib.redirect_stdout(report):
                status = guarconv.main(["ini", "Weather_Clear_Sky_Sunrise", "--data", str(data)])
            self.assertEqual(status, 0)
            self.assertIn("5 values, plus OpenMW's defaults", report.getvalue())
            self.assertIn("Weather_Clear_Sky_Sunrise_Color = 117,141,164", report.getvalue())


if __name__ == "__main__":
    unittest.main()

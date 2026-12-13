"""RecompLauncher can start Python with its own directory as cwd."""
import sys
import unittest
from pathlib import Path, PureWindowsPath
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import pack_release
import check_game_dll
import tempfile
from contextlib import redirect_stdout
from io import StringIO


class ReleaseSetup(unittest.TestCase):
    def test_windows_setup_from_python_directory(self):
        with patch.object(pack_release, "WIN", True):
            config = pack_release.recomplauncher_json((Path(pack_release.REPO) / "VERSION").read_text().strip())
        root = PureWindowsPath(r"D:\Recomp Launcher\super3d")
        dump = PureWindowsPath(r"E:\Dump Files\Super Mario 3D World")
        prepare = config["prepare"]
        cwd = (root / prepare["program"][0]).parent
        args = [arg.replace("{install}", str(root)).replace("{input:game}", str(dump))
                for arg in prepare["args"]]
        self.assertEqual(cwd / args[1], root / "game-build/setup_game.py")
        for flag, expected in [("--exefs", dump / "exefs"), ("--romfs", dump / "romfs"),
                               ("--data-root", root / "data")]:
            self.assertEqual(PureWindowsPath(args[args.index(flag) + 1]), expected)


    def test_missing_dependency(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            game = root / "data/game"
            game.mkdir(parents=True)
            (game / "super3d_game.dll").touch()
            output = StringIO()
            with patch.object(check_game_dll, "imports", return_value=["libc++.dll"]), redirect_stdout(output):
                self.assertFalse(check_game_dll.diagnose(root, root / "data", root / "system"))
                self.assertIn("libc++.dll", output.getvalue())
                self.assertNotIn(temp, output.getvalue())
                (root / "libc++.dll").touch()
                self.assertTrue(check_game_dll.diagnose(root, root / "data", root / "system"))


if __name__ == "__main__":
    unittest.main()

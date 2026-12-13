"""Regression test for compute stages translated as vertex shaders or missing on disk."""
from pathlib import Path
import struct
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from maxwell.repair_compute import validate_catalog


class ComputeCatalogTest(unittest.TestCase):
    def test_stage(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            catalog = root / "shader_programs.bin"
            key = "1234567890abcdef"
            catalog.write_bytes(struct.pack("<8sII8sB21x", b"WONSHD01", 0, 1, bytes.fromhex(key), 3))
            shader = root / (key + ".spv")
            for stage, model in [("vertex", 0), ("compute", 0), ("compute", None), ("compute", 5)]:
                with self.subTest(stage=stage, model=model):
                    (root / "results.tsv").write_text(f"hash\tgroup\tstage\n{key}\ttest\t{stage}\n")
                    if model is None:
                        shader.unlink()
                    else:
                        shader.write_bytes(struct.pack("<I16xHHII4s", 0x07230203, 15, 4, model, 1, b"x"))
                    if model == 5:
                        validate_catalog(catalog, root)
                    else:
                        with self.assertRaises(ValueError):
                            validate_catalog(catalog, root)


if __name__ == "__main__":
    unittest.main()

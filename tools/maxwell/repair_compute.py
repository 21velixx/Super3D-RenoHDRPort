"""Repair headerless Super3D compute shaders in an existing installation."""
from pathlib import Path
import os
import shutil
import struct
import subprocess
import tempfile

from . import containers


def compute_keys(catalog):
    with open(catalog, "rb") as f:
        magic, _, count = struct.unpack("<8sII", f.read(16))
        if magic != b"WONSHD01" or count > 1_000_000:
            raise ValueError("Invalid shader catalog")
        keys = set()
        for _ in range(count):
            key, stage = struct.unpack("<8sB21x", f.read(30))
            if stage == 3:
                keys.add(key.hex())
        return keys


def rows(path):
    header, *lines = path.read_text(encoding="utf-8-sig").splitlines()
    return header, {line[:16]: line.split("\t") for line in lines if line}


def is_compute(path):
    # OpEntryPoint (15) must specify GLCompute (5), not Vertex (0).
    data = path.read_bytes()
    if data[:4] != b"\x03\x02#\x07" or len(data) % 4:
        return False
    pos = 20
    while pos < len(data):
        op, size = struct.unpack_from("<HH", data, pos)
        if not size or pos + size * 4 > len(data):
            return False
        if op == 15:
            return size >= 4 and struct.unpack_from("<I", data, pos + 4)[0] == 5
        pos += size * 4
    return False


def validate_catalog(catalog, spirv):
    keys = compute_keys(catalog)
    _, results = rows(spirv / "results.tsv")
    bad = [key for key in keys if results.get(key, ["", "", ""])[2] != "compute"
           or not (spirv / (key + ".spv")).is_file() or not is_compute(spirv / (key + ".spv"))]
    if bad:
        raise ValueError(f"{len(bad)} invalid compute shaders. Check the translator version and results.tsv.")


def repair(root, harness, jobs):
    root = Path(root).resolve()
    spirv = root / "spirv"
    keys = compute_keys(root / "shader_programs.bin")
    header, old = rows(spirv / "results.tsv")
    wanted = {k for k in keys if k in old and old[k][2] == "vertex"}
    if not wanted:
        print("No misclassified compute shaders found.")
        return
    rom = root / "extract" / "romfs"
    if not rom.is_dir():
        rom = Path((root / "extract" / "romfs_path.txt").read_text(encoding="utf-8-sig").strip())
    with tempfile.TemporaryDirectory(dir=root) as tmp:
        src, out = Path(tmp) / "src", Path(tmp) / "out"
        found = set()
        for pattern in ("SystemData/AglResource.szs", "EffectData/*.szs"):
            for path in sorted(rom.glob(pattern)):
                data = containers.read_file(str(path))
                archive = containers.open_blob(data, 0, len(data), path.name)
                if not archive:
                    continue
                stages = [s for s in containers.all_stages(archive)
                          if s.kind == "compute" and s.start == 0 and s.hash in wanted]
                if stages:
                    group = containers.Container("compute", path.name, 0, len(data))
                    group.programs = [("compute", stages)]
                    containers.extract(group, str(src / path.name), data, unique=True)
                    found.update(s.hash for s in stages)
                if found == wanted:
                    break
        if found != wanted:
            raise ValueError("Compute shader set does not match the installed RomFS")
        subprocess.run([*harness, "--batch", str(src), "--out", str(out), "--jobs", str(jobs),
                        "--no-val"], check=True)
        new_header, new = rows(out / "results.tsv")
        if new_header != header or new.keys() != wanted:
            raise ValueError("Translator output does not match the installed catalog")
        for key, row in new.items():
            if (row[2] != "compute" or row[4] not in ("ok", "ok-retry")
                    or not is_compute(out / (key + ".spv"))):
                raise ValueError("Invalid compute output for " + key + ". Update the shader translator.")
            row[1], row[3] = old[key][1], old[key][3]
        old.update(new)
        (out / "results.tsv").write_text(header + "\n" + "".join("\t".join(r) + "\n" for r in old.values()),
                                         encoding="utf-8")
        # Replace metadata last so an interrupted run can be retried.
        files = [k + ".spv" for k in sorted(wanted)] + ["results.tsv"]
        backup = Path(tmp) / "backup"
        backup.mkdir()
        for name in files:
            if (spirv / name).exists():
                shutil.copy2(spirv / name, backup / name)
        for marker in root.glob("shader_prepare_*.done"):
            marker.unlink()
        replaced = []
        try:
            for name in files:
                os.replace(out / name, spirv / name)
                replaced.append(name)
        except OSError:
            for name in reversed(replaced):
                if (backup / name).exists():
                    os.replace(backup / name, spirv / name)
                else:
                    (spirv / name).unlink(missing_ok=True)
            raise
        print(f"Repaired {len(wanted)} compute shaders. Pipelines will be prepared at next launch.")

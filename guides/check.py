"""Offline release checks, requiring only Python 3.10+ and the repository."""
from __future__ import annotations

import argparse
from collections import Counter
import hashlib
import json
from pathlib import Path
import re
import struct
import subprocess
import sys
import tempfile
from xml.etree import ElementTree as ET
from zipfile import ZipFile

ROOT = Path(__file__).resolve().parents[1]
MODEL = ROOT / "mechanical" / "v18"
SKETCH = ROOT / "firmware" / "ESP32S3_LHE7909_CTRL_OLED"


def require(ok, message):
    if not ok:
        raise ValueError(message)


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def firmware():
    expected = json.loads((ROOT / "guides" / "source-sha256.json").read_text(encoding="utf-8"))
    for path, hash_value in expected.items():
        require(digest(ROOT / path) == hash_value, "Source hash mismatch: " + path)
    require(len(list(SKETCH.glob("*.ino"))) == 1, "Expected a single Arduino sketch")
    definitions = (SKETCH / "pins.h").read_text(encoding="utf-8-sig")
    actual = {k: int(v) for k, v in re.findall(r"const int (\w+Pin)\s*=\s*(\d+);", definitions)}
    selected = {"drdyPin": 19, "misoPin": 20, "sckPin": 11, "csPin": 12, "startPin": 13,
                "mosiPin": 14, "resetPin": 21, "sw1Pin": 5, "sw2Pin": 41, "sw3Pin": 2, "sw4Pin": 1}
    require(all(actual.get(k) == v for k, v in selected.items()), "Mismatch in control board pins")
    print("PASS: handoff sketch, source files, pin map")


def model_data():
    for name, expected_objects in [("ECG12_V18.3mf", 3), ("ECG12_V18_ButtonsOnly.3mf", 1)]:
        with ZipFile(MODEL / name) as z:
            require(z.testzip() is None and sorted(z.namelist()) == sorted([
                "[Content_Types].xml", "_rels/.rels", "3D/3dmodel.model"
            ]), name + ": unexpected archive member or CRC failure")
            root = ET.fromstring(z.read("3D/3dmodel.model"))
        objects = root.findall(".//{*}object")
        require(root.get("unit") == "millimeter" and len(objects) == expected_objects, name)
        require(len(root.findall(".//{*}item")) == expected_objects, "Missing model on plate")
        for obj in objects:
            part = obj.get("name")
            require(part in {"Shell", "EdgeLid", "ButtonSet"}, "Unknown part")
            mesh = (MODEL / f"ECG12_V18_{part}.stl").read_bytes()
            pts = [tuple(float(v.get(k)) for k in "xyz") for v in obj.findall(".//{*}vertex")]
            faces = obj.findall(".//{*}triangle")
            n, = struct.unpack_from("<I", mesh, 80)
            require(n == len(faces) and 84 + 50 * n == len(mesh), part + ": STL size mismatch")
            edges = Counter()
            for i, t in enumerate(faces):
                a, b, c = [int(t.get(k)) for k in ("v1", "v2", "v3")]
                require(0 <= min(a, b, c) and max(a, b, c) < len(pts), "Vertex outside mesh")
                triangle = struct.pack("<9f", *pts[a], *pts[b], *pts[c])
                require(triangle == mesh[96 + i * 50:132 + i * 50], "Mesh mismatch")
                edges.update(((a, b), (b, c), (c, a)))
            require(all(count == 1 and edges[b, a] == 1 for (a, b), count in edges.items()),
                    part + ": unmatched or duplicate oriented edge")
    print("PASS: both 3MF plates and three archived STL meshes")


def run(*args):
    subprocess.run([sys.executable, "-B", *args], cwd=ROOT, check=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", type=Path, help="optional working directory for temporary replay files")
    args = parser.parse_args()
    firmware()
    model_data()
    run("hardware/read_eda.py")
    with tempfile.TemporaryDirectory(dir=args.out) as tmp:
        run("examples/replay.py", "--out", tmp)
        svg = ET.parse(Path(tmp) / "skx2000-preview.svg")
        require(len(svg.findall(".//{*}polyline")) == 12, "Incomplete waveform preview")
        run("mechanical/make_plate.py", "--out", tmp)
        for model in MODEL.glob("*.3mf"):
            with ZipFile(model) as src, ZipFile(Path(tmp) / model.name) as rebuilt:
                for member in src.namelist():
                    require(src.read(member) == rebuilt.read(member), "Rebuilt plate mismatch")
    print("PASS: offline checks completed without accessing hardware")


if __name__ == "__main__":
    main()

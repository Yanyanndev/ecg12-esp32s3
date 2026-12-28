"""Convert the supplied STL meshes to plain 3MF with no printer commands or profiles."""
from __future__ import annotations

import argparse
from pathlib import Path
import struct
from zipfile import ZipFile, ZipInfo, ZIP_DEFLATED
from xml.etree import ElementTree as ET

HERE = Path(__file__).resolve().parent
CONTENTS = """<?xml version="1.0" encoding="UTF-8"?>
<Types xmlns="http://schemas.openxmlformats.org/package/2006/content-types">
 <Default Extension="rels" ContentType="application/vnd.openxmlformats-package.relationships+xml"/>
 <Default Extension="model" ContentType="application/vnd.ms-package.3dmanufacturing-3dmodel+xml"/>
</Types>"""
RELATIONS = """<?xml version="1.0" encoding="UTF-8"?>
<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships">
 <Relationship Target="/3D/3dmodel.model" Id="rel1" Type="http://schemas.microsoft.com/3dmanufacturing/2013/01/3dmodel"/>
</Relationships>"""
CORE = "http://schemas.microsoft.com/3dmanufacturing/core/2015/02"

# Model coordinates in mm. These correspond to the orientation and placements
# used for the original 256 mm plate. The slicer can rearrange objects.
FULL = {
    "Shell": "1 0 0 0 1 0 0 0 1 114.27998 129.74998 0",
    "EdgeLid": "1 0 0 0 1 0 0 0 1 115.22998 90.30001 0",
    "ButtonSet": "0 -1 0 1 0 0 0 0 1 87.3 145.7992 0",
}
BUTTONS = {"ButtonSet": "1 0 0 0 1 0 0 0 1 110.485 117.49999 0"}


def read_stl(path):
    raw = path.read_bytes()
    faces, = struct.unpack_from("<I", raw, 80)
    if not faces or len(raw) != faces * 50 + 84:
        raise ValueError(f"{path.name} must be a binary STL")
    vertices = {}
    triangles = []
    for row in struct.iter_unpack("<12x9f2x", raw[84:]):
        triangle = tuple(vertices.setdefault(row[i:i+3], len(vertices)) for i in (0, 3, 6))
        if len(set(triangle)) != 3:
            raise ValueError("Degenerate STL triangle")
        triangles.append(triangle)
    return vertices, triangles


def plate(source, target, placements):
    model = ET.Element("model", unit="millimeter", xmlns=CORE)
    resources = ET.SubElement(model, "resources")
    build = ET.SubElement(model, "build")
    for n, (part, transform) in enumerate(placements.items(), 1):
        vertex_map, faces = read_stl(source / f"ECG12_V18_{part}.stl")
        obj = ET.SubElement(resources, "object", id=str(n), type="model", name=part)
        mesh = ET.SubElement(obj, "mesh")
        verts = ET.SubElement(mesh, "vertices")
        for xyz in vertex_map:
            ET.SubElement(verts, "vertex", {a: format(x, ".9g") for a, x in zip("xyz", xyz)})
        triangles = ET.SubElement(mesh, "triangles")
        for indices in faces:
            ET.SubElement(triangles, "triangle", dict(zip(("v1", "v2", "v3"), map(str, indices))))
        ET.SubElement(build, "item", objectid=str(n), transform=transform)
    target.parent.mkdir(exist_ok=True, parents=True)
    with ZipFile(target, "w") as archive:
        for name, value in [
            ("[Content_Types].xml", CONTENTS),
            ("_rels/.rels", RELATIONS),
            ("3D/3dmodel.model", ET.tostring(model, encoding="utf-8", xml_declaration=True)),
        ]:
            info = ZipInfo(name, (2026, 11, 25, 0, 0, 0))
            info.compress_type = ZIP_DEFLATED
            info.create_system = 3
            info.external_attr = 0o644 << 16
            archive.writestr(info, value)


def export(source, target):
    plate(source, target / "ECG12_V18.3mf", FULL)
    plate(source, target / "ECG12_V18_ButtonsOnly.3mf", BUTTONS)


if __name__ == "__main__":
    args = argparse.ArgumentParser(description=__doc__)
    args.add_argument("--source", type=Path, default=HERE / "v18")
    args.add_argument("--out", type=Path, default=HERE.parent / "build" / "mechanical")
    options = args.parse_args()
    export(options.source, options.out)

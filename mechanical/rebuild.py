"""Build the V18 shell, lid and square-contact keys from local dimensions.

X/Y are in mm relative to the 55 x 35 mm PCB. The case top faces the bed
in its STL. No desktop CAD, photos, machine profiles or original archive needed.
"""
from __future__ import annotations

import argparse
import json
from pathlib import Path
import struct

import manifold3d as cad
import numpy as np

from make_plate import HERE, export, read_stl

PCB_W, PCB_H = 55.0, 35.0
TOP, CEILING, BOTTOM, LID_TOP = 21.6, 20.4, -2.4, -0.8
# USB, power, TF, signal and antenna keep-outs were measured for the dual PCBs.
PORTS = {
    "USB-C": (22.378, 31.978, 10.12, 13.92),
    "SW1": (4.439, 10.039, 9.55, 12.55),
    "TF": (8.255, 26.162, 11.7, 13.732),
    "AFE": (1.8585, 29.6715, 3.8, 7.102),
    "ESP32_antenna": (30.61, 50.803, 15.0, 17.54),
}
KEYS = json.loads((HERE / "v18" / "dimensions.json").read_text(encoding="utf-8"))


def box(x0, x1, y0, y1, z0, z1):
    return cad.Manifold.cube((x1-x0, y1-y0, z1-z0)).translate((x0, y0, z0))


def rounded(x0, x1, y0, y1, z0, z1, radius):
    rect = cad.CrossSection.square((x1-x0-2*radius, y1-y0-2*radius))
    return (rect.offset(radius, cad.JoinType.Round, circular_segments=64)
            .extrude(z1-z0).translate((x0+radius, y0+radius, z0)))


def together(parts):
    return cad.Manifold.batch_boolean(list(parts), cad.OpType.Add)


def cylinder(r, low, high, end=None):
    return cad.Manifold.cylinder(high-low, r, r if end is None else end, circular_segments=48).translate((0, 0, low))


def reflect_y(part):
    return part.mirror((0, 1, 0)).translate((0, PCB_H, 0))


def case_parts():
    shell = rounded(-1.7, 56.7, -1.7, 36.7, BOTTOM, TOP, 2.5)
    shell -= rounded(-0.50, 55.50, -0.50, 35.50, BOTTOM-0.10, CEILING, 1.30)
    shell -= rounded(-0.92, 55.92, -0.92, 35.92, BOTTOM-0.10, LID_TOP+0.045, 1.72)
    for name, (a, b, low, high) in PORTS.items():
        if name == "AFE":
            middle = (a+b)/2
            shell -= box(-4, 0, middle-13.3, middle+13.3, BOTTOM-0.1, high+0.6)
        elif name in ("USB-C", "SW1"):
            shell -= box(55.4, 55.97, a-0.35, b+0.35, BOTTOM-0.1, high-0.25)
            shell -= box(55.4, 57, a, b, low, high)
        else:
            shell -= box(PCB_W-b, PCB_W-a, -4, -0.35, low, high)

    # The two measured OLED profiles are in the original reference coordinates.
    contours = json.loads((HERE / "window-profiles.json").read_text(encoding="utf-8"))
    apertures = []
    for side, z0, z1 in (("inside", CEILING-0.05, 21.35), ("outside", 21.3, TOP+0.05)):
        section = cad.CrossSection([np.asarray(contours[side], dtype=float)])
        apertures.append(section.extrude(z1-z0).translate((0, 3, z0)))
    shell -= together(apertures)

    base = rounded(-0.75, 55.75, -0.75, 35.75, BOTTOM, LID_TOP, 1.55)
    bumps, sockets = [], []
    for x in (9.2, 18.35, 27.5, 36.65, 45.8):
        def catch(y, radii):
            return (cad.Manifold.sphere(1, circular_segments=32)
                    .scale(radii).translate((x, y, (BOTTOM+LID_TOP)/2)))
        bump = catch(-1.10, (3.16, 0.68, 0.52)) ^ box(x-3.3, x+3.3, -1.55, -0.35, BOTTOM, LID_TOP)
        socket = catch(-1.07, (3.52, 0.85, 0.64))
        bumps += [bump, reflect_y(bump)]
        sockets += [socket, reflect_y(socket)]
    shell += together(bumps)
    lid = base - together(sockets)
    if (shell ^ lid).volume() > 1e-6:
        raise ValueError("Lid interference")
    return shell.rotate((180, 0, 0)).translate((0, PCB_H, TOP)), lid.translate((0, 0, -BOTTOM))


def cap(length):
    r = KEYS["cap_head_mm"]/2
    shoulder = KEYS["shoulder_mm"]/2
    side = KEYS["tip_side_mm"]
    return together([
        cylinder(1.51, 0, 0.16, r),
        cylinder(r, 0.16, 1.78),
        cylinder(r, 1.78, 2.46, shoulder),
        cylinder(shoulder, 2.46, 2.98),
        box(-side/2, side/2, -side/2, side/2, 2.97, length),
    ])


def buttons():
    pieces = []
    for row, length in enumerate(KEYS["height_options_mm"]):
        y = 10.5*row
        pieces.extend(cap(length).translate((9.0*i, y, 0)) for i in range(6))
        # One, two or three raised strokes beside the rows identify cap lengths.
        marker = box(-12.25, -7.25, y-2, y+2, 0, 0.65)
        for tick in range(row+1):
            x = -11.5+1.6*tick
            marker += box(x, x+0.82, y-1.325, y+1.325, 0.57, 1.17)
        pieces.append(marker)
    return together(pieces)


def guides(shell):
    xy = [(x, PCB_H-y) for x, y in KEYS["buttons_mm"].values()]
    tool = cylinder(KEYS["diameter_mm"]/2, -0.12, 1.32)
    shell -= together(tool.translate((x, y, 0)) for x, y in xy)
    for x, y in xy:
        for length in KEYS["height_options_mm"]:
            button = cap(length)
            for stroke in (0, KEYS["modeled_push_mm"]):
                z = KEYS["nominal_face_to_switch_mm"] - length + stroke
                if (shell ^ button.translate((x, y, z))).volume() > 1e-6:
                    raise ValueError("Button interference")
    return shell


def write_stl(solid, path):
    mesh = solid.to_mesh()
    with path.open("wb") as stream:
        stream.write(b"ECG12 V18, millimeters".ljust(80, b" "))
        stream.write(struct.pack("<I", len(mesh.tri_verts)))
        for indices in mesh.tri_verts:
            points = mesh.vert_properties[indices, :3]
            normal = np.cross(points[1]-points[0], points[2]-points[0])
            length = np.linalg.norm(normal)
            if not length:
                raise ValueError("Degenerate triangle")
            stream.write(struct.pack("<12fH", *(normal/length), *points.flatten(), 0))


def read_part(path):
    xyz, faces = read_stl(path)
    mesh = cad.Mesh(np.asarray(list(xyz), np.float32), np.asarray(faces, np.uint32))
    return cad.Manifold(mesh)


def make(directory, check):
    directory.mkdir(exist_ok=True, parents=True)
    body, lid = case_parts()
    for name, part, count in (("Shell", guides(body), 1), ("EdgeLid", lid, 1), ("ButtonSet", buttons(), 21)):
        if part.status() != cad.Error.NoError or len(part.decompose()) != count:
            raise ValueError(f"{name}: invalid mesh or wrong number of solids")
        path = directory / f"ECG12_V18_{name}.stl"
        write_stl(part, path)
        regenerated = read_part(path)
        print(f"{name}: {regenerated.num_tri()} triangles, {regenerated.volume():.5f} mm^3")
        if check:
            reference = read_part(HERE / "v18" / path.name)
            if not np.allclose(reference.bounding_box(), regenerated.bounding_box(), rtol=0, atol=0.001):
                raise ValueError("Bounding box mismatch")
            delta = (regenerated - reference).volume() + (reference - regenerated).volume()
            print(f"  symmetric difference {delta:.8f} mm^3")
            if delta > 0.02:
                raise ValueError("Mesh differs from the archived V18 geometry")
    export(directory, directory)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", type=Path, default=HERE.parent / "build" / "mechanical")
    parser.add_argument("--check", action="store_true", help="compare against the archived V18 meshes")
    args = parser.parse_args()
    if args.out.resolve() == (HERE / "v18").resolve():
        parser.error("Choose a separate output folder")
    make(args.out, args.check)

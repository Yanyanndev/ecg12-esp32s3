"""Read the bundled JLCEDA Pro project and compare the two connector net lists."""
from __future__ import annotations

import argparse
from collections import defaultdict
import hashlib
import json
from pathlib import Path
import re
from zipfile import ZipFile

HERE = Path(__file__).resolve().parent
PROJECT = HERE / "ECG12-ESP32.epro2"
INVENTORY = HERE / "component-map.json"


def records(doc, kind):
    return [(h["id"], data) for h, data in doc if h["type"] == kind and data is not None]


def model(path):
    with ZipFile(path) as z:
        if z.testzip() is not None:
            raise ValueError("Failed project archive CRC")
        project = json.loads(z.read("project2.json"))
        name, = [n for n in z.namelist() if n.endswith(".epru")]
        source = z.read(name).decode("utf-8-sig")
    docs = {}
    for line in source.splitlines():
        if not line:
            continue
        head, data = line.split("||", 1)
        h = json.loads(head)
        v = json.loads(data.removesuffix("|") or "null")
        if h["type"] == "DOCHEAD":
            doc = []
            if v["uuid"] in docs:
                raise ValueError("Duplicate document")
            docs[v["uuid"]] = doc
        doc.append((h, v))
    return project["editorVersion"], docs


def meta(doc):
    row, = records(doc, "META")
    return row[1]


def kind(doc):
    return doc[0][1]["docType"]


def order(value):
    return [int(t) if t.isdigit() else t for t in re.split(r"(\d+)", str(value))]


def indexed(doc):
    tags = defaultdict(dict)
    for _, attr in records(doc, "ATTR"):
        tags[attr["parentId"]][attr["key"]] = attr["value"]
    result = {}
    for cid, data in records(doc, "COMPONENT"):
        combined = {**data.get("attrs", {}), **tags[cid]}
        name = combined.get("Designator")
        if name and name not in ("?", "*"):
            if name in result:
                raise ValueError("Duplicate designator " + name)
            result[name] = (cid, data, combined)
    return result


def describe(attrs, docs):
    if not attrs:
        return None
    device = meta(docs[attrs["Device"]])
    values = {**device.get("attributes", {}), **attrs}
    footprint = values.get("Footprint")
    return {
        "value": values.get("Value") or None,
        "manufacturer_part": values.get("Manufacturer Part") or None,
        "library_title": device["title"],
        "footprint": meta(docs[footprint])["title"] if footprint in docs else None,
    }


def extract():
    editor, docs = model(PROJECT)
    boards = {}
    for pcb in (d for d in docs.values() if kind(d) == "PCB"):
        parent = meta(pcb)["board"]
        name = meta(docs[parent])["title"]
        schematic, = [uid for uid, d in docs.items() if kind(d) == "SCH" and meta(d)["board"] == parent]
        sheet, = [d for d in docs.values() if kind(d) == "SCH_PAGE" and meta(d)["schematic"] == schematic]
        pins = defaultdict(list)
        for tag, attrs in records(pcb, "PAD_NET"):
            _, cid, number, pad = json.loads(tag)
            pins[cid].append({"pin": number, "pad": pad, "net": attrs["padNet"] or None})
        schematic_parts = indexed(sheet)
        parts = indexed(pcb)
        built = {}
        for designator in sorted(parts, key=order):
            cid, data, tags = parts[designator]
            symbol = schematic_parts.get(designator, (None, None, None))[2]
            built[designator] = {
                "schematic": describe(symbol, docs),
                "pcb": describe(tags, docs),
                "placement_mil": {
                    "x": data["x"], "y": data["y"], "rotation_deg": data["angle"], "layer": data["layerId"]
                },
                "pads": sorted(pins[cid], key=lambda item: (order(item["pin"]), order(item["pad"]))),
            }
        if sum(len(c["pads"]) for c in built.values()) != len(records(pcb, "PAD_NET")):
            raise ValueError("Unlinked active pad records")
        boards[name] = {
            "pcb": meta(pcb)["title"],
            "schematic": meta(docs[schematic])["title"],
            "schematic_only": sorted(schematic_parts.keys() - parts.keys(), key=order),
            "components": built,
        }
    return {
        "project": PROJECT.name,
        "sha256": hashlib.sha256(PROJECT.read_bytes()).hexdigest(),
        "editorVersion": editor,
        "boards": boards,
    }


def check(data):
    ctrl = data["boards"]["CTRL"]["components"]
    afe = data["boards"]["AFE_ache"]["components"]
    if (len(ctrl), len(afe)) != (58, 57):
        raise ValueError("Unexpected board population")

    def connection(component):
        return {p["pin"]: p["net"] for p in component["pads"]}

    shared = ["LDO_INPUT", "DGND", "DRDY", "MISO", "SCLK", "CS", "START", "MOSI", "RESET", "DGND"]
    h3 = ["BIAS_ELEC"] + [f"ELECTRODE{i}" for i in range(8, 0, -1)] + ["REF_ELEC"]
    for part, nets in ((ctrl["H2"], shared), (afe["J2"], shared), (afe["H3"], h3)):
        if connection(part) != {str(i): net for i, net in enumerate(nets, 1)}:
            raise ValueError("Connector nets disagree")
    for view in ("schematic", "pcb"):
        if afe["U8"][view]["manufacturer_part"] != "LHE7909":
            raise ValueError("Check amplifier part number")
    if [connection(ctrl["U4"])[i] for i in ("4", "5", "6")] != ["SDIO_DATA3", "SW1", "SDIO_DATA2"]:
        raise ValueError("This is not the expected control board revision")
    for name, board in data["boards"].items():
        parts = board["components"]
        pads = sum(len(c["pads"]) for c in parts.values())
        print(f"{name} / {board['pcb']}: {len(parts)} components, {pads} active pad records")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", type=Path, help="write inventory to a new JSON file")
    args = parser.parse_args()
    data = extract()
    check(data)
    if args.out is None:
        if json.loads(INVENTORY.read_text(encoding="utf-8")) != data:
            raise ValueError("The checked-in inventory differs from the project")
        print("PASS: inventory, H2-J2, H3, U4, U8")
    else:
        with args.out.open("x", encoding="utf-8", newline="\n") as out:
            json.dump(data, out, indent=2, ensure_ascii=False)
            out.write("\n")


if __name__ == "__main__":
    main()

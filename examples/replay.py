"""Decode the archived simulator sample offline. Python 3.10+, standard library only."""
from __future__ import annotations

import argparse
import csv
import hashlib
import math
from pathlib import Path
from statistics import mean

HERE = Path(__file__).resolve().parent
INPUT = HERE / "skx2000-250sps.csv"
LEADS = ("I", "II", "III", "aVR", "aVL", "aVF", "V1", "V2", "V3", "V4", "V5", "V6")
SPS = 250


def decode(packet):
    if len(packet) != 28 or packet[:2] != b"\xab\xcd" or packet[-2:] != b"\xdc\xba":
        raise ValueError("Invalid sample frame")
    return tuple(int.from_bytes(packet[k:k+3], "little", signed=True) for k in range(2, 26, 3))


def encode(raw):
    if len(raw) != 8:
        raise ValueError("Eight channels required")
    return b"\xab\xcd" + b"".join(int(v).to_bytes(3, "little", signed=True) for v in raw) + b"\xdc\xba"


def derive(raw):
    # A rail value invalidates just the leads that depend on it.
    i, ii, *chest = (math.nan if word in (-8388608, 8388607) else word for word in raw)
    reference = (i+ii)/3.0
    return (i, ii, ii-i, -(i+ii)/2, i-ii/2, ii-i/2, *(v-reference for v in chest))


def samples():
    with INPUT.open(encoding="utf-8-sig", newline="") as f:
        rows = csv.reader(f)
        if next(rows) != ["sample_index"] + [f"CH{i}_raw" for i in range(1, 9)]:
            raise ValueError("Expected the supplied eight-channel CSV file")
        for n, row in enumerate(rows):
            if row[0] != str(n):
                raise ValueError(f"Nonconsecutive sample {n}")
            raw = tuple(map(int, row[1:]))
            recovered = decode(encode(raw))
            if recovered != raw:
                raise ValueError("Signed frame round trip failed")
            yield derive(recovered)


def plot(data, destination):
    # Same 1,500-frame span as the website. Equal scale and separate means per lead.
    values = list(zip(*data[:6*SPS]))
    centered = [[s-mean_y for s in y] for y in values for mean_y in [mean(y)]]
    scale = 35 / max(abs(s) for channel in centered for s in channel)
    svg = [
        '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 1280 723" role="img">',
        '<title>ECG12 · SKX-2000 simulator · 12 derived leads</title>',
        '<rect width="1280" height="723" fill="#f8f7f3"/>',
        '<g fill="#20231f" font-family="Arial, sans-serif">',
        '<text x="44" y="56" font-size="31" font-weight="bold">ECG12   /   SKX-2000</text>',
        '<text x="1236" y="55" font-size="18" text-anchor="end">8 channels   ·   250 SPS   ·   6 s per lead</text>',
        '<path d="M44 82H1236M44 640H1236" stroke="#c9cac4"/>',
    ]
    for k, (label, series) in enumerate(zip(LEADS, centered)):
        x, y = 98+600*(k//6), 138+88*(k%6)
        svg.append(f'<text x="{x-54}" y="{y+6}" font-size="19">{label}</text>')
        svg.append(f'<path d="M{x} {y}h538" stroke="#d7d8cf"/>')
        for j in range(7):
            svg.append(f'<path d="M{x+j*538/6:.1f} {y-38}v76" stroke="#e7e5dc"/>')
        points = " ".join(f"{x+i*538/(6*SPS):.2f},{y-s*scale:.2f}" for i, s in enumerate(series))
        svg.append(f'<polyline points="{points}" stroke="#276657" fill="none" stroke-width="1.5"/>')
    svg.append('<text x="44" y="687" font-size="18">Historical simulator fixture   ·   Relative ADC counts, mean removed for display   ·   No clinical calibration</text></g></svg>')
    destination.write_text("\n".join(svg)+"\n", encoding="utf-8")


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("--out", type=Path, default=HERE.parent / "build" / "examples")
    args = cli.parse_args()
    extreme = (-8388608, 8388607, 0, 1, -1, 404, -202, 73)
    if decode(encode(extreme)) != extreme or not math.isnan(derive(extreme)[6]):
        raise ValueError("Signed decoding or saturation check failed")
    test = derive((3, 6, 10, 11, 12, 13, 14, 15))
    if test != (3, 6, 3, -4.5, 0, 4.5, 7, 8, 9, 10, 11, 12):
        raise ValueError("Lead derivation mismatch")
    data = list(samples())
    if len(data) != 1502 or data[0][:3] != (-117451, 652807, 770258):
        raise ValueError("Unexpected simulator data")
    if not all(math.isfinite(v) for row in data for v in row):
        raise ValueError("This archived fixture should not contain clipped leads")
    args.out.mkdir(exist_ok=True, parents=True)
    with (args.out / "derived-counts.csv").open("w", encoding="utf-8", newline="") as f:
        writer = csv.writer(f, lineterminator="\n")
        writer.writerow(("sample_index", "nominal_s", *LEADS))
        for n, leads in enumerate(data):
            writer.writerow((n, f"{n/SPS:.3f}", *(f"{v:.6f}" for v in leads)))
    plot(data, args.out / "skx2000-preview.svg")
    print("PASS: 1502 eight-channel sample frames, signed 24-bit decoding, 12 leads")
    print("Input SHA-256", hashlib.sha256(INPUT.read_bytes()).hexdigest())
    print("CSV and SVG:", args.out)


if __name__ == "__main__":
    main()

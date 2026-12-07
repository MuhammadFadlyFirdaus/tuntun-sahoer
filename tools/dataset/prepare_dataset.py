#!/usr/bin/env python3
"""Build the 4-class Edge Impulse dataset for Tuntun Sahoer.

Classes: human, stairs_up, stairs_down, clear.

Sources (Roboflow exports in **COCO JSON** format, downloaded by you from Roboflow Universe):
  --human   hanyang-university-q2flw/-indoor-person        (person boxes)
  --stairs  escalatorstairsdetection/escalator-stairs      (upstair / downstair / escalator)
  --clear   sidewalk/sidewalk-segmentation                 (scene classes; images with people/stairs dropped)
  --esp32   photos taken with the ESP32-CAM, named <class>.<anything>.jpg
            (the web debugger's "Collect training photos" buttons produce exactly this)

What it does:
  1. Picks candidates per class (filters below), 2. balances every class to --per-class images,
  3. puts real ESP32-CAM photos first (target >= --min-real of each class),
  4. splits 80/20 per class *and* per source (so the test set also has real photos),
  5. copies files to OUT/training and OUT/testing as <class>.<source>_<n>.<ext>
     (the Edge Impulse uploader takes the label from the part before the first dot),
  6. writes OUT/manifest.csv and OUT/report.md (counts + warnings + manual review list).

Example:
  python3 -I tools/dataset/prepare_dataset.py --human ~/dl/indoor-person --stairs ~/dl/escalator-stairs \\
      --clear ~/dl/sidewalk-segmentation --esp32 ~/dl/esp32-photos --out ~/dl/tuntun-dataset
  edge-impulse-uploader --category training ~/dl/tuntun-dataset/training/*
  edge-impulse-uploader --category testing  ~/dl/tuntun-dataset/testing/*
"""
import argparse
import csv
import json
import math
import os
import random
import shutil
import sys

CLASSES = ["human", "stairs_up", "stairs_down", "clear"]
IMAGE_EXTS = {".jpg", ".jpeg", ".png", ".bmp", ".webp"}
DEFAULT_CLEAR_EXCLUDE = ["person", "people", "pedestrian", "human", "rider", "stair", "step"]


# ---------------------------------------------------------------- COCO helpers

def _coco_files(root):
    for dirpath, _, files in os.walk(root):
        for f in files:
            if f.endswith(".json") and "annotations" in f:
                yield os.path.join(dirpath, f)


def _load_coco(root):
    """Yields (image_path, image_height, [(category_name_lower, bbox_height), ...]) for every image."""
    for path in sorted(_coco_files(root)):
        with open(path) as f:
            coco = json.load(f)
        base = os.path.dirname(path)
        cats = {c["id"]: c["name"].strip().lower() for c in coco.get("categories", [])}
        anns = {}
        for a in coco.get("annotations", []):
            bbox = a.get("bbox") or [0, 0, 0, 0]
            anns.setdefault(a["image_id"], []).append((cats.get(a["category_id"], ""), float(bbox[3])))
        for img in coco.get("images", []):
            p = os.path.join(base, img["file_name"])
            if os.path.exists(p):
                yield p, float(img.get("height") or 0), anns.get(img["id"], [])


def human_candidates(root, min_h=0.35, max_h=0.95):
    """Images with at least one person whose box height is min_h..max_h of the image height.
    Box height is a proxy for distance: ~0.35-0.95 of the frame is roughly 1-3 m for a standing
    person seen from chest height. Eye/chest-level viewpoint still needs a manual look (see report)."""
    out = []
    for p, h, anns in _load_coco(root):
        if h <= 0:
            continue
        if any(("person" in n or "people" in n or "human" in n) and min_h <= bh / h <= max_h for n, bh in anns):
            out.append(p)
    return out


def stairs_candidates(root):
    """(up, down): images that contain only up-stairs (or only down-stairs) and no escalator."""
    up, down = [], []
    for p, _, anns in _load_coco(root):
        names = {n for n, _ in anns}
        has_esc = any("escalator" in n for n in names)
        has_up = any("up" in n and "escalator" not in n for n in names)
        has_down = any("down" in n and "escalator" not in n for n in names)
        if has_esc or has_up == has_down:
            continue
        (up if has_up else down).append(p)
    return up, down


def clear_candidates(root, exclude=DEFAULT_CLEAR_EXCLUDE):
    """Scene images with no excluded category (people, stairs) anywhere in them."""
    out = []
    for p, _, anns in _load_coco(root):
        if any(any(x in n for x in exclude) for n, _ in anns):
            continue
        out.append(p)
    return out


def esp32_photos(root):
    """{class: [paths]} from files named <class>.<anything>.<ext> or folders named <class>/."""
    got = {c: [] for c in CLASSES}
    for dirpath, _, files in os.walk(root):
        folder = os.path.basename(dirpath)
        for f in sorted(files):
            ext = os.path.splitext(f)[1].lower()
            if ext not in IMAGE_EXTS:
                continue
            label = f.split(".")[0] if "." in f[: -len(ext)] else (folder if folder in CLASSES else "")
            if label in got:
                got[label].append(os.path.join(dirpath, f))
    return got


# ---------------------------------------------------------------- planning

def make_plan(web, real, per_class=280, min_real=0.2, test_split=0.2, seed=1):
    """web/real: {class: [paths]}. Returns (rows, warnings). Rows: label, source, split, src, name."""
    rng = random.Random(seed)
    rows, warnings = [], []
    for c in CLASSES:
        r = sorted(real.get(c, []))
        w = sorted(web.get(c, []))
        rng.shuffle(r)
        rng.shuffle(w)
        r = r[:per_class]
        w = w[: max(0, per_class - len(r))]
        total = len(r) + len(w)
        if total < 250:
            warnings.append(f"{c}: only {total} images (fewer than 250); collect more")
        if total and len(r) / total < min_real:
            need = math.ceil(min_real * total) - len(r)
            warnings.append(f"{c}: {len(r)} ESP32-CAM photos ({len(r) * 100 // total}%), "
                            f"below {int(min_real * 100)}%; take about {need} more with the device")
        for source, items in (("esp32", r), ("web", w)):
            n_test = round(len(items) * test_split)
            for i, src in enumerate(items):
                split = "testing" if i < n_test else "training"
                ext = os.path.splitext(src)[1].lower() or ".jpg"
                rows.append({"label": c, "source": source, "split": split, "src": src,
                             "name": f"{c}.{source}_{i:04d}{ext}"})
    return rows, warnings


# ---------------------------------------------------------------- output

def write_out(rows, warnings, out, review):
    for split in ("training", "testing"):
        os.makedirs(os.path.join(out, split), exist_ok=True)
    for r in rows:
        shutil.copy2(r["src"], os.path.join(out, r["split"], r["name"]))
    with open(os.path.join(out, "manifest.csv"), "w", newline="") as f:
        wr = csv.DictWriter(f, fieldnames=["split", "label", "source", "name", "src"])
        wr.writeheader()
        for r in rows:
            wr.writerow({k: r[k] for k in wr.fieldnames})
    lines = ["# Tuntun Sahoer dataset report", "", "| class | training | testing | ESP32-CAM share |", "|---|---|---|---|"]
    for c in CLASSES:
        cr = [r for r in rows if r["label"] == c]
        tr = sum(r["split"] == "training" for r in cr)
        te = len(cr) - tr
        real = sum(r["source"] == "esp32" for r in cr)
        lines.append(f"| {c} | {tr} | {te} | {real}/{len(cr)} ({real * 100 // max(1, len(cr))}%) |")
    lines += ["", "## Warnings", ""] + ([f"- {w}" for w in warnings] or ["- none"])
    lines += ["", "## Check by eye before uploading", "",
              "- `human`: keep only eye/chest-level views of people 1-3 m away; delete top-down CCTV angles and crowds far away.",
              "- `stairs_up` / `stairs_down`: delete anything with an escalator, ramps, or where the direction is unclear.",
              "- `clear`: delete any frame with a person, stairs, or a kerb drop in the centre.",
              f"- {len(review)} human images in the output came from the Roboflow set and need this check."]
    with open(os.path.join(out, "report.md"), "w") as f:
        f.write("\n".join(lines) + "\n")


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--human", help="Roboflow indoor-person export (COCO JSON)")
    ap.add_argument("--stairs", help="Roboflow escalator-stairs export (COCO JSON)")
    ap.add_argument("--clear", help="Roboflow sidewalk-segmentation export (COCO JSON)")
    ap.add_argument("--esp32", help="folder of ESP32-CAM photos named <class>.<anything>.jpg")
    ap.add_argument("--out", required=True)
    ap.add_argument("--per-class", type=int, default=280)
    ap.add_argument("--min-real", type=float, default=0.25, help="target share of ESP32-CAM photos per class")
    ap.add_argument("--test-split", type=float, default=0.2)
    ap.add_argument("--human-min-height", type=float, default=0.35)
    ap.add_argument("--human-max-height", type=float, default=0.95)
    ap.add_argument("--clear-exclude", default=",".join(DEFAULT_CLEAR_EXCLUDE))
    ap.add_argument("--seed", type=int, default=1)
    a = ap.parse_args(argv)

    web = {c: [] for c in CLASSES}
    if a.human:
        web["human"] = human_candidates(a.human, a.human_min_height, a.human_max_height)
    if a.stairs:
        web["stairs_up"], web["stairs_down"] = stairs_candidates(a.stairs)
    if a.clear:
        web["clear"] = clear_candidates(a.clear, [x.strip().lower() for x in a.clear_exclude.split(",") if x.strip()])
    real = esp32_photos(a.esp32) if a.esp32 else {c: [] for c in CLASSES}
    for c in CLASSES:
        print(f"{c:12s} candidates: {len(web[c]):5d} web, {len(real[c]):4d} ESP32-CAM")

    rows, warnings = make_plan(web, real, a.per_class, a.min_real, a.test_split, a.seed)
    review = [r for r in rows if r["label"] == "human" and r["source"] == "web"]
    write_out(rows, warnings, a.out, review)
    for w in warnings:
        print("WARNING:", w)
    print(f"Wrote {len(rows)} images to {a.out} (see report.md)")
    return 0


if __name__ == "__main__":
    sys.exit(main())

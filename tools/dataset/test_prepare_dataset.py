"""Tests for prepare_dataset.py. Run: python3 -I -m unittest discover -s tools/dataset -v"""
import json
import os
import sys
import tempfile
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import prepare_dataset as pd  # noqa: E402


def make_coco(root, categories, images):
    """images: list of (file_name, height, [(category_name, bbox_h), ...])"""
    os.makedirs(root, exist_ok=True)
    cats = [{"id": i + 1, "name": n} for i, n in enumerate(categories)]
    cid = {c["name"]: c["id"] for c in cats}
    coco = {"categories": cats, "images": [], "annotations": []}
    aid = 1
    for i, (fn, h, anns) in enumerate(images):
        coco["images"].append({"id": i + 1, "file_name": fn, "width": h, "height": h})
        with open(os.path.join(root, fn), "wb") as f:
            f.write(b"\xff\xd8fake" + fn.encode())
        for name, bh in anns:
            coco["annotations"].append({"id": aid, "image_id": i + 1, "category_id": cid[name], "bbox": [0, 0, 10, bh]})
            aid += 1
    with open(os.path.join(root, "_annotations.coco.json"), "w") as f:
        json.dump(coco, f)


class Candidates(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.mkdtemp()

    def test_stairs_split_and_escalators_dropped(self):
        d = os.path.join(self.tmp, "stairs", "train")
        make_coco(d, ["upstair", "downstair", "escalator"], [
            ("u1.jpg", 100, [("upstair", 50)]),
            ("u2.jpg", 100, [("upstair", 50), ("escalator", 40)]),   # escalator -> dropped
            ("d1.jpg", 100, [("downstair", 50)]),
            ("ud.jpg", 100, [("upstair", 50), ("downstair", 50)]),   # ambiguous -> dropped
            ("e1.jpg", 100, [("escalator", 80)]),
        ])
        up, down = pd.stairs_candidates(os.path.join(self.tmp, "stairs"))
        self.assertEqual(["u1.jpg"], sorted(os.path.basename(p) for p in up))
        self.assertEqual(["d1.jpg"], sorted(os.path.basename(p) for p in down))

    def test_human_kept_only_at_close_mid_range(self):
        d = os.path.join(self.tmp, "human")
        make_coco(d, ["person"], [
            ("near.jpg", 100, [("person", 60)]),   # 0.60 of height: ~1-3 m
            ("far.jpg", 100, [("person", 15)]),    # tiny: far away
            ("huge.jpg", 100, [("person", 99)]),   # fills frame: too close / cropped
            ("none.jpg", 100, []),
        ])
        got = pd.human_candidates(d, min_h=0.35, max_h=0.95)
        self.assertEqual(["near.jpg"], [os.path.basename(p) for p in got])

    def test_clear_excludes_people_and_stairs(self):
        d = os.path.join(self.tmp, "clear")
        make_coco(d, ["sidewalk", "road", "person", "stairs"], [
            ("ok.jpg", 100, [("sidewalk", 50), ("road", 30)]),
            ("p.jpg", 100, [("sidewalk", 50), ("person", 30)]),
            ("s.jpg", 100, [("stairs", 30)]),
        ])
        got = pd.clear_candidates(d, exclude=pd.DEFAULT_CLEAR_EXCLUDE)
        self.assertEqual(["ok.jpg"], [os.path.basename(p) for p in got])

    def test_esp32_photos_by_filename_prefix(self):
        d = os.path.join(self.tmp, "esp")
        os.makedirs(d)
        for n in ["human.1.jpg", "stairs_down.2.jpg", "clear.3.jpg", "junk.jpg", "stairs_up.4.JPG"]:
            open(os.path.join(d, n), "wb").close()
        got = pd.esp32_photos(d)
        self.assertEqual(1, len(got["human"]))
        self.assertEqual(1, len(got["stairs_up"]))
        self.assertEqual(1, len(got["stairs_down"]))
        self.assertEqual(1, len(got["clear"]))


class Plan(unittest.TestCase):
    def test_balance_real_ratio_and_stratified_split(self):
        real = {c: [f"/r/{c}{i}.jpg" for i in range(60)] for c in pd.CLASSES}
        web = {c: [f"/w/{c}{i}.jpg" for i in range(500)] for c in pd.CLASSES}
        plan, warnings = pd.make_plan(web, real, per_class=250, min_real=0.2, test_split=0.2, seed=1)
        self.assertEqual([], warnings)
        for c in pd.CLASSES:
            rows = [r for r in plan if r["label"] == c]
            self.assertEqual(250, len(rows))
            self.assertEqual(60, sum(r["source"] == "esp32" for r in rows))
            test = [r for r in rows if r["split"] == "testing"]
            self.assertEqual(50, len(test))
            self.assertEqual(12, sum(r["source"] == "esp32" for r in test))  # real photos in the test set too

    def test_warns_when_too_few_real_or_total(self):
        real = {c: [] for c in pd.CLASSES}
        real["human"] = ["/r/h.jpg"]
        web = {c: [f"/w/{c}{i}.jpg" for i in range(100)] for c in pd.CLASSES}
        plan, warnings = pd.make_plan(web, real, per_class=280, min_real=0.2, test_split=0.2, seed=1)
        text = " ".join(warnings)
        self.assertIn("human", text)
        self.assertIn("ESP32-CAM", text)
        self.assertIn("fewer than 250", text)

    def test_names_are_edge_impulse_labels(self):
        real = {c: ["/r/a.jpg"] for c in pd.CLASSES}
        web = {c: ["/w/b.png"] for c in pd.CLASSES}
        plan, _ = pd.make_plan(web, real, per_class=2, min_real=0.2, test_split=0.5, seed=1)
        for r in plan:
            self.assertTrue(r["name"].startswith(r["label"] + "."), r["name"])
            self.assertEqual(os.path.splitext(r["src"])[1].lower(), os.path.splitext(r["name"])[1])

    def test_deterministic(self):
        real = {c: [f"/r/{c}{i}.jpg" for i in range(10)] for c in pd.CLASSES}
        web = {c: [f"/w/{c}{i}.jpg" for i in range(200)] for c in pd.CLASSES}
        a, _ = pd.make_plan(web, real, per_class=50, min_real=0.2, test_split=0.2, seed=7)
        b, _ = pd.make_plan(web, real, per_class=50, min_real=0.2, test_split=0.2, seed=7)
        self.assertEqual(a, b)


if __name__ == "__main__":
    unittest.main()

import sys
import tempfile
import unittest
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parent))
from compare_gta2_replay import compare_frame, compare_ticks, read_ticks, main

LINE = "{t} ped 10 20 30 car - heading 5 cash 0 actions {a} rand {r:08X}"


def session(root, name, ticks, frame=None):
    d = Path(root) / name
    (d / "presented").mkdir(parents=True)
    (d / "ticks.log").write_text("\n".join(ticks) + "\n")
    if frame is not None:
        w, h, px = frame
        (d / "presented" / "tick00010.ppm").write_bytes(b"P6\n%d %d\n255\n" % (w, h) + bytes(px))
    return d


class ReplayCompare(unittest.TestCase):
    def test_identical_runs(self):
        with tempfile.TemporaryDirectory() as tmp:
            ticks = [LINE.format(t=t, a=0, r=t * 7) for t in range(50)]
            px = [t % 251 for t in range(64 * 48 * 3)]
            a = session(tmp, "a", ticks, (64, 48, px))
            b = session(tmp, "b", ticks, (64, 48, px))
            self.assertEqual(main([str(a), str(b)]), 0)
            self.assertTrue(compare_frame(a / "presented/tick00010.ppm", b / "presented/tick00010.ppm")["identical"])

    def test_first_divergence_and_cut_line(self):
        a = {t: "s %d" % t for t in range(10)}
        b = dict(a)
        b[6] = "other"
        r = compare_ticks(a, b)
        self.assertEqual((r["differing_ticks"], r["first_differing_tick"]), (1, 6))
        with tempfile.TemporaryDirectory() as tmp:
            p = Path(tmp) / "t.log"
            p.write_text(LINE.format(t=1, a=0, r=5) + "\n" + "2 ped 10 20 30 car - heading 5 cash 0 acti")
            self.assertEqual(list(read_ticks(p)), [1])

    def test_rand_difference_fails(self):
        with tempfile.TemporaryDirectory() as tmp:
            a = session(tmp, "a", [LINE.format(t=t, a=0, r=t) for t in range(5)])
            b = session(tmp, "b", [LINE.format(t=t, a=0, r=t + (t == 3)) for t in range(5)])
            self.assertEqual(main([str(a), str(b)]), 1)

    def test_camera_shift_is_found(self):
        w, h = 120, 100
        def img(dy):
            px = []
            for y in range(h):
                for x in range(w):
                    v = 255 if ((y + dy) // 7 + x // 9) % 2 else 0
                    px += [v, v, v]
            return px
        with tempfile.TemporaryDirectory() as tmp:
            a = session(tmp, "a", [LINE.format(t=0, a=0, r=0)], (w, h, img(0)))
            b = session(tmp, "b", [LINE.format(t=0, a=0, r=0)], (w, h, img(-3)))
            r = compare_frame(a / "presented/tick00010.ppm", b / "presented/tick00010.ppm", step=1, search=4)
            self.assertGreater(r["over24_pct"], 1)
            self.assertEqual(r["best_shift"][1], 3)
            self.assertEqual(r["world_over24_after_shift_pct"], 0)


if __name__ == "__main__":
    unittest.main()

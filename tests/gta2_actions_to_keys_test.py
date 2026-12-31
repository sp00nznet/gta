import io
import sys
import tempfile
import unittest
from contextlib import redirect_stderr, redirect_stdout
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / "tools"))
import gta2_actions_to_keys as g

LINE = "{t} ped 10 20 30 car - heading 5 cash 0 actions {a} rand {r:08X}"


def run(lines, *extra):
    with tempfile.TemporaryDirectory() as tmp:
        p = Path(tmp) / "ticks.log"
        p.write_text("\n".join(lines))
        out, err = io.StringIO(), io.StringIO()
        with redirect_stdout(out), redirect_stderr(err):
            rc = g.main([str(p), *extra])
        return rc, out.getvalue().strip(), err.getvalue().strip()


def log(masks, first=0):
    return [LINE.format(t=first + i, a=m, r=i) for i, m in enumerate(masks)]


def simulate(script, length, shift=1):
    """The log a replay of the script leaves: line t holds the keys down at the top of t - shift."""
    held = {}
    for item in script.split(","):
        start, rest = item.split(":")
        name, n = rest.split("*")
        for t in range(int(start), int(start) + int(n)):
            held.setdefault(t, set()).add(name)
    return log([sum(1 << g.NAMES.index(k) for k in held.get(t - shift, ())) for t in range(length)])


class ActionsToKeys(unittest.TestCase):
    def test_single_runs(self):
        masks = [1 if 41 <= t <= 48 else 0 for t in range(60)]
        self.assertEqual(run(log(masks))[:2], (0, "40:up*8"))

    def test_overlap(self):
        masks = [(1 if 56 <= t <= 119 else 0) | (4 if 131 <= t <= 138 else 0) for t in range(150)]
        self.assertEqual(run(log(masks))[:2], (0, "55:up*64,130:left*8"))

    def test_all_bits(self):
        for bit, name in enumerate(g.NAMES):
            masks = [0, 0, 1 << bit, 1 << bit, 0]
            self.assertEqual(run(log(masks))[:2], (0, "1:%s*2" % name))

    def test_round_trip(self):
        script = "10:up*20,15:left*5,40:space*3,40:lctrl*3,60:rshift*1"
        rc, out, _ = run(simulate(script, 80))
        self.assertEqual((rc, out), (0, "10:up*20,15:left*5,40:lctrl*3,40:space*3,60:rshift*1"))

    def test_run_at_last_line(self):
        self.assertEqual(run(log([0, 0, 2, 2]))[:2], (0, "1:down*2"))

    def test_shift(self):
        self.assertEqual(run(log([0, 1, 1]), "--shift", "0")[:2], (0, "1:up*2"))

    def test_gap(self):
        lines = log([0, 1, 1, 0, 0])
        del lines[3]
        rc, out, err = run(lines)
        self.assertEqual((rc, out), (2, ""))
        self.assertIn("gap at tick 3", err)

    def test_cut_last_line(self):
        lines = log([0, 1, 1, 0])
        lines.append("4 ped 10 20 30 car - heading 5 ca")
        self.assertEqual(run(lines)[:2], (0, "0:up*2"))
        lines = log([0, 1, 1, 1])
        lines.append("4 ped 10 20 30 car - heading 5 cash 0 actions 0 ra")
        self.assertEqual(run(lines)[:2], (0, "0:up*3"))


if __name__ == "__main__":
    unittest.main()

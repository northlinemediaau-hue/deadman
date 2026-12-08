"""Runs every vector file against the Python model: python -m unittest -v"""
import pathlib
import sys
import unittest

ROOT = pathlib.Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "model"))
from supervisor_model import Supervisor  # noqa: E402

VECTORS = sorted((ROOT / "tests" / "vectors").glob("*.dmv"))


def run(path, case):
    sup = None
    grace = 0
    required = []
    steps = 0
    for number, line in enumerate(path.read_text().splitlines(), 1):
        words = line.split()
        if not words or words[0].startswith("#"):
            continue
        where = f"{path.name}:{number}: {line}"
        if words[0] == "grace":
            grace = int(words[1])
            continue
        if words[0] == "require":
            required.append(words[1])
            continue
        if sup is None:
            sup = Supervisor(0, grace)
            for name in required:
                sup.require(name)
        now, op, args = int(words[0]), words[1], words[2:]
        if op == "register":
            case.assertEqual(sup.register(args[0], int(args[1]), now), args[2], where)
        elif op in ("beat", "unregister", "died"):
            case.assertEqual(getattr(sup, op)(args[0], now), args[1], where)
        elif op == "check":
            want = None if args[0] == "feed" else (args[1], args[2])
            case.assertEqual(sup.check(now), want, where)
        elif op == "next":
            want = None if args[0] == "none" else int(args[0])
            case.assertEqual(sup.next_deadline(), want, where)
        else:
            case.fail(f"unknown step: {where}")
        steps += 1
    case.assertGreater(steps, 0, path.name)


class VectorTests(unittest.TestCase):
    def test_vectors_exist(self):
        self.assertGreaterEqual(len(VECTORS), 10)


for _path in VECTORS:
    setattr(VectorTests, f"test_{_path.stem}",
            lambda self, p=_path: run(p, self))

if __name__ == "__main__":
    unittest.main()

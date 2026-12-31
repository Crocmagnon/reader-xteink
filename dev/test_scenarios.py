#!/usr/bin/env python3
"""Every simulator scenario is run by something: mise run check-scenarios (CI runs it too).

Wired means named whole, in quotes or as scenarios/<name>.txt, outside a comment, in dev/e2e_*.py or mise.toml.
"""
import re
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
BY_HAND = {"fail"}  # fails on purpose, to see the failure report


def runners():
    files = [*ROOT.glob("dev/e2e_*.py"), ROOT / "mise.toml"]
    return "\n".join(line for f in files for line in f.read_text().splitlines() if not line.lstrip().startswith("#"))


def orphans(names, text):
    return sorted(n for n in set(names) - BY_HAND
                  if not re.search(rf'"{re.escape(n)}"|scenarios/{re.escape(n)}\.txt', text))


class Scenarios(unittest.TestCase):
    def test_orphans_are_found(self):
        text = 'sim("dev/scenarios/a.txt")\ncard.run("b")\n'
        self.assertEqual(orphans(["a", "b", "c", "fail"], text), ["c"])
        self.assertEqual(orphans(["a-b"], "scenarios/a-b-c.txt"), ["a-b"])

    def test_no_orphan(self):
        names = [p.stem for p in ROOT.glob("dev/scenarios/*.txt")]
        self.assertTrue(names)
        self.assertEqual(orphans(names, runners()), [], "scenarios that nothing runs: add them to a group or delete them")


if __name__ == "__main__":
    unittest.main()

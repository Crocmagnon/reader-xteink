#!/usr/bin/env python3
"""Every simulator scenario is run by something: mise run check-scenarios (CI runs it too).

Run means named in the `run` of a mise task, or in a function of dev/e2e_*.py that a group of GROUPS or such a task's
script leads to. A readerhub-* scenario may be named by itself (Card.run), any other by its path.
"""
import ast
import re
import tomllib
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
BY_HAND = {"fail"}  # fails on purpose, to see the failure report


def task_runs():
    tasks = tomllib.loads((ROOT / "mise.toml").read_text())["tasks"].values()
    runs = [task.get("run", []) for task in tasks]
    return "\n".join(line for run in runs for line in ([run] if isinstance(run, str) else run))


def reached_strings(modules, roots):
    """The strings of the functions and classes that `roots`, pairs of (module, name), lead to."""
    defs = {(m, n.name): n for m, tree in modules.items() for n in tree.body
            if isinstance(n, (ast.FunctionDef, ast.ClassDef))}
    aliases = {m: {a.asname or a.name: a.name for n in ast.walk(tree) if isinstance(n, ast.Import) for a in n.names}
               for m, tree in modules.items()}
    seen, todo, strings = set(), list(roots), set()
    while todo:
        key = todo.pop()
        if key in seen or key not in defs:
            continue
        seen.add(key)
        module, nodes = key[0], list(ast.walk(defs[key]))
        # A parameter or a variable is not the function of the same name.
        local = {n.arg for n in nodes if isinstance(n, ast.arg)}
        local |= {n.id for n in nodes if isinstance(n, ast.Name) and isinstance(n.ctx, ast.Store)}
        for node in nodes:
            if isinstance(node, ast.Name) and node.id not in local:
                todo.append((module, node.id))
            elif isinstance(node, ast.Attribute) and isinstance(node.value, ast.Name):
                todo.append((aliases[module].get(node.value.id), node.attr))
            elif isinstance(node, ast.Constant) and isinstance(node.value, str):
                strings.add(node.value)
    return strings


def run_text():
    """What is run, one task line or string per line."""
    modules = {f.stem: ast.parse(f.read_text()) for f in ROOT.glob("dev/e2e_*.py")}
    runs = task_runs()
    groups = next(n.value for n in modules["e2e_readerhub"].body
                  if isinstance(n, ast.Assign) and n.targets[0].id == "GROUPS")
    roots = [("e2e_readerhub", value.id) for value in groups.values]
    roots += [(script, "main") for script in re.findall(r"dev/(e2e_\w+)\.py", runs)]
    return "\n".join([runs, *reached_strings(modules, roots)])


def orphans(names, text):
    def run(name):
        by_name = name.startswith("readerhub-") and name in text.splitlines()
        return by_name or re.search(rf"scenarios/{re.escape(name)}\.txt", text)

    return sorted(n for n in set(names) - BY_HAND if not run(n))


class Scenarios(unittest.TestCase):
    def test_orphans_are_found(self):
        text = "sim dev/scenarios/a.txt\nreaderhub-b\nc\n"
        self.assertEqual(orphans(["a", "readerhub-b", "c", "fail"], text), ["c"])
        self.assertEqual(orphans(["a-b"], "scenarios/a-b-c.txt"), ["a-b"])

    def test_only_what_is_reached(self):
        modules = {"m": ast.parse("def kept(left): other.helper(left)\ndef left(): 'b'\nimport n as other"),
                   "n": ast.parse("def helper(): 'a'")}
        self.assertEqual(reached_strings(modules, [("m", "kept")]), {"a"})

    def test_no_orphan(self):
        names = [p.stem for p in ROOT.glob("dev/scenarios/*.txt")]
        self.assertTrue(names)
        self.assertEqual(orphans(names, run_text()), [], "scenarios that nothing runs: add them to a group or delete them")


if __name__ == "__main__":
    unittest.main()

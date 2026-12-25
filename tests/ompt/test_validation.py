"""Exercise the diagnostic against fresh LLVM 19 fixtures and corrupted copies."""
import os
from pathlib import Path
import random
import shutil
import subprocess
import sys
import tempfile
import unittest


ROOT = Path(__file__).resolve().parents[2]
DRIVER = ROOT / "script/check-ompt.sh"
ANALYZER = ROOT / "tests/ompt/check.py"
INCLUDE = Path("/usr/lib/llvm-19/lib/clang/19/include")


def run_driver(directory, **overrides):
    env = dict(os.environ, ROMP_CHECK_ROOT=str(directory), **overrides)
    return subprocess.run(["bash", DRIVER], cwd=ROOT, env=env, text=True,
                          capture_output=True, timeout=120)


class ValidationTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        temp = tempfile.TemporaryDirectory()
        cls.addClassCleanup(temp.cleanup)
        cls.root = Path(temp.name)
        result = run_driver(cls.root)
        if result.returncode:
            raise RuntimeError(result.stderr or result.stdout[-1000:])
        cls.run_dir, = cls.root.glob("ompt.*")
        cls.copies = cls.root / "copies"
        cls.copies.mkdir()

    def test_headers(self):
        for variable, header in (("CPLUS_INCLUDE_PATH", "omp-tools.h"),
                                 ("C_INCLUDE_PATH", "omp.h")):
            with self.subTest(header=header):
                alternate = self.root / header
                shutil.copyfile(INCLUDE / header, alternate)
                result = run_driver(self.root, **{variable: str(self.root)})
                self.assertEqual(result.returncode, 1)
                self.assertIn(f"unexpected {header}", result.stderr)
                self.assertIn(str(alternate), result.stderr)

    def test_header_wrapper(self):
        # A transitive match for the packaged header must not mask a wrapper.
        wrapper = self.root / "omp-tools.h"
        wrapper.write_text("#include_next <omp-tools.h>\n")
        result = run_driver(self.root, CPLUS_INCLUDE_PATH=str(self.root))
        self.assertEqual(result.returncode, 1)
        self.assertIn(str(wrapper), result.stderr)
        self.assertIn("unexpected omp-tools.h", result.stderr)

    def test_shuffled_traces(self):
        rng = random.Random(19)
        paths = []
        for original in sorted(self.run_dir.glob("*.trace")):
            lines = original.read_text().splitlines()
            rng.shuffle(lines)
            copy = self.copies / original.name
            copy.write_text("\n".join(lines) + "\n")
            paths.append(copy)
        self.assertEqual(len(paths), 80)
        result = subprocess.run([sys.executable, ANALYZER, *paths], text=True,
                                capture_output=True, timeout=30)
        self.assertEqual(result.returncode, 0, result.stderr)

    def check_rows(self, case, rows, error):
        path = self.copies / f"{case}-4-1.trace"
        path.write_text("\n".join(rows) + "\n")
        result = subprocess.run([sys.executable, ANALYZER, path], text=True,
                                capture_output=True, timeout=10)
        self.assertEqual(result.returncode, 1 if error else 0, result.stderr)
        if error:
            self.assertIn(error, result.stderr)
        return result.stdout

    def check_mutation(self, case, prefix, error, *, field=None, value=None,
                       duplicate=False, remove_all=False):
        """Change one matching row or remove a group, preserving the case name."""
        rows = (self.run_dir / f"{case}-4-1.trace").read_text().splitlines()
        matches = [row for row in rows if row.startswith(prefix)]
        self.assertTrue(matches, prefix)
        row = matches[0]
        if remove_all:
            rows = [line for line in rows if not line.startswith(prefix)]
        elif duplicate:
            rows.append(row)
        elif field is None:
            rows.remove(row)
        else:
            fields = row.split()
            self.assertNotEqual(fields[field], str(value))
            fields[field] = str(value)
            rows[rows.index(row)] = " ".join(fields)
        return self.check_rows(case, rows, error)

    def test_registrations(self):
        prefix = "support mutex_acquired "
        for result, error in [(0, "registration error"), (1, "unsupported callback"),
                              (2, "unsupported callback"), (3, None), (4, None),
                              (6, "invalid registration")]:
            with self.subTest(result=result):
                output = self.check_mutation("static", prefix, error, field=2, value=result)
                if error is None:
                    self.assertIn("conditional support", output)
                    self.assertIn(f"('mutex_acquired', {result})", output)
        self.check_mutation("static", prefix, "missing callbacks")
        self.check_mutation("static", prefix, "duplicate registration", duplicate=True)
        self.check_mutation("static", prefix, "unexpected callbacks", field=1, value="bogus")

    def test_completions(self):
        # Select complete (status 1), leaving the switch records intact.
        rows = (self.run_dir / "tasks-4-1.trace").read_text().splitlines()
        complete = tuple(row for row in rows if row.startswith("event task_schedule ")
                         and row.split()[5] == "1")
        for change in ({}, {"remove_all": True}, {"duplicate": True},
                       {"field": 4, "value": 0}):
            with self.subTest(change=change):
                self.check_mutation("tasks", complete, "task completions", **change)

    def test_chunk_owners(self):
        for case in ("dynamic1", "tasks"):
            for field in (3, 4):
                with self.subTest(case=case, field=field):
                    self.check_mutation(case, "event dispatch ", "dispatch owner",
                                        field=field, value=0)
        rows = (self.run_dir / "tasks-4-1.trace").read_text().splitlines()
        for site in ("waited", "producer"):
            with self.subTest(owner=site):
                task = next(r.split()[3] for r in rows if r.startswith(f"sample {site} "))
                self.check_mutation("tasks", "event dispatch ", "chunk owner", field=4, value=task)

    def test_reassigned_chunk(self):
        # Both owners are valid, but the new totals disagree with the fixture.
        rows = (self.run_dir / "static-4-1.trace").read_text().splitlines()
        chunks = [i for i, row in enumerate(rows) if row.startswith("event dispatch ")]
        first = rows[chunks[0]].split()
        second = rows[chunks[1]].split()
        first[2:5] = second[2:5]
        rows[chunks[0]] = " ".join(first)
        self.check_rows("static", rows, "chunk owner totals")

    def test_constructs(self):
        rows = (self.run_dir / "constructs-4-1.trace").read_text().splitlines()
        for kind in ("2", "3", "4"):
            with self.subTest(work_kind=kind):
                scopes = tuple(row for row in rows if row.startswith("event work ")
                               and row.split()[5] == kind)
                self.check_mutation("constructs", scopes, "work scopes", remove_all=True)
        self.check_mutation("constructs", ("event work ", "event dispatch "),
                            "work scopes", remove_all=True)
        self.check_mutation("constructs", "event dispatch ", "section dispatch", remove_all=True)
        self.check_mutation("constructs", "event dispatch ", "section dispatch", duplicate=True)
        self.check_mutation("constructs", "event dispatch ", "section dispatch", field=5, value=3)


if __name__ == "__main__":
    unittest.main()

"""
Unit tests of the test map (tests/test_map.txt, steps/test_map.py), of the changed-file reader of `test.py check`, and
of the memory plan (steps/capacity.py).      python -m unittest discover -s build-scripts/tests
"""
import re
import sys
import unittest
from pathlib import Path

HERE = Path(__file__).resolve()
sys.path.insert(0, str(HERE.parents[1]))

from steps import capacity, checking, places, test_map     # noqa: E402


class ParseTests(unittest.TestCase):
    def test_a_rule_with_two_targets_and_a_comment(self):
        rules = test_map.parse("stdlib/std/net/ -> suite.library.net suite.library.net2   # the network\n")
        self.assertEqual(len(rules), 1)
        self.assertEqual(rules[0].prefix, "stdlib/std/net/")
        self.assertEqual(rules[0].targets, ["suite.library.net", "suite.library.net2"])
        self.assertEqual(rules[0].line, 1)

    def test_blank_lines_and_comment_lines_are_skipped(self):
        rules = test_map.parse("\n# nothing here\n   \na/ -> none\n")
        self.assertEqual([rule.prefix for rule in rules], ["a/"])
        self.assertEqual(rules[0].line, 4)

    def test_all_the_kinds_of_target(self):
        rules = test_map.parse("a/ -> suite suite.x.y test:5 hone plugin python-tests none")
        self.assertEqual(len(rules[0].targets), 7)

    def test_a_line_without_an_arrow_is_refused_with_its_number(self):
        with self.assertRaises(test_map.MapError) as caught:
            test_map.parse("a/ -> none\nb/ suite.x\n")
        self.assertIn("line 2", str(caught.exception))

    def test_an_unknown_target_is_refused(self):
        with self.assertRaises(test_map.MapError):
            test_map.parse("a/ -> library.net")
        with self.assertRaises(test_map.MapError):
            test_map.parse("a/ -> test:x")

    def test_a_rule_that_asks_for_nothing_is_refused(self):
        with self.assertRaises(test_map.MapError):
            test_map.parse("a/ ->   # forgot")

    def test_a_prefix_is_one_word(self):
        with self.assertRaises(test_map.MapError):
            test_map.parse("a b -> none")


class MatchTests(unittest.TestCase):
    rules = test_map.parse("""
        runtime/                         -> suite.language
        runtime/interrupts/native/area_crypto -> suite.library.crypto2
        stdlib/std/net/                  -> suite.library.net
        stdlib/std/net/                  -> suite.library.net2
    """)

    def test_the_longest_prefix_wins(self):
        found = test_map.match(self.rules, "runtime/interrupts/native/area_crypto.cpp")
        self.assertEqual([rule.targets for rule in found], [["suite.library.crypto2"]])
        found = test_map.match(self.rules, "runtime/main.cpp")
        self.assertEqual([rule.targets for rule in found], [["suite.language"]])

    def test_rules_of_the_same_prefix_add_up(self):
        found = test_map.match(self.rules, "stdlib/std/net/http/server.sharp")
        self.assertEqual(sorted(word for rule in found for word in rule.targets), ["suite.library.net", "suite.library.net2"])

    def test_no_rule_no_match(self):
        self.assertEqual(test_map.match(self.rules, "notes.txt"), [])

    def test_windows_separators(self):
        self.assertTrue(test_map.match(self.rules, "stdlib\\std\\net\\a.sharp"))


class PickTests(unittest.TestCase):
    rules = test_map.parse("""
        stdlib/std/net/   -> suite.library.net suite.library.net2
        compiler/         -> test:6 test:5 suite.language
        hone/             -> hone
        tools/clion-plugin/ -> plugin
        build-scripts/    -> python-tests
        doc/              -> none
    """)

    def test_groups_numbers_and_flags(self):
        picked = test_map.pick(self.rules, ["stdlib/std/net/a.sharp", "compiler/x.sharp", "hone/src/a.sharp",
                                            "tools/clion-plugin/a.kt", "build-scripts/x.py"])
        self.assertEqual(picked.groups, ["suite.library.net", "suite.library.net2", "suite.language"])
        self.assertEqual(picked.numbers, [5, 6])
        self.assertTrue(picked.hone and picked.plugin and picked.python_tests)
        self.assertEqual(picked.why["test:5"], ["compiler/x.sharp"])

    def test_documents_ask_for_nothing_and_strangers_are_unmapped(self):
        picked = test_map.pick(self.rules, ["doc/a.md", "mystery/b.bin"])
        self.assertEqual(picked.nothing, ["doc/a.md"])
        self.assertEqual(picked.unmapped, ["mystery/b.bin"])
        self.assertEqual((picked.groups, picked.numbers), ([], []))

    def test_a_group_asked_for_twice_is_listed_once_with_both_files(self):
        picked = test_map.pick(self.rules, ["stdlib/std/net/a.sharp", "stdlib/std/net/b.sharp"])
        self.assertEqual(picked.groups, ["suite.library.net", "suite.library.net2"])
        self.assertEqual(picked.why["suite.library.net"], ["stdlib/std/net/a.sharp", "stdlib/std/net/b.sharp"])

    def test_inner_groups_are_dropped_when_the_outer_one_runs(self):
        self.assertEqual(test_map.without_inner(["suite.library.net.http", "suite.library.net", "suite.library.net", "suite.language"]),
                         ["suite.library.net", "suite.language"])

    def test_the_estimate_uses_the_table_and_a_default(self):
        times = {"suite.library.net": 20.0, "suite.library.io.file": 2.0, "suite.library.io.path": 3.0}
        self.assertEqual(test_map.estimate_seconds(["suite.library.net", "suite.library.net.http"], times), 20.0)
        self.assertEqual(test_map.estimate_seconds(["suite.library.io"], times), 5.0)
        self.assertEqual(test_map.estimate_seconds(["suite.unknown"], times, otherwise=3.0), 3.0)


class TheRealMap(unittest.TestCase):
    """The file the repository ships: it parses, and it keeps up with the suite and the library."""

    @classmethod
    def setUpClass(cls):
        cls.rules = test_map.load()
        cls.groups = set(checking.all_groups_of_the_suite())
        cls.targets = {word for rule in cls.rules for word in rule.targets}

    def test_it_parses_and_is_not_empty(self):
        self.assertGreater(len(self.rules), 100)

    def test_every_group_it_names_exists(self):
        names = [word for word in self.targets if word.startswith("suite")]
        missing = sorted(word for word in names if word not in self.groups)
        self.assertEqual(missing, [], "tests/test_map.txt names groups the suite does not declare")

    def test_every_group_down_to_the_second_level_of_the_library_is_named_by_a_rule(self):
        wanted = {name for name in self.groups if name.count(".") == 1 or name.startswith("suite.library.") and name.count(".") == 2}
        wanted.discard("suite.library")
        unnamed = sorted(name for name in wanted if not any(t == name or t.startswith(name + ".") or name.startswith(t + ".") for t in self.targets))
        self.assertEqual(unnamed, [], "no rule asks for these groups: add a line to tests/test_map.txt")

    def test_every_standard_library_module_has_a_rule_of_its_own(self):
        folder = places.STDLIB if False else places.REPO / "stdlib" / "std"
        broad = {"stdlib/std/", "stdlib/"}
        lacking = []
        for entry in sorted(folder.iterdir()):
            if entry.name.startswith(".") or entry.is_file() and entry.name not in ("system_time.sharp", "native_library.sharp", "annotations.sharp"):
                continue
            probe = "stdlib/std/%s%s" % (entry.name, "/x.sharp" if entry.is_dir() else "")
            found = test_map.match(self.rules, probe)
            if not found or found[0].prefix in broad:
                lacking.append(entry.name)
        self.assertEqual(lacking, [], "no rule for these library modules: add them to tests/test_map.txt")

    def test_every_area_of_the_vm_has_a_rule_of_its_own(self):
        interrupts = places.REPO / "runtime" / "interrupts"
        generic = {"interrupt_internal.h", "interrupt_signatures.cpp", "interrupt_signatures.h", "interrupt_table.cpp",
                   "native_areas.h", "native_library.cpp", "timings.cpp", "timings.h", "text_support.h", "vm_interrupt_flag.h"}
        lacking = []
        for entry in sorted(interrupts.rglob("*.cpp")):
            relative = entry.relative_to(places.REPO).as_posix()
            if entry.name in generic or "/pcre2/" in relative or "/yyjson/" in relative:
                continue
            found = test_map.match(self.rules, relative)
            if not found or found[0].prefix in ("runtime/", "runtime/interrupts/"):
                lacking.append(relative)
        self.assertEqual(lacking, [], "no rule for these VM files: add them to tests/test_map.txt")

    def test_a_stdlib_change_picks_its_group_and_a_doc_change_nothing(self):
        picked = test_map.pick(self.rules, ["stdlib/std/net/http/server.sharp", "doc/HONE.md"])
        self.assertIn("suite.library.net", picked.groups)
        self.assertEqual(picked.nothing, ["doc/HONE.md"])

    def test_the_vm_files_pick_the_vms_own_groups(self):
        picked = test_map.pick(self.rules, ["runtime/virtual_machine.cpp"])
        self.assertEqual(picked.groups[:2], ["suite.language", "suite.jit"])

    def test_hone_and_the_plugin(self):
        picked = test_map.pick(self.rules, ["hone/src/cli.sharp", "tools/clion-plugin/src/Main.kt"])
        self.assertTrue(picked.hone and picked.plugin)


class StatusReading(unittest.TestCase):
    def test_modified_untracked_renamed_and_quoted(self):
        text = " M build-scripts/steps/vm.py\n?? hone/tests/new.sharp\nR  old/name.sharp -> new/name.sharp\n" \
               'A  "dir with space/a.sharp"\n M build-scripts/steps/vm.py\n'
        self.assertEqual(checking.files_of_status(text),
                         ["build-scripts/steps/vm.py", "hone/tests/new.sharp", "new/name.sharp", "dir with space/a.sharp"])

    def test_empty(self):
        self.assertEqual(checking.files_of_status(""), [])


class MemoryPlan(unittest.TestCase):
    def test_a_big_machine_runs_four_tests_and_the_cores(self):
        self.assertEqual(capacity.plan(free_mb=64000, core_count=16), (4, 16))

    def test_a_short_machine_runs_one_job_of_one_test(self):
        self.assertEqual(capacity.plan(free_mb=200, core_count=16), (1, 1))

    def test_three_gigabytes(self):
        groups, jobs = capacity.plan(free_mb=3100, core_count=16)
        self.assertLessEqual(groups * jobs * capacity.MB_PER_JOB, 3100)
        self.assertGreaterEqual(groups, 1)

    def test_the_caps_are_never_exceeded_and_never_below_one(self):
        self.assertEqual(capacity.plan(free_mb=64000, core_count=16, jobs_cap=2, groups_cap=1), (1, 2))
        self.assertEqual(capacity.plan(free_mb=64000, core_count=16, jobs_cap=0 or None, groups_cap=None)[0], 4)

    def test_memory_always_covers_what_is_planned(self):
        for free in (500, 1500, 3000, 6000, 12000, 30000):
            groups, jobs = capacity.plan(free_mb=free, core_count=64)
            self.assertTrue(groups * jobs * capacity.MB_PER_JOB <= max(capacity.MB_PER_JOB, free * capacity.SHARE) + 1, free)

    def test_the_line_it_prints(self):
        line = capacity.describe(2, 3)
        self.assertRegex(line, r"running 2 tests at once, 3 jobs inside each: [\d.]+ GB free")


if __name__ == "__main__":
    unittest.main()

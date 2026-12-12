#!/usr/bin/env python3
"""Unit tests for check_state_boundary.py: clean patterns and mutable state violations."""

import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import check_state_boundary as guard  # noqa: E402


def build_tree(directory: str, files: dict[str, str], *, include_all_modules: bool = True) -> Path:
    root = Path(directory)
    if include_all_modules:
        for base, module in guard.SCANNED_DIRS:
            stub = root / base / module / ("_stub.hpp" if base == "include/fo4" else "_stub.cpp")
            stub.parent.mkdir(parents=True, exist_ok=True)
            stub.write_text("namespace fo4 {}\n", encoding="utf-8")
    for name, text in files.items():
        path = root / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(text, encoding="utf-8")
    return root


class StateBoundaryTests(unittest.TestCase):
    def check(self, files: dict[str, str]) -> list[str]:
        with tempfile.TemporaryDirectory() as directory:
            return guard.state_boundary_violations(build_tree(directory, files))

    def test_const_constexpr_and_thread_local_are_clean(self) -> None:
        code = (
            "#pragma once\n"
            "#include <cstdint>\n"
            "#include <string>\n"
            "#include <unordered_map>\n"
            "namespace fo4::quest {\n"
            "inline constexpr std::uint64_t kBit = std::uint64_t{1} << 63;\n"
            "const int kLimit = 42;\n"
            "const int* const kFixedPtr = &kLimit;\n"
            "thread_local std::string g_lastError;\n"
            "struct Decoder {\n"
            "    static constexpr int kVersion = 1;\n"
            "    static int decode(int x);\n"
            "    int instanceField{0};\n"
            "    int run() {\n"
            "        static const std::unordered_map<int, int> kTable = {{1, 2}};\n"
            "        static thread_local std::string scratch;\n"
            "        int localCounter = 0;\n"
            "        return localCounter + kTable.size();\n"
            "    }\n"
            "};\n"
            "}\n"
        )
        self.assertEqual([], self.check({"include/fo4/quest/clean.hpp": code}))

    def test_namespace_scope_mutable_global_is_violation(self) -> None:
        code = "namespace fo4::quest {\nint g_liveStage = 0;\n}\n"
        problems = self.check({"src/quest/live.cpp": code})
        self.assertEqual(1, len(problems))
        self.assertIn("g_liveStage", problems[0])
        self.assertIn("::error file=src/quest/live.cpp,line=2::", problems[0])

    def test_anonymous_namespace_brace_init_global_is_violation(self) -> None:
        code = (
            "#include <vector>\n"
            "namespace fo4::actor_state {\n"
            "namespace {\n"
            "std::vector<int> g_activeActors{1, 2, 3};\n"
            "}\n"
            "}\n"
        )
        problems = self.check({"src/actor_state/actors.cpp": code})
        self.assertEqual(1, len(problems))
        self.assertIn("g_activeActors", problems[0])

    def test_function_local_mutable_static_and_singleton_are_violations(self) -> None:
        code = (
            "namespace fo4::papyrus {\n"
            "struct WorldState {};\n"
            "WorldState& getWorld() {\n"
            "    static WorldState singleton{};\n"
            "    static int callCount = 0;\n"
            "    return singleton;\n"
            "}\n"
            "}\n"
        )
        problems = self.check({"src/papyrus/world.cpp": code})
        self.assertEqual(2, len(problems))
        self.assertIn("singleton", problems[0])
        self.assertIn("callCount", problems[1])

    def test_meyers_singleton_paren_init_is_violation(self) -> None:
        code = (
            "namespace fo4::papyrus {\n"
            "struct Vm { explicit Vm(int n); };\n"
            "Vm& globalVm() {\n"
            "    static Vm instance(4);\n"
            "    return instance;\n"
            "}\n"
            "}\n"
        )
        problems = self.check({"src/papyrus/vm.cpp": code})
        self.assertEqual(1, len(problems))
        self.assertIn("instance", problems[0])

    def test_non_const_class_static_member_is_violation(self) -> None:
        code = (
            "namespace fo4::save {\n"
            "class SaveRegistry {\n"
            "public:\n"
            "    static SaveRegistry* active;\n"
            "};\n"
            "}\n"
        )
        problems = self.check({"include/fo4/save/registry.hpp": code})
        self.assertEqual(1, len(problems))
        self.assertIn("active", problems[0])

    def test_mutable_pointer_to_const_is_violation(self) -> None:
        code = "namespace fo4::quest {\nconst int* g_currentQuest = nullptr;\n}\n"
        problems = self.check({"src/quest/ptr.cpp": code})
        self.assertEqual(1, len(problems))
        self.assertIn("g_currentQuest", problems[0])

    def test_extern_mutable_global_is_violation(self) -> None:
        code = "namespace fo4::save {\nextern int g_saveSlot;\n}\n"
        problems = self.check({"include/fo4/save/slot.hpp": code})
        self.assertEqual(1, len(problems))
        self.assertIn("g_saveSlot", problems[0])

    def test_comments_and_strings_do_not_trigger_false_positives(self) -> None:
        code = (
            "namespace fo4::papyrus {\n"
            "// static int g_fake = 0;\n"
            "/* int g_also_fake = 1; */\n"
            'const char* const kSnippet = "static int g_in_string = 0;";\n'
            'const char* const kRaw = R"raw(\n'
            "    namespace fo4::quest { int g_in_raw = 0; }\n"
            ')raw";\n'
            "}\n"
        )
        self.assertEqual([], self.check({"src/papyrus/strings.cpp": code}))

    def test_baselined_test_hook_is_allowed(self) -> None:
        code = (
            "namespace fo4::papyrus {\n"
            "namespace {\n"
            "using SnapshotReadHook = void (*)();\n"
            "SnapshotReadHook readHook = nullptr;\n"
            "}\n"
            "}\n"
        )
        self.assertEqual([], self.check({"src/papyrus/workspace/secure_source_snapshot.cpp": code}))

    def test_files_outside_scanned_modules_are_ignored(self) -> None:
        self.assertEqual([], self.check({"src/other/file.cpp": "int g_other = 0;\n"}))

    def test_missing_scanned_module_directory_is_violation(self) -> None:
        with tempfile.TemporaryDirectory() as directory:
            root = build_tree(directory, {}, include_all_modules=True)
            missing = root / "src" / "quest"
            for child in missing.iterdir():
                child.unlink()
            missing.rmdir()
            problems = guard.state_boundary_violations(root)
        self.assertEqual(1, len(problems))
        self.assertIn("src/quest", problems[0])
        self.assertIn("missing", problems[0])

    def test_empty_scanned_module_directory_is_violation(self) -> None:
        with tempfile.TemporaryDirectory() as directory:
            root = build_tree(directory, {}, include_all_modules=True)
            empty_dir = root / "src" / "save"
            for child in empty_dir.iterdir():
                child.unlink()
            problems = guard.state_boundary_violations(root)
        self.assertEqual(1, len(problems))
        self.assertIn("src/save", problems[0])
        self.assertIn("no C/C++ files", problems[0])


if __name__ == "__main__":
    unittest.main()

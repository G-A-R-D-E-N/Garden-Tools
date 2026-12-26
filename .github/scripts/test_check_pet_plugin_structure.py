import importlib.util
import tempfile
import unittest
from pathlib import Path

SCRIPT = Path(__file__).with_name("check_pet_plugin_structure.py")
spec = importlib.util.spec_from_file_location("check_pet_plugin_structure", SCRIPT)
guard = importlib.util.module_from_spec(spec)
spec.loader.exec_module(guard)


def build_tree(directory, files):
    root = Path(directory)
    for name, text in files.items():
        path = root / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(text, encoding="utf-8")
    (root / guard.PLUGIN).mkdir(parents=True, exist_ok=True)
    return root


class PetPluginStructureTests(unittest.TestCase):
    def check(self, files):
        with tempfile.TemporaryDirectory() as directory:
            return guard.violations(build_tree(directory, files))

    def test_domain_folder_listed_source_is_clean(self):
        self.assertEqual([], self.check({
            "PluginEditTool/native/src/plugin/backend/A.cpp": "",
            "PluginEditTool/native/src/CMakeLists.txt":
                "fo4ide_add_plugin_library(fo4ide_plugin_backend\n    plugin/backend/A.cpp\n)\n",
        }))

    def test_flat_cpp_is_one_violation(self):
        problems = self.check({
            "PluginEditTool/native/src/plugin/A.cpp": "",
            "PluginEditTool/native/src/CMakeLists.txt": "plugin/A.cpp\n",
        })
        self.assertEqual(1, len(problems))
        self.assertIn("sits directly", problems[0])

    def test_flat_hpp_is_one_violation(self):
        problems = self.check({"PluginEditTool/native/src/plugin/A.hpp": ""})
        self.assertEqual(1, len(problems))
        self.assertIn("sits directly", problems[0])

    def test_unlisted_cpp_is_one_violation(self):
        problems = self.check({"PluginEditTool/native/src/plugin/backend/A.cpp": ""})
        self.assertEqual(1, len(problems))
        self.assertIn("is not in PluginEditTool/native/CMakeLists.txt", problems[0])

    def test_native_cmakelists_entry_counts_as_listed(self):
        self.assertEqual([], self.check({
            "PluginEditTool/native/src/plugin/backend/A.cpp": "",
            "PluginEditTool/native/CMakeLists.txt":
                "target_sources(fo4ide_plugin_backend PRIVATE plugin/backend/A.cpp)\n",
        }))

    def test_listed_source_missing_from_disk_is_not_this_guard(self):
        self.assertEqual([], self.check({
            "PluginEditTool/native/src/CMakeLists.txt": "plugin/backend/Gone.cpp\n",
        }))

    def test_missing_legacy_plugin_tree_is_a_clean_noop(self):
        with tempfile.TemporaryDirectory() as directory:
            self.assertEqual([], guard.violations(Path(directory)))


if __name__ == "__main__":
    unittest.main()

import contextlib
import io
import tempfile
import unittest
from pathlib import Path

import check_c_api_guards as check

SOURCE = """extern "C" {

template <class Body>
radicle_status guard_video(const char* what, Body body) {
  return guard_exceptions(what, body);
}

radicle_status radicle_unguarded_read(const radicle_env* env, size_t* out) {
  clear_error();
  *out = env->value.plugins().size();
  return RADICLE_STATUS_OK;
}

radicle_status radicle_string_mention(const radicle_env* env, size_t* out) {
  *out = std::strlen("guard_exceptions(");
  return RADICLE_STATUS_OK;
}

radicle_status radicle_guarded_read(const radicle_env* env, size_t* out) {
  return guard_exceptions("unknown exception", [&] {
    *out = env->value.plugins().size();
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_guarded_by_helper(const radicle_env* env, size_t* out) {
  return guard_video("unknown exception", [&] {
    *out = env->value.plugins().size();
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_guarded_catch_all(const radicle_env* env, size_t* out) {
  try {
    *out = env->value.plugins().size();
  } catch (...) {
    return fail(RADICLE_STATUS_INTERNAL_ERROR, "unknown exception");
  }
  return RADICLE_STATUS_OK;
}

void radicle_free_thing(thing* item) {
  clear_error();
  if (item) delete item;
}

size_t radicle_count(const radicle_env* env) {
  clear_error();
  return env == nullptr ? 0 : 1;
}

}
"""

FAIL_SOURCE = """extern "C" {

radicle_status fail(radicle_status status, const char* message) {
  try {
    g_last_error = message;
  } catch (...) {
  }
  return status;
}

radicle_status radicle_fail_after_throw(const radicle_env* env, size_t* out) {
  *out = env->value.plugins().size();
  return fail(RADICLE_STATUS_INTERNAL_ERROR, "failed");
}

radicle_status radicle_own_catch_all(const radicle_env* env, size_t* out) {
  try {
    *out = env->value.plugins().size();
  } catch (...) {
    return fail(RADICLE_STATUS_INTERNAL_ERROR, "unknown exception");
  }
  return RADICLE_STATUS_OK;
}

}
"""


class UnguardedExportsTest(unittest.TestCase):
    def temp_file(self, name, text):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        path = Path(tmp.name) / name
        path.write_text(text, encoding="utf-8")
        return path

    def use_sources(self, path, allowlist):
        self.addCleanup(setattr, check, "SOURCES", check.SOURCES)
        self.addCleanup(setattr, check, "ROOT", check.ROOT)
        self.addCleanup(setattr, check, "ALLOWLIST", check.ALLOWLIST)
        self.addCleanup(setattr, check, "MIN_EXPORTS", check.MIN_EXPORTS)
        check.SOURCES = [path]
        check.ROOT = path.parent
        check.ALLOWLIST = frozenset(allowlist)
        check.MIN_EXPORTS = 1

    def run_main(self, path, allowlist):
        self.use_sources(path, allowlist)
        output = io.StringIO()
        with contextlib.redirect_stdout(output):
            status = check.main()
        return status, output.getvalue()

    def test_flags_only_exports_without_a_guard_and_skips_trivial_bodies(self):
        path = self.temp_file("exports.cpp", SOURCE)
        self.use_sources(path, [])
        exports, found = check.unguarded_exports()
        self.assertEqual(len(exports), 7)
        self.assertEqual({name for _, _, name in found},
                         {"radicle_unguarded_read", "radicle_string_mention"})

    def test_main_fails_on_an_unlisted_unguarded_export(self):
        path = self.temp_file("exports.cpp", SOURCE)
        status, output = self.run_main(path, [])
        self.assertEqual(status, 1)
        self.assertIn("::error::C ABI export is not exception-guarded", output)
        self.assertIn("radicle_unguarded_read", output)
        self.assertNotIn("radicle_guarded_read", output)
        self.assertEqual(output.splitlines()[-1],
                         "c api exports: 7, unguarded: 2, unlisted unguarded: 2, stale allowlist entries: 0")

    def test_main_passes_when_every_unguarded_export_is_allowlisted(self):
        path = self.temp_file("exports.cpp", SOURCE)
        status, output = self.run_main(path, ["radicle_unguarded_read", "radicle_string_mention"])
        self.assertEqual(status, 0)
        self.assertEqual(output.splitlines()[-1],
                         "c api exports: 7, unguarded: 2, unlisted unguarded: 0, stale allowlist entries: 0")

    def test_main_fails_when_an_allowlisted_export_is_already_guarded(self):
        path = self.temp_file("exports.cpp", SOURCE)
        status, output = self.run_main(path, ["radicle_unguarded_read", "radicle_string_mention",
                                              "radicle_guarded_read"])
        self.assertEqual(status, 1)
        self.assertIn("allowlisted C ABI export is guarded or gone", output)
        self.assertIn("radicle_guarded_read", output)

    def test_main_exits_when_no_exports_are_found(self):
        path = self.temp_file("plain.cpp", "void helper() {}\n")
        with self.assertRaises(SystemExit) as caught:
            self.run_main(path, [])
        self.assertIn("the definition parser is broken", str(caught.exception.code))

    def test_main_exits_when_fewer_exports_parse_than_the_floor(self):
        path = self.temp_file("exports.cpp", SOURCE)
        self.use_sources(path, [])
        check.MIN_EXPORTS = 8
        with self.assertRaises(SystemExit) as caught:
            with contextlib.redirect_stdout(io.StringIO()):
                check.main()
        self.assertIn("only 7 C ABI exports parsed, expected at least 8", str(caught.exception.code))

    def test_export_calling_fail_after_throwing_work_is_flagged_and_own_catch_all_is_a_guard(self):
        path = self.temp_file("fail.cpp", FAIL_SOURCE)
        self.use_sources(path, [])
        exports, found = check.unguarded_exports()
        self.assertEqual(len(exports), 2)
        self.assertEqual({name for _, _, name in found}, {"radicle_fail_after_throw"})


if __name__ == "__main__":
    unittest.main()

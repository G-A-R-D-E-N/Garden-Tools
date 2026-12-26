#!/usr/bin/env python3
"""Tests for the tier, signature, row and typed module helpers of parity_matrix.py."""

import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import parity_matrix  # noqa: E402


class TierOf(unittest.TestCase):
    def test_tier_of_orders_evidence(self):
        self.assertEqual(parity_matrix.tier_of(1, 0, 0, False, ["m"], 0, False), "L4")
        self.assertEqual(parity_matrix.tier_of(0, 0, 0, True, ["m"], 0, False), "L4")
        self.assertEqual(parity_matrix.tier_of(0, 0, 0, False, ["m"], 2, False), "L4")
        self.assertEqual(parity_matrix.tier_of(0, 0, 0, False, ["m"], 0, True), "L3")
        self.assertEqual(parity_matrix.tier_of(0, 0, 0, False, ["m"], 0, False), "L3")
        self.assertEqual(parity_matrix.tier_of(1, 0, 0, False, [], 0, False), "L2")
        self.assertEqual(parity_matrix.tier_of(0, 0, 0, True, [], 0, False), "L2")
        self.assertEqual(parity_matrix.tier_of(0, 0, 0, False, [], 2, True), "L2")
        self.assertEqual(parity_matrix.tier_of(0, 0, 0, False, [], 0, True), "L1")
        self.assertEqual(parity_matrix.tier_of(0, 0, 0, False, [], 0, False), "L0")

    def test_decoder_kind_distinguishes_typed_from_schema_only(self):
        self.assertEqual(parity_matrix.decoder_kind(["m"], 1, 0, 0, False, 0, False), "typed")
        self.assertEqual(parity_matrix.decoder_kind(["m"], 0, 0, 0, False, 0, False), "typed")
        self.assertEqual(parity_matrix.decoder_kind([], 1, 0, 0, False, 0, False), "schema-only")
        self.assertEqual(parity_matrix.decoder_kind([], 0, 0, 0, True, 0, False), "schema-only")
        self.assertEqual(parity_matrix.decoder_kind([], 0, 0, 0, False, 0, False), "-")


class TierSummary(unittest.TestCase):
    def test_tier_summary_breaks_out_authoring_only_rows(self):
        self.assertEqual(
            parity_matrix.tier_summary({"L0": 2, "L2": 1, "L3": 1, "L4": 3}, [], []),
            "L0 2, L1 0, L2 1, L3 1, L4 3 (4 typed C++/C-ABI decoders, 1 schema-only generic reader)",
        )
        line = parity_matrix.tier_summary({"L2": 1, "L4": 3}, ["DEBR", "NAVM"], ["NAVM"])
        self.assertIn("2 records have an authoring constraint and no scalar, string or FormLink field rows: "
                      "DEBR, NAVM", line)
        self.assertIn("FormLink list rows are also present on NAVM", line)


class MixedRecordSignatures(unittest.TestCase):
    def test_mixed_record_signatures_reads_quotes_sig_names_and_constants(self):
        text = ('constexpr auto k_weap = Signature::from_string("WEAP"); if (x == k_weap) {} '
                '"ARMO" sig_npc_ ')
        self.assertEqual(parity_matrix.mixed_record_signatures(text), {"WEAP", "ARMO", "NPC_"})


class RowExpansion(unittest.TestCase):
    def setUp(self):
        self.parse_counted_array = parity_matrix.schema_codegen.parse_counted_array
        self.parse_subrecord_group = parity_matrix.schema_codegen.parse_subrecord_group
        parity_matrix.schema_codegen.parse_counted_array = lambda f, s: (None, [{"kind": "scalar", "path": "c"}])
        parity_matrix.schema_codegen.parse_subrecord_group = (
            lambda f, s: (None, [{"kind": "scalar", "path": "g"}], [{"path": "l"}]))

    def tearDown(self):
        parity_matrix.schema_codegen.parse_counted_array = self.parse_counted_array
        parity_matrix.schema_codegen.parse_subrecord_group = self.parse_subrecord_group

    def test_scalar_rows_expands_counted_arrays_and_groups_via_schema_codegen(self):
        rows = parity_matrix.scalar_rows("ABCD", [{"kind": "counted_array"}, {"kind": "subrecord_group"},
                                                  {"kind": "scalar", "path": "s"}])
        self.assertEqual([row["path"] for row in rows], ["c", "g", "s"])
        record = {"formlink_fields": [{"path": "f"}], "fields": [{"kind": "subrecord_group"}]}
        self.assertEqual([row["path"] for row in parity_matrix.formlink_rows("ABCD", record)], ["f", "l"])


class SemanticBacklog(unittest.TestCase):
    TEXT = "\n".join([
        "| WEAP | 1 | stray row outside the section |",
        parity_matrix.STATUS_HEADING,
        "| Record | READ | WRITE | ADD | REMOVE | CREATE | REMAP | VALIDATE | OPAQUE | Evidence |",
        "| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |",
        "| AAAA | P | U | U | I | P | P | I | G | field audit pending |",
        "| BBBB | I | P | I | I | I | U | I | G | tests/x.cpp |",
        "## Next",
        "| CCCC | U | U | U | U | U | U | U | G | later section |",
    ])

    def test_status_is_read_from_its_own_section_and_must_match_the_signatures(self):
        status = parity_matrix.semantic_status(self.TEXT, ["AAAA", "BBBB"])
        self.assertEqual(sorted(status), ["AAAA", "BBBB"])
        self.assertEqual(status["BBBB"]["REMAP"], "U")
        with self.assertRaisesRegex(SystemExit, "CCCC"):
            parity_matrix.semantic_status(self.TEXT, ["AAAA", "BBBB", "CCCC"])

    def test_families_must_name_every_signature_once(self):
        self.assertEqual(parity_matrix.family_members({"f": "BBBB AAAA"}, ["AAAA", "BBBB"]), {"f": ["AAAA", "BBBB"]})
        with self.assertRaisesRegex(SystemExit, "BBBB"):
            parity_matrix.family_members({"f": "AAAA"}, ["AAAA", "BBBB"])
        with self.assertRaisesRegex(SystemExit, "AAAA"):
            parity_matrix.family_members({"f": "AAAA", "g": "AAAA BBBB"}, ["AAAA", "BBBB"])

    def test_backlog_lists_unaudited_operations_by_family(self):
        status = parity_matrix.semantic_status(self.TEXT, ["AAAA", "BBBB"])
        lines = parity_matrix.backlog_lines(status, {"one": ["AAAA"], "two": ["BBBB"]})
        self.assertEqual(lines[0], "| Family | Records | Field audit pending | WRITE unaudited | ADD unaudited | "
                                   "REMAP unaudited |")
        self.assertEqual(lines[2:], ["| one | 1 | 1 | AAAA | AAAA | - |", "| two | 1 | - | - | - | BBBB |"])
        summary = "\n".join(parity_matrix.unsupported_lines(status, ["AAAA"]))
        self.assertIn("Read unaudited: none.", summary)
        self.assertIn("record-specific tests: BBBB.", summary)
        self.assertIn("reach them: AAAA.", summary)
        self.assertIn("2 of 2 records are `G`", summary)

    def test_backlog_counts_pending_field_audits_but_not_audit_citations(self):
        audited = dict.fromkeys(parity_matrix.OPERATIONS, "I")
        status = {"AAAA": {**audited, "evidence": "field audit pending; PR #1"},
                  "BBBB": {**audited, "evidence": "field audit: notes"}}
        lines = parity_matrix.backlog_lines(status, {"one": ["AAAA", "BBBB"]})
        self.assertEqual(lines[2], "| one | 2 | 1 |")


class TypedModules(unittest.TestCase):
    def setUp(self):
        self.typed_modules = parity_matrix.TYPED_MODULES

    def tearDown(self):
        parity_matrix.TYPED_MODULES = self.typed_modules

    def test_typed_modules_fail_closed_on_unknown_signature_or_missing_name(self):
        parity_matrix.TYPED_MODULES = {"src/forms/npc/faction.cpp": ["MISC"]}
        with self.assertRaisesRegex(SystemExit, "does not name MISC"):
            parity_matrix.typed_modules({"MISC"})
        parity_matrix.TYPED_MODULES = {"src/forms/npc/faction.cpp": ["ZZZZ"]}
        with self.assertRaisesRegex(SystemExit, "not in xedit_signatures.txt"):
            parity_matrix.typed_modules({"EYES"})


if __name__ == "__main__":
    unittest.main()

#!/usr/bin/env python3
"""Validation tests for the storage and explicit anchor keys of formlink_lists rows in formlink_schema_codegen.py."""

import contextlib
import io
import json
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parent))
import formlink_schema_codegen  # noqa: E402


def load(row):
    return load_rows([row])


def load_rows(rows):
    document = {
        "version": 1,
        "records": [{"signature": "TEST", "fields": [], "formlink_lists": rows}],
        "keyword_records": [],
        "target_unions": [{"name": "sigBaseObjects", "targets": ["STAT"]}],
    }
    with tempfile.TemporaryDirectory() as directory:
        path = Path(directory) / "fields.json"
        path.write_text(json.dumps(document), encoding="utf-8")
        return formlink_schema_codegen.load_lists(path)[0]


def row(**overrides):
    base = {
        "path": "TEST\\Links",
        "label": "Links",
        "subrecord": "PNAM",
        "targets": ["STAT"],
        "nullable": False,
        "mutation": "appendable",
    }
    base.update(overrides)
    return base


def segment(**overrides):
    base = {
        "storage": "packed_array",
        "counter": "CNTS",
        "counter_payload_size": 12,
        "segment_counters": [8, 4, 0],
        "segment_index": 0,
    }
    base.update(overrides)
    return row(**base)


class FormLinkListStorageTests(unittest.TestCase):
    def test_storage_defaults_to_per_subrecord(self):
        self.assertEqual(load(row())[0]["storage"], "per_subrecord")

    def test_packed_array_storage_is_accepted(self):
        self.assertEqual(load(row(storage="packed_array"))[0]["storage"], "packed_array")

    def test_unknown_storage_is_rejected(self):
        with self.assertRaisesRegex(ValueError, "unsupported FormLink list storage"):
            load(row(storage="bogus"))

    def test_explicit_anchor_predecessors_replace_sibling_order(self):
        anchored = load(row(storage="packed_array", anchor_predecessors=["EDID"]))[0]
        self.assertEqual(anchored["anchor_predecessors"], ["EDID"])
        self.assertEqual(anchored["anchor_successors"], [])

    def test_explicit_anchor_must_be_signatures(self):
        with self.assertRaisesRegex(ValueError, "anchor_predecessors must be signatures"):
            load(row(anchor_predecessors=["EDIDX"]))


class FormLinkListSegmentTests(unittest.TestCase):
    def test_segment_keys_are_parsed_together(self):
        parsed = load(segment())[0]
        self.assertEqual(parsed["counter"], "CNTS")
        self.assertEqual(parsed["segment"]["payload_size"], 12)
        self.assertEqual(parsed["segment"]["counters"], [8, 4, 0])
        self.assertEqual(parsed["segment"]["index"], 0)

    def test_segment_keys_must_be_complete(self):
        with self.assertRaisesRegex(ValueError, "segment keys must be declared together"):
            load(row(storage="packed_array", counter="CNTS", segment_index=0))

    def test_segment_requires_packed_array_storage(self):
        with self.assertRaisesRegex(ValueError, "segments require packed_array storage"):
            load(segment(storage="per_subrecord"))

    def test_segment_requires_a_counter(self):
        with self.assertRaisesRegex(ValueError, "segments require a counter subrecord"):
            load(segment(counter=""))

    def test_counter_payload_size_must_be_a_multiple_of_four(self):
        with self.assertRaisesRegex(ValueError, "counter_payload_size must be a positive multiple of four"):
            load(segment(counter_payload_size=10, segment_counters=[0, 4, 8]))

    def test_segment_counters_must_fit_the_payload(self):
        with self.assertRaisesRegex(ValueError, "must fit the counter payload"):
            load(segment(counter_payload_size=8, segment_counters=[8, 4, 0], segment_index=0))

    def test_segment_counters_must_not_repeat(self):
        with self.assertRaisesRegex(ValueError, "duplicate offsets"):
            load(segment(segment_counters=[4, 4, 0]))

    def test_segment_index_must_index_the_counters(self):
        with self.assertRaisesRegex(ValueError, "segment_index must index segment_counters"):
            load(segment(segment_index=3))

    def test_sibling_segments_must_share_one_counter_layout(self):
        with self.assertRaisesRegex(ValueError, "must share one counter layout"):
            load_rows([segment(segment_index=0), segment(path="TEST\\More", segment_index=1, segment_counters=[8, 0])])

    def test_sibling_segments_may_share_one_subrecord(self):
        rows = load_rows([segment(segment_index=0), segment(path="TEST\\More", segment_index=1)])
        self.assertEqual([entry["segment"]["index"] for entry in rows], [0, 1])

    def test_unsegmented_rows_still_may_not_share_a_subrecord(self):
        with self.assertRaisesRegex(ValueError, "duplicate FormLink list subrecord mapping"):
            load_rows([row(), row(path="TEST\\More")])

    def test_segmented_and_unsegmented_rows_may_not_share_a_subrecord(self):
        with self.assertRaisesRegex(ValueError, "duplicate FormLink list subrecord mapping"):
            load_rows([segment(segment_index=0), row(path="TEST\\More")])

    def test_render_emits_the_segment_table_and_descriptor_fields(self):
        rendered = formlink_schema_codegen.render(
            load_rows([segment(segment_index=1)]), [], [], [])
        self.assertIn("k_generated_packed_segment_counters[] = {\n  8,\n  4,\n  0,\n};", rendered)
        self.assertIn("Signature::from_string(\"CNTS\"), false, true, false, true, 0, 1, 0, 0, 0, 1, 0, 3, 12, 0, Signature{}, false}",
                      rendered)

    def test_counter_offset_requires_a_counter_and_no_segments(self):
        with self.assertRaisesRegex(ValueError, "requires a counter subrecord"):
            load_rows([row(path="TEST\\Counter", counter_offset=20)])
        with self.assertRaisesRegex(ValueError, "cannot be combined with segments"):
            load_rows([segment(segment_index=0, counter_offset=20)])
        rows = load_rows([row(path="TEST\\Counter", counter="CNTS", counter_offset=20)])
        self.assertEqual(rows[0]["counter_offset"], 20)

    def test_render_emits_the_counter_offset(self):
        rendered = formlink_schema_codegen.render(
            load_rows([row(path="TEST\\Counter", counter="CNTS", counter_offset=20)]), [], [], [])
        self.assertIn("Signature::from_string(\"CNTS\"), false, true, false, true, 0, 1, 0, 0, 0, 0, 0, 0, 0, 20, Signature{}, false}",
                      rendered)

    def test_element_tail_is_emitted_and_requires_per_subrecord_storage(self):
        rendered = formlink_schema_codegen.render(
            load_rows([row(element_tail="RNAM")]), [], [], [])
        self.assertIn('0, 0, 0, 0, 0, 0, 0, Signature::from_string("RNAM"), false}', rendered)
        with self.assertRaisesRegex(ValueError, "element_tail requires per_subrecord storage"):
            load(segment(element_tail="RNAM"))

    def test_sorted_is_boolean_and_emitted(self):
        rows = load_rows([row(sorted=True)])
        self.assertTrue(rows[0]["sorted"])
        rendered = formlink_schema_codegen.render(rows, [], [], [])
        self.assertIn("Signature{}, true}", rendered)
        self.assertFalse(load_rows([row()])[0]["sorted"])
        with self.assertRaisesRegex(ValueError, "sorted must be boolean"):
            load(row(sorted="yes"))

    def test_render_keeps_a_placeholder_without_segments(self):
        rendered = formlink_schema_codegen.render(load_rows([row()]), [], [], [])
        self.assertIn("k_generated_packed_segment_counters[] = {\n  std::uint32_t{},\n};", rendered)

    def test_render_is_one_source_file_with_span_accessors(self):
        rendered = formlink_schema_codegen.render(
            load_rows([row()]), [], [], [{"name": "sigBaseObjects", "targets": ["STAT"]}])
        self.assertNotIn("#include \"generated_", rendered)
        self.assertNotIn("inline constexpr", rendered)
        self.assertIn('#include "fo4/schema/formlink_lists.hpp"', rendered)
        self.assertIn("namespace fo4::schema {\nnamespace {", rendered)
        for element, name in formlink_schema_codegen.ACCESSORS:
            self.assertIn(f"std::span<const {element}> generated_{name}() noexcept "
                          f"{{ return k_generated_{name}; }}", rendered)

    def test_a_missing_sig_base_objects_union_gets_an_empty_accessor(self):
        rendered = formlink_schema_codegen.render(load_rows([row()]), [], [], [])
        self.assertIn("generated_sig_base_objects() noexcept { return {}; }", rendered)
        self.assertNotIn("k_generated_sig_base_objects", rendered)


class FormLinkCheckTests(unittest.TestCase):
    """--check must fail on a generated file that drifted or is missing."""

    def run_tool(self, *arguments):
        with mock.patch("sys.argv", ["formlink_schema_codegen.py", *arguments]), \
                contextlib.redirect_stdout(io.StringIO()) as captured:
            status = formlink_schema_codegen.main()
        return status, captured.getvalue()

    def written(self, directory):
        document = {
            "version": 1,
            "records": [
                {"signature": record, "fields": [], "formlink_lists": [
                    row(path=f"{record}\\Links", subrecord="PNAM",
                        targets=[f"T{index:03d}" for index in range(400)])]}
                for record in ("TEST", "TESU")
            ],
            "keyword_records": [],
            "target_unions": [{"name": "sigBaseObjects", "targets": ["STAT"]}],
        }
        schema = Path(directory) / "fields.json"
        schema.write_text(json.dumps(document), encoding="utf-8")
        output = Path(directory) / "generated_formlink_lists.cpp"
        status, text = self.run_tool("--schema", str(schema), "--output", str(output))
        self.assertEqual((status, text), (0, ""))
        return schema, output

    def test_check_reports_a_stale_file_and_the_writer_repairs_it(self):
        with tempfile.TemporaryDirectory() as directory:
            schema, output = self.written(directory)
            self.assertEqual(self.run_tool("--schema", str(schema), "--output", str(output),
                                           "--check"), (0, ""))
            output.write_text(output.read_text(encoding="utf-8") + "  // drift\n", encoding="utf-8")

            status, text = self.run_tool("--schema", str(schema), "--output", str(output), "--check")
            self.assertEqual(status, 1)
            self.assertIn(f"stale: {output}", text)

            self.assertEqual(self.run_tool("--schema", str(schema), "--output", str(output))[0], 0)
            self.assertEqual(self.run_tool("--schema", str(schema), "--output", str(output),
                                           "--check"), (0, ""))

    def test_check_reports_a_missing_file(self):
        with tempfile.TemporaryDirectory() as directory:
            schema, output = self.written(directory)
            output.unlink()
            status, text = self.run_tool("--schema", str(schema), "--output", str(output), "--check")
            self.assertEqual(status, 1)
            self.assertIn(f"stale: {output}", text)


if __name__ == "__main__":
    unittest.main()

#!/usr/bin/env python3
"""Layout extraction turns member marks into byte ranges, the unmapped conflict-mark report names a cause for every row, no mark outranks the rule that enforces it, and the aliases bind real rows."""

import copy
import json
import sys
import tempfile
import unittest
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))

import xedit_conflict_priority_codegen as codegen  # noqa: E402

SIGNATURES = "const\n  ACTI = 'ACTI';\n  DATA = 'DATA';\n  DNAM = 'DNAM';\n  XYZW = 'XYZW';\n"
COMMON = "unit wbDefinitionsCommon;\ninterface\nimplementation\nend.\n"
FO4 = """unit wbDefinitionsFO4;
interface
implementation
procedure DefineFO4;
begin
  wbRecord(ACTI, 'Test', [
    wbStruct(DATA, 'Data', [
      wbInteger('A', itU32),
      wbInteger('B', itU16, nil, cpBenign),
      wbFloat('C', cpIgnore),
      wbByteArray('D', 3, cpCritical)
    ]).SetOptionalFrom(2),
    wbArray(DNAM, 'List',
      wbStruct('Entry', [
        wbInteger('Key', itU8),
        wbInteger('Count', itU8, nil, cpBenign)
      ])),
    wbStruct(XYZW, 'After string', [
      wbString('Name'),
      wbInteger('Late', itU8, nil, cpBenign)
    ])
  ]);
end;
end.
"""


def extract_layout(files):
    with tempfile.TemporaryDirectory() as root:
        for name, text in files.items():
            (Path(root) / name).write_text(text, encoding="utf-8", newline="\n")
        return codegen.extract_layout(Path(root))


class LayoutExtractionTest(unittest.TestCase):
    def setUp(self):
        self.layout = extract_layout({"wbDefinitionsSignatures.pas": SIGNATURES,
                                      "wbDefinitionsCommon.pas": COMMON,
                                      "wbDefinitionsFO4.pas": FO4})
        self.by_field = {(m["subrecord"], m["field"]): m for m in self.layout["marks"]}

    def test_struct_members_get_running_offsets_and_widths(self):
        self.assertEqual(self.by_field[("DATA", "B")]["offset"], 4)
        self.assertEqual(self.by_field[("DATA", "B")]["width"], 2)
        self.assertEqual(self.by_field[("DATA", "C")]["offset"], 6)
        self.assertEqual(self.by_field[("DATA", "C")]["width"], 4)
        self.assertEqual(self.by_field[("DATA", "D")]["offset"], 10)
        self.assertEqual(self.by_field[("DATA", "D")]["width"], 3)

    def test_array_member_repeats_by_element_stride_to_the_end(self):
        entry = self.by_field[("DNAM", "Count")]
        self.assertEqual((entry["offset"], entry["width"], entry["stride"], entry["count"]),
                         (1, 1, 2, 0))

    def test_marks_behind_a_variable_size_member_get_no_range(self):
        self.assertNotIn(("XYZW", "Late"), self.by_field)

    def test_optional_from_becomes_a_byte_offset(self):
        self.assertEqual(
            [(row["record"], row["subrecord"], row["offset"])
             for row in self.layout["optional_structs"]],
            [("ACTI", "DATA", 6)])

    def test_ranges_keep_only_ignore_benign_and_critical(self):
        extraction = {"marks": [], "unresolved_registrations": []}
        rules, field_rules, _, ranges, optional, unmapped = codegen.render(
            extraction, HERE.parent / "schema" / "fallout4" / "fields.json", self.layout)
        self.assertEqual(
            sorted((row["offset"], row["width"], row["priority"]) for row in ranges
                   if row["subrecord"] == "DATA"),
            [(4, 2, "benign"), (6, 4, "ignore"), (10, 3, "critical")])
        self.assertEqual(optional, [("ACTI", "DATA", 6)])
        json.dumps(unmapped)

    def test_ref_records_are_registered_like_ordinary_records(self):
        fo4 = FO4.replace("wbRecord(ACTI", "wbRefRecord(ACTI")
        layout = extract_layout({"wbDefinitionsSignatures.pas": SIGNATURES,
                                 "wbDefinitionsCommon.pas": COMMON,
                                 "wbDefinitionsFO4.pas": fo4})
        self.assertEqual({(m["record"], m["subrecord"]) for m in layout["marks"]},
                         {("ACTI", "DATA"), ("ACTI", "DNAM")})


MODEL_FO4 = """unit wbDefinitionsFO4;
interface
implementation
function ModelInfo(const aSignature: TwbSignature): IwbRecordMemberDef;
begin
  if not wbDecodeTextureHashes then
    Exit(wbByteArray(aSignature, 'Model', 0, cpIgnore).SetDontShow(wbNeverShow));
  Result := wbByteArray(aSignature, 'Model', 0, cpCritical);
end;
procedure DefineFO4;
begin
  wbRecord(ACTI, 'Test', [ModelInfo(DATA)]);
  wbRefRecord(DNAM, 'Ref', [wbInteger('A', itU8, nil, cpBenign)]);
end;
end.
"""


def extract_marks(fo4):
    with tempfile.TemporaryDirectory() as root:
        files = {"wbDefinitionsSignatures.pas": SIGNATURES, "wbDefinitionsCommon.pas": COMMON,
                 "wbDefinitionsFO4.pas": fo4}
        for name, text in files.items():
            (Path(root) / name).write_text(text, encoding="utf-8", newline="")
        return codegen.extract(Path(root))


class MarkExtractionTest(unittest.TestCase):
    def test_wb_record_and_wb_ref_record_are_both_registrations(self):
        extraction = extract_marks(MODEL_FO4)
        self.assertEqual(extraction["registrations"], 2)
        self.assertEqual(extraction["records"], ["ACTI", "DNAM"])
        self.assertIn(("DNAM", "cpBenign"), {(m["record"], m["cp"]) for m in extraction["marks"]})

    def test_dead_undecoded_branch_does_not_add_a_mark(self):
        extraction = extract_marks(MODEL_FO4)
        self.assertEqual([m["cp"] for m in extraction["marks"] if m["record"] == "ACTI"],
                         ["cpCritical"])



SCHEMA = HERE.parent / "schema" / "fallout4"
DISPOSITIONS = {"not_mappable", "typed_decoder", "derived_count", "not_fo4", "subrecord_rule_matches", "unmodelled_arm_rule", "rule_is_stricter", "real_gap"}
MARKS = json.loads((SCHEMA / "xedit_conflict_priority_marks.json").read_text(encoding="utf-8"))
LAYOUT = json.loads((SCHEMA / "xedit_conflict_layout.json").read_text(encoding="utf-8"))


def render(marks=MARKS):
    return codegen.render(marks, SCHEMA / "fields.json", LAYOUT)


class ConflictPriorityCodegenTest(unittest.TestCase):
    def test_report_is_committed_and_no_mark_outranks_its_enforced_rule(self):
        _, _, arm_rules, _, _, unmapped = render()
        self.assertEqual(json.loads((SCHEMA / "xedit_conflict_unmapped.json").read_text(encoding="utf-8"))["unmapped"], unmapped)
        arms = {(rule["record"], rule["subrecord"]): rule["priority"] for rule in arm_rules}
        for row in unmapped:
            self.assertIn(row["disposition"], DISPOSITIONS, row)
            self.assertNotEqual(row["disposition"], "real_gap", row)
            if row["disposition"] in ("subrecord_rule_matches", "rule_is_stricter", "unmodelled_arm_rule"):
                self.assertNotEqual(row["reason"], codegen.NO_FIELD_ROWS, row)
                enforced = arms[(row["record"], row["subrecord"])] if row["disposition"] == "unmodelled_arm_rule" else row["subrecord_rule"]
                self.assertLessEqual(codegen.PRIORITY_RANK[row["priority"]], codegen.PRIORITY_RANK[enforced], row)
        self.assertEqual((len(arm_rules), set(arms.values()), arms[("MSTT", "DMDT")], arms[("TACT", "DMDT")]), (25, {"critical"}, "critical", "critical"))
        causes = {(row["record"], row["subrecord"]): row["disposition"] for row in unmapped}
        self.assertEqual((causes[("WRLD", "RNAM")], causes[("NAVM", "NVNM")]), ("not_mappable", "typed_decoder"))

    def test_a_critical_mark_no_rule_enforces_is_a_real_gap(self):
        marks = copy.deepcopy(MARKS)
        mark = next(row for row in marks["marks"] if row["record"] == "WEAP" and row["subrecord"] == "DMDT" and row["priority"] == "critical")
        marks["marks"].append(dict(mark, field="Unbound", path=["Nowhere"], origin="test:1"))
        gaps = [(row["record"], row["subrecord"], row["field"]) for row in render(marks)[5] if row["disposition"] == "real_gap"]
        self.assertEqual(gaps, [("WEAP", "DMDT", "Unbound")])

    def test_aliases_bind_scalar_rows_that_exist(self):
        _, field_rules, _, _, _, unmapped = render()
        bound = {(rule["record"], rule["subrecord"], rule["path"]): rule["priority"] for rule in field_rules}
        self.assertEqual(bound[("WEAP", "OBTS", "WEAP\\ObjectTemplateIncludeCount")], "benign")
        self.assertEqual(bound[("WRLD", "MHDT", "WRLD\\MaxHeightMinX")], "benign")
        self.assertEqual(bound[("WRLD", "CLSZ", "WRLD\\CellSize")], "ignore")
        self.assertEqual(bound[("LCTN", "ACPR", "LCTN\\AddedPersistReferenceGridY")], "benign")
        left = {(row["record"], row["subrecord"], row["field"]) for row in unmapped}
        self.assertFalse({("WEAP", "OBTS", "Include Count"), ("LCTN", "LCSR", "Grid X")} & left)
        self.assertIn(("LCTN", "LCSR", "Ref"), left)



if __name__ == "__main__":
    unittest.main()

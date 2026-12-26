#include "debug_tools_plugins.hpp"

#include <fo4/io/atomic_write.hpp>
#include <fo4/plugin/mutation.hpp>
#include <fo4/plugin/writer.hpp>
#include <fo4/plugin_core/reader.hpp>
#include <fo4/plugin_core/visit.hpp>
#include <fo4/schema/field_address.hpp>
#include <fo4/schema/scalar.hpp>
#include "fo4/io/path_text.hpp"

#include <algorithm>
#include <cctype>
#include <functional>
#include <optional>
#include <span>
#include <stdexcept>
#include <utility>

namespace radicle_debug_tools {
namespace {

namespace fs = std::filesystem;
constexpr std::size_t kMaxCarriers = 8;
using fo4::schema::ScalarFieldDescriptor;
using fo4::schema::ScalarStorage;

struct SubBytes {
    fo4::Signature signature;
    std::vector<std::byte> data;
};
using Snapshot = std::vector<SubBytes>;

Snapshot snapshotOf(const fo4::Record& record) {
    Snapshot out;
    out.reserve(record.subrecords.size());
    for (const auto& subrecord : record.subrecords) out.push_back({subrecord.signature, subrecord.data});
    return out;
}

bool sameRecord(const Snapshot& before, const fo4::Record& after) {
    if (before.size() != after.subrecords.size()) return false;
    for (std::size_t i = 0; i < before.size(); ++i) {
        if (before[i].signature != after.subrecords[i].signature || before[i].data != after.subrecords[i].data) return false;
    }
    return true;
}

const fo4::Record& mustFind(const fo4::Plugin& plugin, const fo4::FormKey& key) {
    const auto* record = fo4::find_record(plugin, key);
    if (record == nullptr) throw std::runtime_error("the record " + key.to_string() + " is no longer in the plugin");
    return *record;
}

std::optional<fo4::schema::FieldSlot> slotOf(const fo4::Record& record, const ScalarFieldDescriptor& field) {
    const auto resolved =
        fo4::schema::resolve_field_slots(record, fo4::schema::scalar_field_shape(field.scalar), field.scalar.address);
    if (resolved.duplicate || resolved.malformed || resolved.slots.empty()) return std::nullopt;
    const auto slot = resolved.slots[0];
    if (!slot.valid) return std::nullopt;
    return slot;
}

// Constraint: a row decodes the slot it resolves to, so a repeated or strided row reads the element its index names.
std::string decodeRow(const fo4::Record& record, const ScalarFieldDescriptor& field) {
    const auto slot = slotOf(record, field);
    if (!slot || slot->subrecord >= record.subrecords.size()) return {};
    const auto bytes = fo4::schema::scalar_slot_bytes(record.subrecords[slot->subrecord].data, *slot, field.scalar);
    if (bytes.empty()) return {};
    return fo4::schema::decode_scalar(bytes, field.scalar);
}

struct Span {
    std::size_t subrecord{0};
    std::size_t offset{0};
    std::size_t width{0};
};

std::size_t rowWidth(const fo4::Record& record, const ScalarFieldDescriptor& field, const fo4::schema::FieldSlot& slot) {
    if (slot.subrecord >= record.subrecords.size()) return 0;
    const auto width = fo4::schema::scalar_storage_size(field.scalar.storage);
    return width == 0 ? record.subrecords[slot.subrecord].data.size() : width;
}

bool overlaps(const Span& left, const Span& right) {
    if (left.subrecord != right.subrecord) return false;
    if (left.width == 0 || right.width == 0) return left.offset == right.offset;
    return left.offset < right.offset + right.width && right.offset < left.offset + left.width;
}

// Constraint: only the four WRLD bounds rows on NAM0 and NAM9 resize a grid, and only OFST and CLSZ (and XXXX) follow it.
bool resizesWorldGrid(const ScalarFieldDescriptor& field, fo4::Signature changed) {
    if (field.record != fo4::Signature::from_string("WRLD")) return false;
    if (field.scalar.subrecord != fo4::Signature::from_string("NAM0") &&
        field.scalar.subrecord != fo4::Signature::from_string("NAM9")) {
        return false;
    }
    return changed == fo4::Signature::from_string("OFST") || changed == fo4::Signature::from_string("CLSZ") ||
           changed == fo4::Signature::from_string("XXXX");
}

// Constraint: Radicle refuses a WRLD bounds value that leaves no grid or too large a grid, and only that refusal skips the candidate; any other setter error on a bounds row, a malformed OFST or CLSZ included, fails the run. The texts are field_writer.cpp's, so a reworded refusal fails loudly rather than passing.
bool refusesWorldGridShape(const ScalarFieldDescriptor& field, const fo4::schema::ScalarError& error) {
    if (!resizesWorldGrid(field, fo4::Signature::from_string("OFST"))) return false;
    const std::string_view text = error.what();
    return text == "WRLD bounds do not describe a grid" || text == "WRLD bounds describe a grid that is too large";
}

std::vector<std::string> candidates(const ScalarFieldDescriptor& field) {
    std::vector<std::string> out;
    if (!field.scalar.names.empty()) {
        for (const auto& name : field.scalar.names) out.push_back(std::to_string(name.value));
        return out;
    }
    if (field.scalar.storage == ScalarStorage::f32) return {"0.5", "-0.5", "2.5", "1.5"};
    return {"1", "2", "3", "0", "7", "42"};
}

bool insideBounds(const ScalarFieldDescriptor& field, const std::string& value) {
    const auto number = std::stod(value);
    return number >= field.scalar.minimum && number <= field.scalar.maximum;
}

struct Tally {
    std::size_t rows{0};
    std::size_t exercised{0};
    std::size_t wholePayload{0};
    std::size_t derived{0};
    std::size_t absent{0};
    std::size_t unresolved{0};
    std::size_t noCandidate{0};
    std::size_t structural{0};
};

struct EditedRow {
    ScalarFieldDescriptor field;
    fo4::FormKey key;
    std::string expected;
};

struct EditedRecord {
    fo4::FormKey key;
    Snapshot before;
    std::vector<Span> spans;
};

struct RowEdits {
    Tally tally;
    std::vector<EditedRow> rows;
    std::vector<EditedRecord> records;
    std::vector<std::string> failures;
    bool aborted{false};
};

struct Choice {
    fo4::FormKey key;
    Span span;
};

// The first record that carries the row and has a slot no earlier row edited; carried is set if any record holds it.
std::optional<Choice> chooseRecord(const fo4::Plugin& edited, const std::vector<fo4::FormKey>& keys,
                                   const ScalarFieldDescriptor& field, const RowEdits& e, bool& carried) {
    std::size_t carriers = 0;
    for (const auto& key : keys) {
        const auto count = fo4::record_field_count(edited, key, field);
        if (!count || *count == 0) continue;
        carried = true;
        if (++carriers > kMaxCarriers) break;
        const auto& current = mustFind(edited, key);
        const auto slot = slotOf(current, field);
        if (!slot) continue;
        const Span span{slot->subrecord, slot->offset, rowWidth(current, field, *slot)};
        const bool taken = std::any_of(e.records.begin(), e.records.end(), [&](const EditedRecord& record) {
            return record.key == key && std::any_of(record.spans.begin(), record.spans.end(),
                                                    [&](const Span& earlier) { return overlaps(earlier, span); });
        });
        if (!taken) return Choice{key, span};
    }
    return std::nullopt;
}

struct Applied {
    std::string value;
    std::string decoded;
};

// Tries candidate values until one changes what the row decodes to, reverting the ones that do not.
std::optional<Applied> applyCandidate(fo4::Plugin& edited, const fo4::FormKey& key, const ScalarFieldDescriptor& field,
                                      RowEdits& e) {
    const auto original = decodeRow(mustFind(edited, key), field);
    for (const auto& candidate : candidates(field)) {
        if (!insideBounds(field, candidate) || candidate == original) continue;
        auto status = fo4::ScalarMutationStatus::unchanged;
        try {
            status = fo4::set_record_scalar(edited, key, field, 0, candidate);
        } catch (const fo4::schema::ScalarError& error) {
            if (refusesWorldGridShape(field, error)) continue;
            e.failures.push_back("the setter threw for " + std::string(field.path) + " on " + key.to_string() + ": " +
                                 error.what());
            e.aborted = true;
            return std::nullopt;
        }
        if (status != fo4::ScalarMutationStatus::updated) continue;
        const auto decoded = decodeRow(mustFind(edited, key), field);
        if (!decoded.empty() && decoded != original) return Applied{candidate, decoded};
        auto reverted = fo4::ScalarMutationStatus::unchanged;
        std::string why;
        try {
            reverted = fo4::set_record_scalar(edited, key, field, 0, original);
        } catch (const fo4::schema::ScalarError& error) {
            why = std::string(": ") + error.what();
        }
        if (reverted != fo4::ScalarMutationStatus::updated) {
            e.failures.push_back("could not revert a rejected candidate for " + std::string(field.path) + " on " +
                                 key.to_string() + why);
            e.aborted = true;
            return std::nullopt;
        }
    }
    return std::nullopt;
}

// False when the record lost the subrecord the row resolved to.
bool checkWrittenSlot(const fo4::Record& probe, const ScalarFieldDescriptor& field, const Choice& choice,
                      const std::string& applied, RowEdits& e) {
    const auto& span = choice.span;
    if (span.subrecord >= probe.subrecords.size()) {
        e.failures.push_back(std::string(field.path) + " resolved a subrecord the record no longer has");
        return false;
    }
    const auto& payload = probe.subrecords[span.subrecord].data;
    if (probe.subrecords[span.subrecord].signature != field.scalar.subrecord) {
        e.failures.push_back(std::string(field.path) + " resolved a subrecord other than " +
                             field.scalar.subrecord.to_string());
    }
    const auto encoded = fo4::schema::encode_scalar(applied, field.scalar);
    if (span.offset + encoded.size() > payload.size() ||
        !std::equal(encoded.begin(), encoded.end(), payload.begin() + static_cast<std::ptrdiff_t>(span.offset))) {
        e.failures.push_back("wrote " + std::string(field.path) + " off its declared slot on " + choice.key.to_string());
    }
    if (field.scalar.address.stride == 0 && field.scalar.address.array_offset == 0 &&
        field.scalar.address.segment.count == 0 && span.offset != field.scalar.offset) {
        e.failures.push_back(std::string(field.path) + " resolved a slot other than its declared position");
    }
    return true;
}

void editRow(fo4::Plugin& edited, const std::vector<fo4::FormKey>& keys, const ScalarFieldDescriptor& field,
             RowEdits& e) {
    bool carried = false;
    const auto choice = chooseRecord(edited, keys, field, e, carried);
    if (!carried) {
        ++e.tally.absent;
        return;
    }
    if (!choice) {
        ++e.tally.unresolved;
        return;
    }
    const auto& key = choice->key;
    auto record = std::find_if(e.records.begin(), e.records.end(),
                               [&](const EditedRecord& candidate) { return candidate.key == key; });
    std::optional<Snapshot> fresh;
    if (record == e.records.end()) fresh = snapshotOf(mustFind(edited, key));
    const auto applied = applyCandidate(edited, key, field, e);
    if (e.aborted) return;
    if (!applied) {
        ++e.tally.noCandidate;
        return;
    }
    if (fresh) {
        e.records.push_back({key, std::move(*fresh), {}});
        record = e.records.end() - 1;
    }
    if (!checkWrittenSlot(mustFind(edited, key), field, *choice, applied->value, e)) return;
    record->spans.push_back(choice->span);
    e.rows.push_back({field, key, applied->decoded});
    ++e.tally.exercised;
}

// True when the row is not one this harness edits, counting the reason.
bool skippedRow(const ScalarFieldDescriptor& field, Tally& tally) {
    if (field.record == fo4::Signature::from_string("ARMA") &&
        field.scalar.subrecord == fo4::Signature::from_string("BSMP")) {
        ++tally.structural;
    } else if (field.scalar.storage == ScalarStorage::zstring || field.scalar.storage == ScalarStorage::fixed_string ||
               field.scalar.storage == ScalarStorage::bytes) {
        ++tally.wholePayload;
    } else if (fo4::schema::is_derived_scalar_row(field.record, field.scalar.subrecord) ||
               fo4::schema::is_object_template_count_row(field)) {
        ++tally.derived;
    } else {
        return false;
    }
    return true;
}

void editRows(fo4::Plugin& edited, const std::vector<fo4::FormKey>& keys, std::span<const ScalarFieldDescriptor> rows,
              RowEdits& e) {
    for (const auto& field : rows) {
        ++e.tally.rows;
        if (skippedRow(field, e.tally)) continue;
        editRow(edited, keys, field, e);
        if (e.aborted) return;
    }
}

void verifyRows(const fo4::Plugin& edited, const fo4::Plugin& reread, RowEdits& e) {
    for (const auto& record : e.records) {
        if (record.spans.empty()) continue;
        const auto name = record.key.to_string();
        const auto* written = fo4::find_record(edited, record.key);
        if (written == nullptr) {
            e.failures.push_back(name + " is missing from the edited plugin");
            continue;
        }
        const auto afterEdit = snapshotOf(*written);
        if (record.before.size() != afterEdit.size()) {
            e.failures.push_back("changed the subrecord count of " + name);
            continue;
        }
        if (sameRecord(record.before, *written)) e.failures.push_back("wrote nothing to " + name);
        const auto* restored = fo4::find_record(reread, record.key);
        if (restored == nullptr) {
            e.failures.push_back(name + " is missing after the write");
            continue;
        }
        if (!sameRecord(afterEdit, *restored)) e.failures.push_back(name + " did not re-read byte for byte");
        for (std::size_t i = 0; i < record.before.size(); ++i) {
            if (record.before[i].data == afterEdit[i].data) continue;
            bool named = false;
            for (const auto& row : e.rows) {
                if (row.key != record.key) continue;
                if (row.field.scalar.subrecord == record.before[i].signature) named = true;
                if (resizesWorldGrid(row.field, record.before[i].signature)) named = true;
            }
            if (!named) {
                e.failures.push_back("changed " + record.before[i].signature.to_string() + " on " + name +
                                     " which no edited row names");
            }
        }
        for (const auto& row : e.rows) {
            if (row.key != record.key) continue;
            if (decodeRow(*restored, row.field) != row.expected) {
                e.failures.push_back("lost " + std::string(row.field.path) + " across the write on " + name);
            }
        }
    }
}

void rowRoundtripBody(Ctx& c, Row& d, const std::function<void(const char*, std::string)>& finish) {
    std::string family = c.param("family");
    const bool shape = family.size() == 4 && std::all_of(family.begin(), family.end(), [](unsigned char ch) {
                           return std::isalnum(ch) != 0 || ch == '_';
                       });
    if (!shape) return finish("error", "The family must be a four-character record signature such as KEYM.");
    for (auto& ch : family) ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
    const auto signature = fo4::Signature::from_string(family);

    const auto source = c.path("source");
    if (source.empty()) return finish("skip", "The plugin file was not found in the load order or the Data folder.");
    const std::string scope =
        " Scalar rows of one record signature only: link rows, link lists and editor ID length changes are not run.";

    auto edited = fo4::read_plugin_file(source);
    const auto rows = fo4::schema::scalar_fields(signature);
    if (rows.empty()) {
        return finish("unsupported", "The schema has no scalar rows for " + family + ", so there is nothing to edit.");
    }
    std::vector<fo4::FormKey> keys;
    fo4::visit_records(std::as_const(edited), [&](const fo4::Record& record) {
        if (record.header.signature == signature) keys.push_back(record.form_key);
    });
    if (keys.empty()) return finish("unsupported", "The plugin has no " + family + " record, so no row can be edited.");

    RowEdits edits;
    editRows(edited, keys, rows, edits);
    const auto& t = edits.tally;
    const std::string tallyText = std::to_string(t.exercised) + " of " + std::to_string(t.rows) + " row(s) edited (" +
                                  std::to_string(t.absent) + " carried by no record, " + std::to_string(t.derived) +
                                  " derived count, " + std::to_string(t.wholePayload) + " whole-payload, " +
                                  std::to_string(t.structural) + " structural, " + std::to_string(t.noCandidate) +
                                  " with no usable candidate, " + std::to_string(t.unresolved) + " unresolved).";
    d.left = Side{"edited rows", fo4::io::utf8(source),
                  std::to_string(t.exercised) + " row(s) on " + std::to_string(edits.records.size()) + " record(s)"};
    if (edits.aborted) {
        for (const auto& failure : edits.failures) d.diff(failure);
        return finish("fail", "Editing stopped at the first setter failure, so nothing was written. " + tallyText + scope);
    }
    if (t.exercised == 0 && !edits.failures.empty()) {
        for (const auto& failure : edits.failures) d.diff(failure);
        return finish("fail", std::to_string(edits.failures.size()) + " check(s) failed while editing, so nothing was written. " + tallyText + scope);
    }
    if (t.exercised == 0) {
        return finish("unsupported",
                      "No " + family + " row could be exercised on this plugin: the harness needs a record that carries a row, resolves its slot and takes a candidate value. " +
                          tallyText);
    }

    std::error_code ec;
    if (c.scratch.empty() || !fs::create_directory(c.scratch, ec) || ec) {
        return finish("error", ec ? "The fresh scratch folder could not be created: " + ec.message()
                                  : "The fresh scratch folder could not be created (it may already exist), so nothing was written.");
    }
    [[maybe_unused]] const EmptyScratchCleanup cleanup{c.scratch};
    const auto bytes = fo4::write_plugin(edited, source);
    const auto target = c.scratch / source.filename();
    auto staged = fo4::io::StagedFile::create(target);
    staged.write(bytes);
    staged.finish();
    if (!std::move(staged).commit_if_absent()) {
        return finish("error", "The scratch file already existed and was not replaced.");
    }
    d.outputs.push_back(fo4::io::utf8(target));
    d.right = Side{"written and re-read", fo4::io::utf8(target), std::to_string(bytes.size()) + " bytes"};

    const auto reread = fo4::read_plugin_file(target);
    verifyRows(edited, reread, edits);
    for (const auto& failure : edits.failures) d.diff(failure);
    const std::string kept =
        " The edited copy stays in the scratch folder under the plugin's own file name; it holds changed values and must not be put in a Data folder.";
    if (!edits.failures.empty()) {
        return finish("fail", std::to_string(edits.failures.size()) + " round trip check(s) failed. " + tallyText + scope + kept);
    }
    if (t.unresolved > 0) {
        return finish("unverified",
                      "Every edited row survived the write, but " + std::to_string(t.unresolved) +
                          " carried row(s) resolved no free slot on the records that carry them; the harness requires none on Fallout4.esm, and on another plugin this may be a modded layout. " +
                          tallyText + scope + kept);
    }
    finish("pass", "Every edited row was written, re-read from disk and compared: same subrecord count, only the named subrecords changed, each value decoded back. " +
                       tallyText + scope + kept);
}

}  // namespace

void plugin_row_roundtrip(Ctx& c, Row& d) {
  const std::function<void(const char*, std::string)> finish = [&](const char* status, std::string detail) {
    d.set(status, std::move(detail));
  };
  try {
    rowRoundtripBody(c, d, finish);
  } catch (const std::exception& error) {
    d.diffs.clear();
    finish("error", std::string("The round trip stopped: ") + error.what());
  }
}

}  // namespace radicle_debug_tools

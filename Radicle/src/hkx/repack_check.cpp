#include "fo4/hkx/animation.hpp"

#include <algorithm>
#include <cstddef>
#include <span>
#include <string>
#include <vector>

namespace fo4::hkx {
namespace {

bool same_fixups(const std::vector<HkxLocalFixup>& a, const std::vector<HkxLocalFixup>& b) {
  return std::equal(a.begin(), a.end(), b.begin(), b.end(), [](const HkxLocalFixup& x, const HkxLocalFixup& y) {
    return x.source == y.source && x.destination == y.destination;
  });
}

bool same_fixups(const std::vector<HkxRemoteFixup>& a, const std::vector<HkxRemoteFixup>& b) {
  return std::equal(a.begin(), a.end(), b.begin(), b.end(), [](const HkxRemoteFixup& x, const HkxRemoteFixup& y) {
    return x.source == y.source && x.section == y.section && x.destination == y.destination;
  });
}

// Constraint: the rewrite pads section data to 16 with 0xFF, so a longer reread tail must be filler.
bool same_section_data(const std::vector<std::byte>& before, const std::vector<std::byte>& after) {
  if (after.size() < before.size() || !std::equal(before.begin(), before.end(), after.begin())) return false;
  return std::all_of(after.begin() + static_cast<std::ptrdiff_t>(before.size()), after.end(),
                     [](std::byte value) { return value == std::byte{0xFF}; });
}

}  // namespace

std::string first_packfile_difference(const HkxPackfile& a, const HkxPackfile& b) {
  if (a.user_tag != b.user_tag) return "user tag differs";
  if (a.file_version != b.file_version) return "file version differs";
  if (a.pointer_size != b.pointer_size) return "pointer size differs";
  if (a.class_names_section != b.class_names_section || a.data_section != b.data_section) {
    return "class-name or data section index differs";
  }
  if (a.sections.size() != b.sections.size()) return "section count differs";
  for (std::size_t i = 0; i < a.sections.size(); ++i) {
    const auto at = "section " + std::to_string(i) + " ";
    if (a.sections[i].tag != b.sections[i].tag) return at + "tag differs";
    if (!same_section_data(a.sections[i].data, b.sections[i].data)) return at + "data differs";
    if (!same_fixups(a.sections[i].local_fixups, b.sections[i].local_fixups)) return at + "local fixups differ";
    if (!same_fixups(a.sections[i].global_fixups, b.sections[i].global_fixups)) return at + "global fixups differ";
    if (!same_fixups(a.sections[i].virtual_fixups, b.sections[i].virtual_fixups)) return at + "virtual fixups differ";
  }
  if (a.objects.size() != b.objects.size()) return "object count differs";
  for (std::size_t i = 0; i < a.objects.size(); ++i) {
    const auto& x = a.objects[i];
    const auto& y = b.objects[i];
    if (x.offset != y.offset || x.signature != y.signature || x.class_name != y.class_name) {
      return "object " + std::to_string(i) + " differs";
    }
  }
  return {};
}

HkxRepackReport repack_check(std::span<const std::byte> bytes) {
  HkxRepackReport report;
  report.source_size = bytes.size();
  HkxPackfile before;
  report.status = read_packfile(bytes, before);
  if (report.status != HkxStatus::Ok) return report;

  std::vector<std::byte> rewritten;
  report.status = rewrite_packfile(bytes, before, rewritten);
  if (report.status != HkxStatus::Ok) {
    report.verdict = report.status == HkxStatus::UnsupportedLayout ? HkxRepackVerdict::Refused
                                                                    : HkxRepackVerdict::RewriteFailed;
    return report;
  }
  report.rewritten_size = rewritten.size();
  report.bytes_identical = rewritten.size() == bytes.size() && std::equal(bytes.begin(), bytes.end(), rewritten.begin());

  HkxPackfile after;
  report.status = read_packfile(rewritten, after);
  if (report.status != HkxStatus::Ok) {
    report.verdict = HkxRepackVerdict::RereadFailed;
    return report;
  }
  report.difference = first_packfile_difference(before, after);
  report.verdict = report.difference.empty() ? HkxRepackVerdict::Equal : HkxRepackVerdict::Differs;
  return report;
}

}  // namespace fo4::hkx

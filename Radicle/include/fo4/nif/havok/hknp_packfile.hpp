#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace fo4::nif {

struct HknpLocalFixup {
  std::uint32_t source{0};
  std::uint32_t target{0};
};

struct HknpGlobalFixup {
  std::uint32_t source{0};
  std::uint32_t object{0};
};

struct HknpPackObject {
  std::string class_name;
  std::vector<std::byte> bytes;
  std::vector<HknpLocalFixup> local;
  std::vector<HknpGlobalFixup> global;
};

struct HknpClassName {
  std::uint32_t hash{0};
  std::string name;
};

struct HknpPackfile {
  std::vector<HknpClassName> classes;
  std::vector<HknpPackObject> objects;
  std::uint32_t global_fixup_bytes{0};
  std::vector<std::byte> header_tail;
};

HknpPackfile read_hknp_packfile(std::span<const std::byte> bytes);

std::vector<std::byte> write_hknp_packfile(const HknpPackfile& pack);

}

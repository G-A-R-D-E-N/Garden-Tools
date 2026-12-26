/**************************************************************************/
/*  baker_water_store.cpp                                                 */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             GODOT ENGINE                               */
/*                        https://godotengine.org                         */
/**************************************************************************/
/* Copyright (c) 2014-present Godot Engine contributors (see AUTHORS.md). */
/* Copyright (c) 2007-2014 Juan Linietsky, Ariel Manzur.                  */
/*                                                                        */
/* Permission is hereby granted, free of charge, to any person obtaining  */
/* a copy of this software and associated documentation files (the        */
/* "Software"), to deal in the Software without restriction, including    */
/* without limitation the rights to use, copy, modify, merge, publish,    */
/* distribute, sublicense, and/or sell copies of the Software, and to     */
/* permit persons to whom the Software is furnished to do so, subject to  */
/* the following conditions:                                              */
/*                                                                        */
/* The above copyright notice and this permission notice shall be         */
/* included in all copies or substantial portions of the Software.        */
/*                                                                        */
/* THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,        */
/* EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF     */
/* MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. */
/* IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY   */
/* CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,   */
/* TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE      */
/* SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.                 */
/**************************************************************************/

#include "baker_water_store.h"

#include "core/crypto/crypto_core.h"
#include "core/os/os.h"
#include "garden_baker_json.h"
#include "garden_baker_world_batch_io.h"
#include "garden_baker_world_extras_parse.h"
#include "garden_baker_world_json.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>
#include <map>
#include <queue>
#include <set>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace GardenBakerWorldExtras {

namespace {

constexpr int32_t k_format = 1;
constexpr int32_t k_algorithm_version = 4;
constexpr int32_t k_binary_version = 1;
constexpr int32_t k_chunk_level = 4;
constexpr int32_t k_max_types = 64;
constexpr int32_t k_land_verts = 33;
constexpr int32_t k_default_skirt_cells = 64;
constexpr float k_default_height_sentinel = 2147483648.0f;

constexpr uint16_t k_flag_no_lod_water = 1;
constexpr uint16_t k_flag_custom_height = 2;
constexpr uint16_t k_flag_custom_type = 4;
constexpr uint16_t k_flag_no_land = 8;
constexpr uint16_t k_flag_submerged = 16;

constexpr int64_t k_max_grid_cells = 1LL << 24;

using CellCoord = std::pair<int32_t, int32_t>;

struct CellCoordHash {
	size_t operator()(const CellCoord &p_c) const noexcept {
		uint64_t k = (uint64_t(uint32_t(p_c.first)) << 32) | uint64_t(uint32_t(p_c.second));
		k ^= k >> 30;
		k *= 0xbf58476d1ce4e5b9ULL;
		k ^= k >> 27;
		k *= 0x94d049bb133111ebULL;
		return size_t(k ^ (k >> 31));
	}
};

struct WaterDomain {
	int32_t origin_x = 0;
	int32_t origin_y = 0;
	int32_t width = 0;
	int32_t height = 0;

	int32_t max_x() const { return origin_x + width - 1; }
	int32_t max_y() const { return origin_y + height - 1; }
	bool contains(int32_t p_x, int32_t p_y) const {
		return p_x >= origin_x && p_y >= origin_y && p_x <= max_x() && p_y <= max_y();
	}
	int64_t grid_index(int32_t p_x, int32_t p_y) const {
		return int64_t(p_y - origin_y) * width + int64_t(p_x - origin_x);
	}
};

struct WetCell {
	int32_t x = 0;
	int32_t y = 0;
	float height = 0.0f;
	uint8_t type = 0;
	uint16_t flags = 0;
};

struct PlacedEntry {
	std::string form_key;
	uint8_t type = 0;
	uint8_t flags = 0;
	float fade_distance = 0.0f;
	std::vector<float> triangles;
};

struct StepEntry {
	int32_t x = 0;
	int32_t y = 0;
	int32_t nx = 0;
	int32_t ny = 0;
	float height = 0.0f;
	float neighbour_height = 0.0f;
	int32_t exposed = 0;
};

struct LandSample {
	bool present = false;
	float min_h = 0.0f;
	float max_h = 0.0f;
	std::vector<float> samples; // optional 33*33
};

bool is_default_height(bool p_has, float p_h) {
	return !p_has || !std::isfinite(p_h) || std::fabs(p_h) >= k_default_height_sentinel;
}

float effective_height(bool p_has, float p_h, float p_default) {
	return is_default_height(p_has, p_h) ? p_default : p_h;
}

bool read_opt_float(
		const Dictionary &p_d,
		const char *p_key,
		bool &r_has,
		float &r_val,
		std::string &r_err,
		bool p_require_finite_f32 = true) {
	r_has = false;
	r_val = 0.0f;
	if (!p_d.has(p_key)) {
		return true;
	}
	const Variant &v = p_d[p_key];
	if (v.get_type() == Variant::NIL) {
		return true;
	}
	if (v.get_type() != Variant::INT && v.get_type() != Variant::FLOAT) {
		r_err = std::string("Field '") + p_key + "' must be a number or null";
		return false;
	}
	const float narrow = static_cast<float>(double(v));
	if (p_require_finite_f32 && !std::isfinite(narrow)) {
		r_err = std::string("Field '") + p_key + "' must be a finite float32 value";
		return false;
	}
	r_has = true;
	r_val = narrow;
	return true;
}

bool read_opt_i32(const Dictionary &p_d, const char *p_key, int32_t &r_val, std::string &r_err) {
	if (!p_d.has(p_key) || p_d[p_key].get_type() == Variant::NIL) {
		return true;
	}
	const Variant &v = p_d[p_key];
	if (v.get_type() != Variant::INT && v.get_type() != Variant::FLOAT) {
		r_err = std::string("Field '") + p_key + "' must be an integer";
		return false;
	}
	const double dv = double(v);
	if (!std::isfinite(dv) || std::floor(dv) != dv ||
			dv < double(std::numeric_limits<int32_t>::min()) ||
			dv > double(std::numeric_limits<int32_t>::max())) {
		r_err = std::string("Field '") + p_key + "' is out of int32 range";
		return false;
	}
	r_val = static_cast<int32_t>(dv);
	return true;
}

void append_le_u16(std::string &r_out, uint16_t p_v) {
	r_out.push_back(static_cast<char>(p_v & 0xFFu));
	r_out.push_back(static_cast<char>((p_v >> 8) & 0xFFu));
}

void append_le_i16(std::string &r_out, int16_t p_v) {
	append_le_u16(r_out, static_cast<uint16_t>(p_v));
}

void append_le_i32(std::string &r_out, int32_t p_v) {
	const uint32_t u = static_cast<uint32_t>(p_v);
	r_out.push_back(static_cast<char>(u & 0xFFu));
	r_out.push_back(static_cast<char>((u >> 8) & 0xFFu));
	r_out.push_back(static_cast<char>((u >> 16) & 0xFFu));
	r_out.push_back(static_cast<char>((u >> 24) & 0xFFu));
}

void append_le_f32(std::string &r_out, float p_v) {
	uint32_t bits = 0;
	std::memcpy(&bits, &p_v, sizeof(bits));
	append_le_i32(r_out, static_cast<int32_t>(bits));
}

std::string sha256_prefix_hex(const std::string &p_bytes, size_t p_byte_count) {
	uint8_t digest[32] = {};
	CryptoCore::SHA256Context ctx;
	ctx.start();
	if (!p_bytes.empty()) {
		ctx.update(reinterpret_cast<const uint8_t *>(p_bytes.data()), p_bytes.size());
	}
	ctx.finish(digest);
	static constexpr char k_hex[] = "0123456789abcdef";
	const size_t n = std::min<size_t>(p_byte_count, 32);
	std::string out;
	out.reserve(n * 2);
	for (size_t i = 0; i < n; i++) {
		out.push_back(k_hex[(digest[i] >> 4) & 0xFu]);
		out.push_back(k_hex[digest[i] & 0xFu]);
	}
	return out;
}

bool skirt_applies(
		const std::unordered_map<CellCoord, WetCell, CellCoordHash> &p_wet,
		const WaterDomain &p_d,
		float p_default_h) {
	if (p_d.width <= 0 || p_d.height <= 0) {
		return false;
	}
	auto at_default = [&](int32_t p_x, int32_t p_y) {
		const auto it = p_wet.find({ p_x, p_y });
		return it != p_wet.end() && it->second.height == p_default_h;
	};
	for (int32_t x = p_d.origin_x; x <= p_d.max_x(); x++) {
		if (!at_default(x, p_d.origin_y) || !at_default(x, p_d.max_y())) {
			return false;
		}
	}
	for (int32_t y = p_d.origin_y; y <= p_d.max_y(); y++) {
		if (!at_default(p_d.origin_x, y) || !at_default(p_d.max_x(), y)) {
			return false;
		}
	}
	return true;
}

std::vector<CellCoord> sea_fill(
		const WaterDomain &p_d,
		const std::unordered_set<CellCoord, CellCoordHash> &p_recorded,
		const std::unordered_map<CellCoord, WetCell, CellCoordHash> &p_wet,
		float p_default_h) {
	std::vector<CellCoord> fill;
	if (p_d.width <= 0 || p_d.height <= 0) {
		return fill;
	}
	std::unordered_set<CellCoord, CellCoordHash> seen;
	std::queue<CellCoord> queue;

	auto is_sea = [&](const CellCoord &p_c) {
		const auto it = p_wet.find(p_c);
		return it != p_wet.end() && it->second.height == p_default_h;
	};
	auto is_open = [&](const CellCoord &p_c) {
		return p_d.contains(p_c.first, p_c.second) && (p_recorded.count(p_c) == 0 || is_sea(p_c));
	};

	std::vector<CellCoord> perimeter;
	perimeter.reserve(size_t(p_d.width) * 2 + size_t(p_d.height) * 2);
	for (int32_t x = p_d.origin_x; x <= p_d.max_x(); x++) {
		perimeter.emplace_back(x, p_d.origin_y);
		perimeter.emplace_back(x, p_d.max_y());
	}
	for (int32_t y = p_d.origin_y + 1; y < p_d.max_y(); y++) {
		perimeter.emplace_back(p_d.origin_x, y);
		perimeter.emplace_back(p_d.max_x(), y);
	}

	static constexpr int32_t k_dx[4] = { 1, -1, 0, 0 };
	static constexpr int32_t k_dy[4] = { 0, 0, 1, -1 };

	for (const CellCoord &seed : perimeter) {
		if (!is_open(seed) || !seen.insert(seed).second) {
			continue;
		}
		std::vector<CellCoord> holes;
		bool touches_sea = false;
		queue.push(seed);
		while (!queue.empty()) {
			const CellCoord p = queue.front();
			queue.pop();
			if (p_recorded.count(p) != 0) {
				touches_sea = true;
			} else {
				holes.push_back(p);
			}
			for (int k = 0; k < 4; k++) {
				const CellCoord n{ p.first + k_dx[k], p.second + k_dy[k] };
				if (is_open(n) && seen.insert(n).second) {
					queue.push(n);
				}
			}
		}
		if (touches_sea) {
			fill.insert(fill.end(), holes.begin(), holes.end());
		}
	}
	std::sort(fill.begin(), fill.end(), [](const CellCoord &p_a, const CellCoord &p_b) {
		return p_a.second != p_b.second ? p_a.second < p_b.second : p_a.first < p_b.first;
	});
	return fill;
}

std::vector<uint8_t> build_type_grid(
		const WaterDomain &p_d,
		const std::unordered_map<CellCoord, WetCell, CellCoordHash> &p_wet,
		uint8_t p_default_type) {
	const int64_t total = int64_t(std::max(0, p_d.width)) * int64_t(std::max(0, p_d.height));
	std::vector<uint8_t> grid(static_cast<size_t>(total), p_default_type);
	static constexpr int32_t k_ax[8] = { 1, 0, -1, 0, 1, -1, -1, 1 };
	static constexpr int32_t k_ay[8] = { 0, 1, 0, -1, 1, 1, -1, -1 };
	for (int32_t y = p_d.origin_y; y <= p_d.max_y(); y++) {
		for (int32_t x = p_d.origin_x; x <= p_d.max_x(); x++) {
			uint8_t value = p_default_type;
			const auto it = p_wet.find({ x, y });
			if (it != p_wet.end()) {
				value = it->second.type;
			} else {
				for (int k = 0; k < 8; k++) {
					const auto nit = p_wet.find({ x + k_ax[k], y + k_ay[k] });
					if (nit != p_wet.end()) {
						value = nit->second.type;
						break;
					}
				}
			}
			grid[static_cast<size_t>(p_d.grid_index(x, y))] = value;
		}
	}
	return grid;
}

std::vector<StepEntry> detect_steps(
		const std::unordered_map<CellCoord, float, CellCoordHash> &p_heights,
		const std::unordered_map<CellCoord, WetCell, CellCoordHash> &p_wet,
		const std::unordered_map<CellCoord, LandSample, CellCoordHash> &p_land,
		float p_default_land) {
	std::vector<StepEntry> steps;
	auto check_edge = [&](int32_t p_x, int32_t p_y, int32_t p_nx, int32_t p_ny, float p_h, bool p_east) {
		const auto nit = p_heights.find({ p_nx, p_ny });
		if (nit == p_heights.end() || nit->second == p_h) {
			return;
		}
		const float nh = nit->second;
		const bool this_higher = p_h > nh;
		const CellCoord high_cell = this_higher ? CellCoord{ p_x, p_y } : CellCoord{ p_nx, p_ny };
		if (p_wet.count(high_cell) == 0) {
			return;
		}
		const float top = std::max(p_h, nh);
		const auto lit = p_land.find(high_cell);
		const bool full_land = lit != p_land.end() && lit->second.samples.size() == size_t(k_land_verts * k_land_verts);
		int32_t exposed = 0;
		for (int32_t k = 0; k < k_land_verts; k++) {
			float s = p_default_land;
			if (full_land) {
				const int32_t idx = p_east
						? (k * k_land_verts + (this_higher ? k_land_verts - 1 : 0))
						: ((this_higher ? k_land_verts - 1 : 0) * k_land_verts + k);
				s = lit->second.samples[static_cast<size_t>(idx)];
			}
			if (s < top) {
				exposed++;
			}
		}
		if (exposed > 0) {
			steps.push_back({ p_x, p_y, p_nx, p_ny, p_h, nh, exposed });
		}
	};

	for (const auto &kv : p_heights) {
		check_edge(kv.first.first, kv.first.second, kv.first.first + 1, kv.first.second, kv.second, true);
		check_edge(kv.first.first, kv.first.second, kv.first.first, kv.first.second + 1, kv.second, false);
	}
	std::sort(steps.begin(), steps.end(), [](const StepEntry &p_a, const StepEntry &p_b) {
		if (p_a.y != p_b.y) {
			return p_a.y < p_b.y;
		}
		if (p_a.x != p_b.x) {
			return p_a.x < p_b.x;
		}
		return p_a.nx < p_b.nx;
	});
	return steps;
}

bool encode_cells(
		const WaterDomain &p_d,
		const std::vector<WetCell> &p_cells,
		const std::vector<uint8_t> &p_grid,
		std::string &r_bytes,
		std::string &r_err) {
	for (const WetCell &c : p_cells) {
		if (c.x < std::numeric_limits<int16_t>::min() || c.x > std::numeric_limits<int16_t>::max() ||
				c.y < std::numeric_limits<int16_t>::min() || c.y > std::numeric_limits<int16_t>::max()) {
			r_err = "Water cell coordinate exceeds int16 range for OCWC encoding";
			return false;
		}
	}
	r_bytes.clear();
	r_bytes.reserve(28 + p_cells.size() * 12 + p_grid.size());
	r_bytes.append("OCWC", 4);
	append_le_i32(r_bytes, k_binary_version);
	append_le_i32(r_bytes, p_d.origin_x);
	append_le_i32(r_bytes, p_d.origin_y);
	append_le_i32(r_bytes, p_d.width);
	append_le_i32(r_bytes, p_d.height);
	append_le_i32(r_bytes, static_cast<int32_t>(p_cells.size()));
	for (const WetCell &c : p_cells) {
		append_le_i16(r_bytes, static_cast<int16_t>(c.x));
		append_le_i16(r_bytes, static_cast<int16_t>(c.y));
		append_le_f32(r_bytes, c.height);
		r_bytes.push_back(static_cast<char>(c.type));
		r_bytes.push_back(0);
		append_le_u16(r_bytes, c.flags);
	}
	if (!p_grid.empty()) {
		r_bytes.append(reinterpret_cast<const char *>(p_grid.data()), p_grid.size());
	}
	return true;
}

bool encode_placed(const std::vector<PlacedEntry> &p_placed, std::string &r_bytes, std::string &r_err) {
	r_bytes.clear();
	r_bytes.append("OCWP", 4);
	append_le_i32(r_bytes, k_binary_version);
	append_le_i32(r_bytes, static_cast<int32_t>(p_placed.size()));
	for (const PlacedEntry &p : p_placed) {
		if (p.form_key.size() > std::numeric_limits<uint16_t>::max()) {
			r_err = "Placed water form_key exceeds uint16 byte length";
			return false;
		}
		if (p.triangles.size() % 9 != 0) {
			r_err = "Placed water triangles array length must be a multiple of 9";
			return false;
		}
		const int32_t tri_count = static_cast<int32_t>(p.triangles.size() / 9);
		append_le_u16(r_bytes, static_cast<uint16_t>(p.form_key.size()));
		r_bytes.append(p.form_key.data(), p.form_key.size());
		r_bytes.push_back(static_cast<char>(p.type));
		r_bytes.push_back(static_cast<char>(p.flags));
		append_le_f32(r_bytes, p.fade_distance);
		append_le_i32(r_bytes, tri_count);
		for (float f : p.triangles) {
			append_le_f32(r_bytes, f);
		}
	}
	return true;
}

bool read_file_bytes(const std::string &p_path, std::string &r_out) {
	std::ifstream in(std::filesystem::u8path(p_path), std::ios::binary);
	if (!in.is_open()) {
		return false;
	}
	in.seekg(0, std::ios::end);
	const std::streamoff size = in.tellg();
	if (size < 0) {
		return false;
	}
	r_out.resize(static_cast<size_t>(size));
	in.seekg(0, std::ios::beg);
	if (size > 0) {
		in.read(r_out.data(), size);
		return bool(in);
	}
	return true;
}

bool file_has_size(const std::string &p_path, size_t p_size) {
	std::error_code ec;
	const std::filesystem::path fs_path = std::filesystem::u8path(p_path);
	return std::filesystem::is_regular_file(fs_path, ec) &&
			!ec &&
			std::filesystem::file_size(fs_path, ec) == p_size &&
			!ec;
}

std::string join_utf8(const std::string &p_dir, const std::string &p_name) {
	if (p_dir.empty()) {
		return p_name;
	}
	const char last = p_dir.back();
	if (last == '/' || last == '\\') {
		return p_dir + p_name;
	}
	return p_dir + "/" + p_name;
}

bool write_atomic_file(const std::string &p_dst, const std::string &p_bytes, int64_t p_pid, std::string &r_err) {
	const TempWriteResult tmp = write_exclusive_temp(p_dst, p_bytes, p_pid);
	if (!tmp.ok) {
		r_err = tmp.error;
		return false;
	}
	const ReplaceResult rep = atomic_replace(tmp.path, p_dst, true);
	if (!rep.ok) {
		remove_quiet(tmp.path);
		r_err = rep.error;
		return false;
	}
	return true;
}

void cleanup_stale_files(
		const std::filesystem::path &p_dir,
		const std::string &p_keep_cells,
		const std::string &p_keep_placed,
		const std::string &p_keep_marker) {
	std::error_code ec;
	for (const auto &entry : std::filesystem::directory_iterator(p_dir, ec)) {
		if (ec || !entry.is_regular_file(ec)) {
			continue;
		}
		const std::string name = entry.path().filename().u8string();
		const bool is_cells = name.rfind("cells_", 0) == 0 && name.size() > 4 && name.substr(name.size() - 4) == ".bin";
		const bool is_placed = name.rfind("placed_", 0) == 0 && name.size() > 4 && name.substr(name.size() - 4) == ".bin";
		const bool is_marker = name.rfind("algorithm_", 0) == 0;
		if (!is_cells && !is_placed && !is_marker) {
			continue;
		}
		if (name == p_keep_cells || name == p_keep_placed || name == p_keep_marker) {
			continue;
		}
		std::error_code rm_ec;
		std::filesystem::remove(entry.path(), rm_ec);
	}
}

bool parse_placed(const Dictionary &p_root, std::vector<PlacedEntry> &r_placed, std::string &r_err) {
	r_placed.clear();
	if (!p_root.has("placed") || p_root["placed"].get_type() == Variant::NIL) {
		return true;
	}
	if (p_root["placed"].get_type() != Variant::ARRAY) {
		r_err = "'placed' must be an array";
		return false;
	}
	const Array arr = p_root["placed"];
	r_placed.reserve(static_cast<size_t>(arr.size()));
	for (int64_t i = 0; i < arr.size(); i++) {
		if (arr[i].get_type() != Variant::DICTIONARY) {
			r_err = "'placed' entries must be objects";
			return false;
		}
		const Dictionary d(arr[i]);
		PlacedEntry e;
		if (d.has("form_key") && d["form_key"].get_type() == Variant::STRING) {
			e.form_key = String(d["form_key"]).std_string();
		} else if (d.has("formKey") && d["formKey"].get_type() == Variant::STRING) {
			e.form_key = String(d["formKey"]).std_string();
		} else {
			r_err = "placed entry requires string 'form_key'";
			return false;
		}
		int32_t type = 0;
		int32_t flags = 0;
		if (!read_opt_i32(d, "type", type, r_err) || !read_opt_i32(d, "flags", flags, r_err)) {
			return false;
		}
		e.type = static_cast<uint8_t>(std::clamp(type, 0, k_max_types - 1));
		e.flags = static_cast<uint8_t>(std::clamp(flags, 0, 255));
		bool has_fade = false;
		float fade = 0.0f;
		if (!read_opt_float(d, "fade_distance", has_fade, fade, r_err)) {
			return false;
		}
		if (!has_fade && !read_opt_float(d, "fadeDistance", has_fade, fade, r_err)) {
			return false;
		}
		e.fade_distance = has_fade ? fade : 0.0f;
		if (d.has("triangles") && d["triangles"].get_type() != Variant::NIL) {
			PackedFloat32Array tris;
			if (!GardenBakerWorldApi::json_to_f32_array(d["triangles"], tris, r_err)) {
				return false;
			}
			if (tris.size() % 9 != 0) {
				r_err = "placed entry 'triangles' length must be a multiple of 9";
				return false;
			}
			e.triangles.assign(tris.ptr(), tris.ptr() + tris.size());
		}
		r_placed.push_back(std::move(e));
	}
	return true;
}

bool parse_cells(
		const Dictionary &p_root,
		float p_default_h,
		float p_default_land,
		std::vector<WetCell> &r_wet,
		std::unordered_map<CellCoord, WetCell, CellCoordHash> &r_wet_map,
		std::unordered_map<CellCoord, float, CellCoordHash> &r_heights,
		std::unordered_map<CellCoord, LandSample, CellCoordHash> &r_land,
		std::unordered_set<CellCoord, CellCoordHash> &r_recorded,
		int32_t &r_cell_count,
		int32_t &r_no_lod_wet,
		int32_t &r_custom_h_wet,
		int32_t &r_no_land_wet,
		int32_t &r_submerged,
		int32_t &r_shore,
		std::string &r_err) {
	if (!p_root.has("cells") || p_root["cells"].get_type() != Variant::ARRAY) {
		r_err = "water_store requires 'cells' array";
		return false;
	}
	const Array arr = p_root["cells"];
	r_cell_count = static_cast<int32_t>(arr.size());
	for (int64_t i = 0; i < arr.size(); i++) {
		if (arr[i].get_type() != Variant::DICTIONARY) {
			r_err = "'cells' entries must be objects";
			return false;
		}
		const Dictionary d(arr[i]);
		int32_t x = 0;
		int32_t y = 0;
		if (!d.has("x") || !d.has("y") ||
				d["x"].get_type() == Variant::NIL || d["y"].get_type() == Variant::NIL ||
				!read_opt_i32(d, "x", x, r_err) || !read_opt_i32(d, "y", y, r_err)) {
			if (r_err.empty()) {
				r_err = "cell entry requires integer 'x' and 'y'";
			}
			return false;
		}
		const CellCoord coord{ x, y };
		r_recorded.insert(coord);
		const bool has_water = bool(d.get("has_water", d.get("hasWater", false)));
		const bool no_lod_water = bool(d.get("no_lod_water", d.get("noLodWater", false)));
		const bool custom_type = bool(d.get("custom_type", d.get("customType", false)));
		int32_t type = 0;
		if (!read_opt_i32(d, "type", type, r_err)) {
			return false;
		}
		bool has_wh = false;
		float wh = 0.0f;
		if (!read_opt_float(d, "water_height", has_wh, wh, r_err, false)) {
			return false;
		}
		if (!has_wh && !read_opt_float(d, "waterHeight", has_wh, wh, r_err, false)) {
			return false;
		}
		const float eff_h = effective_height(has_wh, wh, p_default_h);
		r_heights[coord] = eff_h;

		LandSample ls;
		if (d.has("land") && d["land"].get_type() != Variant::NIL) {
			PackedFloat32Array raw_land;
			if (!GardenBakerWorldApi::json_to_f32_array(d["land"], raw_land, r_err)) {
				return false;
			}
			if (raw_land.size() > 0) {
				ls.present = true;
				ls.min_h = std::numeric_limits<float>::max();
				ls.max_h = std::numeric_limits<float>::lowest();
				ls.samples.assign(raw_land.ptr(), raw_land.ptr() + raw_land.size());
				for (float s : ls.samples) {
					ls.min_h = std::min(ls.min_h, s);
					ls.max_h = std::max(ls.max_h, s);
				}
			}
		} else {
			bool has_min = false;
			bool has_max = false;
			float min_l = p_default_land;
			float max_l = p_default_land;
			if (!read_opt_float(d, "min_land", has_min, min_l, r_err) ||
					!read_opt_float(d, "max_land", has_max, max_l, r_err)) {
				return false;
			}
			if (has_min || has_max) {
				ls.present = true;
				ls.min_h = has_min ? min_l : max_l;
				ls.max_h = has_max ? max_l : min_l;
			}
		}
		r_land[coord] = ls;

		const float min_land = ls.present ? ls.min_h : p_default_land;
		const float max_land = ls.present ? ls.max_h : p_default_land;
		if (!has_water || !(min_land < eff_h)) {
			continue;
		}
		uint16_t flags = 0;
		if (no_lod_water) {
			flags |= k_flag_no_lod_water;
			r_no_lod_wet++;
		}
		if (!is_default_height(has_wh, wh)) {
			flags |= k_flag_custom_height;
			r_custom_h_wet++;
		}
		if (custom_type) {
			flags |= k_flag_custom_type;
		}
		if (!ls.present) {
			flags |= k_flag_no_land;
			r_no_land_wet++;
		}
		if (max_land < eff_h) {
			flags |= k_flag_submerged;
			r_submerged++;
		} else {
			r_shore++;
		}
		WetCell wc{ x, y, eff_h, static_cast<uint8_t>(std::clamp(type, 0, k_max_types - 1)), flags };
		r_wet_map[coord] = wc;
	}
	r_wet.clear();
	r_wet.reserve(r_wet_map.size());
	for (const auto &kv : r_wet_map) {
		r_wet.push_back(kv.second);
	}
	std::sort(r_wet.begin(), r_wet.end(), [](const WetCell &p_a, const WetCell &p_b) {
		return p_a.y != p_b.y ? p_a.y < p_b.y : p_a.x < p_b.x;
	});
	return true;
}

Dictionary build_index_dict(
		const Dictionary &p_root,
		const WaterDomain &p_domain,
		float p_default_h,
		float p_default_land,
		int32_t p_skirt_cells,
		const std::string &p_cells_file,
		const std::string &p_placed_file,
		int32_t p_wet_count,
		int32_t p_placed_count,
		const Dictionary &p_census) {
	Dictionary idx;
	idx["format"] = k_format;
	idx["algorithmVersion"] = k_algorithm_version;
	idx["worldspace"] = String::utf8(String(p_root.get("worldspace", "")).std_string().c_str());
	idx["sourceHash"] = String::utf8(String(p_root.get("source_hash", p_root.get("sourceHash", ""))).std_string().c_str());
	if (p_root.has("mesh_paths")) {
		idx["meshPaths"] = p_root["mesh_paths"];
	} else if (p_root.has("meshPaths")) {
		idx["meshPaths"] = p_root["meshPaths"];
	}
	if (p_root.has("mesh_hash")) {
		idx["meshHash"] = p_root["mesh_hash"];
	} else if (p_root.has("meshHash")) {
		idx["meshHash"] = p_root["meshHash"];
	}
	idx["originCellX"] = p_domain.origin_x;
	idx["originCellY"] = p_domain.origin_y;
	idx["widthCells"] = p_domain.width;
	idx["heightCells"] = p_domain.height;
	idx["chunkLevel"] = k_chunk_level;
	idx["defaultHeight"] = double(p_default_h);
	idx["defaultLandHeight"] = double(p_default_land);
	idx["defaultType"] = 0;
	idx["skirtCells"] = p_skirt_cells;
	idx["skirtHeight"] = double(p_default_h);
	idx["cellsFile"] = String::utf8(p_cells_file.c_str());
	idx["placedFile"] = String::utf8(p_placed_file.c_str());
	idx["wetCells"] = p_wet_count;
	idx["placedCount"] = p_placed_count;
	idx["materials"] = p_root.has("materials") && p_root["materials"].get_type() == Variant::ARRAY
			? Array(p_root["materials"])
			: Array();
	idx["census"] = p_census;
	return idx;
}

} // namespace

Dictionary dispatch_water_store_bake(const Dictionary &p_root) {
	std::string err;
	bool has_def_h = false;
	bool has_def_l = false;
	float default_h = 0.0f;
	float default_land = 0.0f;
	if (!read_opt_float(p_root, "default_height", has_def_h, default_h, err) ||
			!read_opt_float(p_root, "default_land_height", has_def_l, default_land, err)) {
		return make_extras_error(err);
	}
	int32_t skirt_req = k_default_skirt_cells;
	if (!read_opt_i32(p_root, "skirt_cells", skirt_req, err)) {
		return make_extras_error(err);
	}
	skirt_req = std::max(0, skirt_req);
	const bool is_child = bool(p_root.get("is_child", false));
	const bool force = bool(p_root.get("force", false));
	const bool include_blobs = bool(p_root.get("include_blobs", false));
	const bool defer_marker = bool(p_root.get("defer_marker", false));

	std::vector<WetCell> wet;
	std::unordered_map<CellCoord, WetCell, CellCoordHash> wet_map;
	std::unordered_map<CellCoord, float, CellCoordHash> heights;
	std::unordered_map<CellCoord, LandSample, CellCoordHash> land_map;
	std::unordered_set<CellCoord, CellCoordHash> recorded;
	int32_t cell_count = 0;
	int32_t no_lod_wet = 0;
	int32_t custom_h_wet = 0;
	int32_t no_land_wet = 0;
	int32_t submerged = 0;
	int32_t shore = 0;
	if (!parse_cells(p_root, default_h, default_land, wet, wet_map, heights, land_map, recorded,
				cell_count, no_lod_wet, custom_h_wet, no_land_wet, submerged, shore, err)) {
		return make_extras_error(err);
	}

	std::vector<PlacedEntry> placed;
	if (!parse_placed(p_root, placed, err)) {
		return make_extras_error(err);
	}

	WaterDomain domain;
	if (!recorded.empty()) {
		int32_t min_x = std::numeric_limits<int32_t>::max();
		int32_t max_x = std::numeric_limits<int32_t>::min();
		int32_t min_y = std::numeric_limits<int32_t>::max();
		int32_t max_y = std::numeric_limits<int32_t>::min();
		for (const CellCoord &c : recorded) {
			min_x = std::min(min_x, c.first);
			max_x = std::max(max_x, c.first);
			min_y = std::min(min_y, c.second);
			max_y = std::max(max_y, c.second);
		}
		if (min_x <= std::numeric_limits<int32_t>::min() || max_x >= std::numeric_limits<int32_t>::max() ||
				min_y <= std::numeric_limits<int32_t>::min() || max_y >= std::numeric_limits<int32_t>::max()) {
			return make_extras_error("Water cell coordinate exceeds supported int32 bounds");
		}
		const int64_t w = int64_t(max_x) - int64_t(min_x) + 1;
		const int64_t h = int64_t(max_y) - int64_t(min_y) + 1;
		if (w <= 0 || h <= 0 || w > k_max_grid_cells || h > k_max_grid_cells || w * h > k_max_grid_cells) {
			return make_extras_error("Water cell domain exceeds maximum grid limit");
		}
		domain = { min_x, min_y, static_cast<int32_t>(w), static_cast<int32_t>(h) };
	}

	int32_t sea_filled = 0;
	if (!is_child) {
		const std::vector<CellCoord> fill = sea_fill(domain, recorded, wet_map, default_h);
		for (const CellCoord &c : fill) {
			WetCell wc{ c.first, c.second, default_h, 0, static_cast<uint16_t>(k_flag_no_land | k_flag_submerged) };
			wet.push_back(wc);
			wet_map[c] = wc;
			heights[c] = default_h;
		}
		if (!fill.empty()) {
			sea_filled = static_cast<int32_t>(fill.size());
			std::sort(wet.begin(), wet.end(), [](const WetCell &p_a, const WetCell &p_b) {
				return p_a.y != p_b.y ? p_a.y < p_b.y : p_a.x < p_b.x;
			});
		}
	}

	const bool use_skirt = skirt_req > 0 && skirt_applies(wet_map, domain, default_h);
	const int32_t effective_skirt = use_skirt ? skirt_req : 0;
	const std::vector<uint8_t> type_grid = build_type_grid(domain, wet_map, 0);
	const std::vector<StepEntry> steps = detect_steps(heights, wet_map, land_map, default_land);

	std::string cells_bytes;
	std::string placed_bytes;
	if (!encode_cells(domain, wet, type_grid, cells_bytes, err) ||
			!encode_placed(placed, placed_bytes, err)) {
		return make_extras_error(err);
	}

	const std::string cells_file = "cells_" + sha256_prefix_hex(cells_bytes, 6) + ".bin";
	const std::string placed_file = "placed_" + sha256_prefix_hex(placed_bytes, 6) + ".bin";
	const std::string marker_file = "algorithm_" + std::to_string(k_algorithm_version);

	std::set<uint32_t> distinct_heights;
	std::set<uint8_t> cell_types;
	for (const WetCell &wc : wet) {
		uint32_t bits = 0;
		std::memcpy(&bits, &wc.height, sizeof(bits));
		distinct_heights.insert(bits);
		cell_types.insert(wc.type);
	}
	int64_t placed_tris = 0;
	std::set<uint8_t> placed_types;
	for (const PlacedEntry &p : placed) {
		placed_tris += int64_t(p.triangles.size() / 9);
		placed_types.insert(p.type);
	}
	int32_t step_samples = 0;
	for (const StepEntry &s : steps) {
		step_samples += s.exposed;
	}

	Dictionary census;
	census["cells"] = cell_count;
	census["wetCells"] = static_cast<int32_t>(wet.size());
	census["submergedCells"] = submerged + sea_filled;
	census["shoreCells"] = shore;
	census["noLandWetCells"] = no_land_wet + sea_filled;
	census["noLodWaterWetCells"] = no_lod_wet;
	census["customHeightWetCells"] = custom_h_wet;
	census["distinctWetHeights"] = static_cast<int32_t>(distinct_heights.size());
	census["cellTypes"] = static_cast<int32_t>(cell_types.size());
	census["placedTypes"] = static_cast<int32_t>(placed_types.size());
	census["steps"] = static_cast<int32_t>(steps.size());
	census["stepSamples"] = step_samples;
	census["placedRefs"] = static_cast<int32_t>(placed.size());
	census["cellTriangles"] = int64_t(wet.size()) * 2;
	census["placedTriangles"] = placed_tris;
	census["seaFilledCells"] = sea_filled;

	const Dictionary index = build_index_dict(
			p_root, domain, default_h, default_land, effective_skirt,
			cells_file, placed_file,
			static_cast<int32_t>(wet.size()), static_cast<int32_t>(placed.size()), census);

	std::string index_json;
	GardenBakerWorldApi::append_world_dict_json(index_json, index);

	std::string outcome = "encoded";
	const std::string out_dir = p_root.has("out_dir") && p_root["out_dir"].get_type() == Variant::STRING
			? String(p_root["out_dir"]).std_string()
			: std::string();
	if (!out_dir.empty()) {
		std::error_code ec;
		const std::filesystem::path dir_path = std::filesystem::u8path(out_dir);
		std::filesystem::create_directories(dir_path, ec);
		if (ec) {
			return make_extras_error("Failed to create water store directory: " + ec.message());
		}
		const std::string index_path = join_utf8(out_dir, "index.json");
		const std::string cells_path = join_utf8(out_dir, cells_file);
		const std::string placed_path = join_utf8(out_dir, placed_file);
		const std::string marker_path = join_utf8(out_dir, marker_file);
		const int64_t pid = OS::get_singleton() ? int64_t(OS::get_singleton()->get_process_id()) : 1;

		if (defer_marker) {
			remove_quiet(marker_path);
		}
		std::string existing_index;
		const bool unchanged = !force &&
				read_file_bytes(index_path, existing_index) &&
				existing_index == index_json &&
				file_has_size(cells_path, cells_bytes.size()) &&
				file_has_size(placed_path, placed_bytes.size());
		if (unchanged) {
			if (!defer_marker && !write_atomic_file(marker_path, marker_file, pid, err)) {
				return make_extras_error("Failed to write water algorithm marker: " + err);
			}
			outcome = "unchanged";
		} else {
			if (!write_atomic_file(cells_path, cells_bytes, pid, err) ||
					!write_atomic_file(placed_path, placed_bytes, pid, err) ||
					!write_atomic_file(index_path, index_json, pid, err)) {
				return make_extras_error("Failed to write water store file: " + err);
			}
			if (!defer_marker && !write_atomic_file(marker_path, marker_file, pid, err)) {
				return make_extras_error("Failed to write water algorithm marker: " + err);
			}
			cleanup_stale_files(dir_path, cells_file, placed_file, marker_file);
			outcome = "written";
		}
	}

	Dictionary out;
	out["ok"] = true;
	out["outcome"] = String::utf8(outcome.c_str());
	out["format"] = k_format;
	out["algorithm_version"] = k_algorithm_version;
	out["binary_version"] = k_binary_version;
	out["cells_file"] = String::utf8(cells_file.c_str());
	out["placed_file"] = String::utf8(placed_file.c_str());
	out["marker_file"] = String::utf8(marker_file.c_str());
	out["wet_cells"] = static_cast<int32_t>(wet.size());
	out["sea_filled_cells"] = sea_filled;
	out["placed_count"] = static_cast<int32_t>(placed.size());
	out["steps"] = static_cast<int32_t>(steps.size());
	out["skirt_cells"] = effective_skirt;
	out["index_json"] = String::utf8(index_json.c_str());
	if (include_blobs || out_dir.empty()) {
		out["cells_bin_base64"] = String::utf8(
				GardenBakerCApi::base64_encode(reinterpret_cast<const uint8_t *>(cells_bytes.data()), cells_bytes.size()).c_str());
		out["placed_bin_base64"] = String::utf8(
				GardenBakerCApi::base64_encode(reinterpret_cast<const uint8_t *>(placed_bytes.data()), placed_bytes.size()).c_str());
	}
	return out;
}

} // namespace GardenBakerWorldExtras

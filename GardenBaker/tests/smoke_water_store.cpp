/**************************************************************************/
/*  smoke_water_store.cpp                                                 */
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

#include "garden_baker_world_extras_api.h"

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

namespace {

bool has(const char *p_haystack, const char *p_needle) {
	return p_haystack != nullptr && p_needle != nullptr && std::strstr(p_haystack, p_needle) != nullptr;
}

std::string json_string_field(const std::string &p_json, const char *p_key) {
	const std::string pat = std::string("\"") + p_key + "\":\"";
	const size_t pos = p_json.find(pat);
	if (pos == std::string::npos) {
		return "";
	}
	const size_t start = pos + pat.size();
	const size_t end = p_json.find('"', start);
	return end == std::string::npos ? "" : p_json.substr(start, end - start);
}

std::string read_file(const std::filesystem::path &p_path) {
	std::ifstream in(p_path, std::ios::binary);
	if (!in.is_open()) {
		return "";
	}
	return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

int16_t read_le_i16(const std::string &p_b, size_t p_off) {
	const uint16_t v = uint16_t(uint8_t(p_b[p_off])) | (uint16_t(uint8_t(p_b[p_off + 1])) << 8);
	return static_cast<int16_t>(v);
}

int32_t read_le_i32(const std::string &p_b, size_t p_off) {
	const uint32_t v = uint32_t(uint8_t(p_b[p_off])) |
			(uint32_t(uint8_t(p_b[p_off + 1])) << 8) |
			(uint32_t(uint8_t(p_b[p_off + 2])) << 16) |
			(uint32_t(uint8_t(p_b[p_off + 3])) << 24);
	return static_cast<int32_t>(v);
}

float read_le_f32(const std::string &p_b, size_t p_off) {
	const int32_t bits = read_le_i32(p_b, p_off);
	float f = 0.0f;
	std::memcpy(&f, &bits, sizeof(f));
	return f;
}

} // namespace

int main() {
	char *out = nullptr;

	// Error paths
	int32_t rc = garden_baker_water_store_bake_v1(nullptr, &out);
	if (rc == 0 || !has(out, "\"ok\":false")) {
		std::fprintf(stderr, "FAIL null request\n");
		garden_baker_free_string(out);
		return 1;
	}
	garden_baker_free_string(out);

	rc = garden_baker_water_store_bake_v1("{\"worldspace\":\"Commonwealth\"}", &out);
	if (rc == 0 || !has(out, "\"ok\":false")) {
		std::fprintf(stderr, "FAIL missing cells\n");
		garden_baker_free_string(out);
		return 1;
	}
	garden_baker_free_string(out);

	rc = garden_baker_water_store_bake_v1("{\"default_height\":1e100,\"cells\":[{\"x\":0,\"y\":0,\"has_water\":true}]}", &out);
	if (rc == 0 || !has(out, "\"ok\":false")) {
		std::fprintf(stderr, "FAIL non-finite default_height\n");
		garden_baker_free_string(out);
		return 1;
	}
	garden_baker_free_string(out);

	rc = garden_baker_water_store_bake_v1("{\"cells\":[{\"x\":null,\"y\":0,\"has_water\":true}]}", &out);
	if (rc == 0 || !has(out, "\"ok\":false")) {
		std::fprintf(stderr, "FAIL null cell x\n");
		garden_baker_free_string(out);
		return 1;
	}
	garden_baker_free_string(out);

	// Real write + sea-fill + placed triangle + step + unchanged + stale cleanup
	const auto unique_tag = std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) +
			"_" + std::to_string(reinterpret_cast<uintptr_t>(&out));
	const auto dir = std::filesystem::temp_directory_path() / ("garden_baker_water_store_smoke_" + unique_tag);
	std::error_code ec;
	std::filesystem::remove_all(dir, ec);
	std::filesystem::create_directories(dir, ec);

	const std::filesystem::path stale_cells = dir / "cells_000000000000.bin";
	const std::filesystem::path stale_marker = dir / "algorithm_3";
	{
		std::ofstream(stale_cells, std::ios::binary) << "old";
		std::ofstream(stale_marker, std::ios::binary) << "algorithm_3";
	}

	std::string dir_escaped;
	for (char c : dir.string()) {
		if (c == '\\') {
			dir_escaped.append("\\\\");
		} else {
			dir_escaped.push_back(c);
		}
	}

	// 3x3 domain where (1,1) is unrecorded and surrounded by sea at default_height=0,
	// connected through perimeter (0,1) -> sea-fill should fill (1,1) as wet!
	// Also (2,1) has custom water_height=10 -> creates a water step against (1,1) at height=0.
	const std::string req = std::string("{\"worldspace\":\"Commonwealth\",\"out_dir\":\"") + dir_escaped +
			"\",\"default_height\":0,\"default_land_height\":-100,\"skirt_cells\":64,\"cells\":["
			"{\"x\":0,\"y\":0,\"has_water\":true,\"min_land\":-50,\"max_land\":-20},"
			"{\"x\":1,\"y\":0,\"has_water\":true,\"min_land\":-50,\"max_land\":-20},"
			"{\"x\":2,\"y\":0,\"has_water\":true,\"min_land\":-50,\"max_land\":-20},"
			"{\"x\":0,\"y\":1,\"has_water\":true,\"min_land\":-50,\"max_land\":-20},"
			"{\"x\":2,\"y\":1,\"has_water\":true,\"water_height\":10,\"min_land\":-50,\"max_land\":-20},"
			"{\"x\":0,\"y\":2,\"has_water\":true,\"min_land\":-50,\"max_land\":-20},"
			"{\"x\":1,\"y\":2,\"has_water\":true,\"min_land\":-50,\"max_land\":-20},"
			"{\"x\":2,\"y\":2,\"has_water\":true,\"min_land\":-50,\"max_land\":-20}"
			"],\"placed\":[{\"form_key\":\"00001234:Fallout4.esm\",\"type\":0,\"flags\":0,\"fade_distance\":500,"
			"\"triangles\":[0,0,0,10,0,0,0,10,0]}]}";

	rc = garden_baker_water_store_bake_v1(req.c_str(), &out);
	if (rc != 0 || !has(out, "\"ok\":true") || !has(out, "\"outcome\":\"written\"") ||
			!has(out, "\"sea_filled_cells\":1") || !has(out, "\"wet_cells\":9") ||
			!has(out, "\"steps\":3") || !has(out, "\"algorithm_version\":4")) {
		std::fprintf(stderr, "FAIL initial bake: rc=%d json=%s\n", int(rc), out ? out : "<null>");
		garden_baker_free_string(out);
		std::filesystem::remove_all(dir, ec);
		return 1;
	}
	const std::string res_json = out;
	garden_baker_free_string(out);

	const std::string cells_file = json_string_field(res_json, "cells_file");
	const std::string placed_file = json_string_field(res_json, "placed_file");
	const std::string cells_bin = read_file(dir / cells_file);
	const std::string placed_bin = read_file(dir / placed_file);

	if (cells_bin.size() != 28 + 9 * 12 + 9 || cells_bin.compare(0, 4, "OCWC") != 0 ||
			read_le_i32(cells_bin, 4) != 1 || read_le_i32(cells_bin, 24) != 9) {
		std::fprintf(stderr, "FAIL OCWC binary layout (size=%zu)\n", cells_bin.size());
		std::filesystem::remove_all(dir, ec);
		return 1;
	}
	// Cell (2,1) is sorted at index 5 (row y=1, col x=2) and must carry custom height 10.
	const size_t cell21 = 28 + 5 * 12;
	if (read_le_i16(cells_bin, cell21) != 2 || read_le_i16(cells_bin, cell21 + 2) != 1 ||
			read_le_f32(cells_bin, cell21 + 4) != 10.0f) {
		std::fprintf(stderr, "FAIL OCWC cell (2,1) payload mismatch\n");
		std::filesystem::remove_all(dir, ec);
		return 1;
	}
	const std::string expected_key = "00001234:Fallout4.esm";
	const size_t expected_placed_size = 12 + 2 + expected_key.size() + 2 + 4 + 4 + 36;
	if (placed_bin.size() != expected_placed_size || placed_bin.compare(0, 4, "OCWP") != 0 ||
			read_le_i32(placed_bin, 4) != 1 || read_le_i32(placed_bin, 8) != 1 ||
			placed_bin.compare(14, expected_key.size(), expected_key) != 0 ||
			read_le_f32(placed_bin, 14 + expected_key.size() + 10 + 12) != 10.0f) {
		std::fprintf(stderr, "FAIL OCWP binary layout (size=%zu expected=%zu)\n", placed_bin.size(), expected_placed_size);
		std::filesystem::remove_all(dir, ec);
		return 1;
	}
	if (std::filesystem::exists(stale_cells) || std::filesystem::exists(stale_marker) ||
			!std::filesystem::exists(dir / "algorithm_4") || !std::filesystem::exists(dir / "index.json")) {
		std::fprintf(stderr, "FAIL stale cleanup or marker write\n");
		std::filesystem::remove_all(dir, ec);
		return 1;
	}

	// Second call must report unchanged
	rc = garden_baker_water_store_bake_v1(req.c_str(), &out);
	if (rc != 0 || !has(out, "\"outcome\":\"unchanged\"")) {
		std::fprintf(stderr, "FAIL unchanged second bake: rc=%d json=%s\n", int(rc), out ? out : "<null>");
		garden_baker_free_string(out);
		std::filesystem::remove_all(dir, ec);
		return 1;
	}
	garden_baker_free_string(out);

	std::filesystem::remove_all(dir, ec);
	std::puts("OK smoke_water_store");
	return 0;
}

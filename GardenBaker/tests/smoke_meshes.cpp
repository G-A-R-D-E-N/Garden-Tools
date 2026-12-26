/**************************************************************************/
/*  smoke_meshes.cpp                                                      */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             GODOT ENGINE                               */
/*                        https://godotengine.org                         */
/**************************************************************************/
/* Copyright (c) 2014-present Godot Engine contributors (see AUTHORS.md). */
/* Copyright (c) 2007-2014 Juan Linietsky, Ariel Manzur.                  */
/**************************************************************************/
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

#include "garden_baker_meshes_api.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace {

std::string b64_encode(const uint8_t *p_data, size_t p_len) {
	static constexpr char kAlpha[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
	std::string out;
	out.reserve(((p_len + 2) / 3) * 4);
	for (size_t i = 0; i < p_len; i += 3) {
		const uint32_t a = p_data[i];
		const uint32_t b = (i + 1 < p_len) ? p_data[i + 1] : 0;
		const uint32_t c = (i + 2 < p_len) ? p_data[i + 2] : 0;
		const uint32_t t = (a << 16) | (b << 8) | c;
		out.push_back(kAlpha[(t >> 18) & 0x3F]);
		out.push_back(kAlpha[(t >> 12) & 0x3F]);
		out.push_back((i + 1 < p_len) ? kAlpha[(t >> 6) & 0x3F] : '=');
		out.push_back((i + 2 < p_len) ? kAlpha[t & 0x3F] : '=');
	}
	return out;
}

int b64_val(char p_c) {
	if (p_c >= 'A' && p_c <= 'Z') {
		return p_c - 'A';
	}
	if (p_c >= 'a' && p_c <= 'z') {
		return 26 + (p_c - 'a');
	}
	if (p_c >= '0' && p_c <= '9') {
		return 52 + (p_c - '0');
	}
	if (p_c == '+') {
		return 62;
	}
	if (p_c == '/') {
		return 63;
	}
	return -1;
}

bool decode_b64_key(const char *p_json, const char *p_key_prefix, std::vector<uint8_t> &r_out) {
	r_out.clear();
	if (p_json == nullptr) {
		return false;
	}
	const char *pos = std::strstr(p_json, p_key_prefix);
	if (pos == nullptr) {
		return false;
	}
	pos += std::strlen(p_key_prefix);
	const char *end = std::strchr(pos, '"');
	if (end == nullptr) {
		return false;
	}
	int q[4] = {};
	int qlen = 0;
	int pad = 0;
	for (const char *p = pos; p < end; p++) {
		if (*p == '=') {
			q[qlen++] = 0;
			pad++;
		} else {
			const int v = b64_val(*p);
			if (v < 0) {
				return false;
			}
			q[qlen++] = v;
		}
		if (qlen == 4) {
			const uint32_t t = (static_cast<uint32_t>(q[0]) << 18) | (static_cast<uint32_t>(q[1]) << 12) |
					(static_cast<uint32_t>(q[2]) << 6) | static_cast<uint32_t>(q[3]);
			r_out.push_back(static_cast<uint8_t>((t >> 16) & 0xFFu));
			if (pad < 2) {
				r_out.push_back(static_cast<uint8_t>((t >> 8) & 0xFFu));
			}
			if (pad < 1) {
				r_out.push_back(static_cast<uint8_t>(t & 0xFFu));
			}
			qlen = 0;
			pad = 0;
		}
	}
	return qlen == 0;
}

void put_u32_le(std::vector<uint8_t> &r_buf, size_t p_off, uint32_t p_v) {
	r_buf[p_off + 0] = static_cast<uint8_t>(p_v & 0xFFu);
	r_buf[p_off + 1] = static_cast<uint8_t>((p_v >> 8) & 0xFFu);
	r_buf[p_off + 2] = static_cast<uint8_t>((p_v >> 16) & 0xFFu);
	r_buf[p_off + 3] = static_cast<uint8_t>((p_v >> 24) & 0xFFu);
}

uint32_t read_u32_le(const std::vector<uint8_t> &p_buf, size_t p_off) {
	return static_cast<uint32_t>(p_buf[p_off + 0]) |
			(static_cast<uint32_t>(p_buf[p_off + 1]) << 8) |
			(static_cast<uint32_t>(p_buf[p_off + 2]) << 16) |
			(static_cast<uint32_t>(p_buf[p_off + 3]) << 24);
}

std::vector<uint8_t> make_dxt1_4x4_full_dds() {
	// 128-byte header + 3 DXT1 mips (4x4, 2x2, 1x1 -> 8 bytes each).
	std::vector<uint8_t> dds(128 + 24, 0);
	std::memcpy(dds.data(), "DDS ", 4);
	put_u32_le(dds, 4, 124);
	put_u32_le(dds, 8, 0x1u | 0x2u | 0x4u | 0x1000u | 0x20000u | 0x80000u);
	put_u32_le(dds, 12, 4);
	put_u32_le(dds, 16, 4);
	put_u32_le(dds, 20, 8);
	put_u32_le(dds, 28, 3);
	put_u32_le(dds, 76, 32);
	put_u32_le(dds, 80, 0x4u);
	std::memcpy(dds.data() + 84, "DXT1", 4);
	put_u32_le(dds, 108, 0x8u | 0x1000u | 0x400000u);
	for (int m = 0; m < 3; m++) {
		const size_t off = 128u + static_cast<size_t>(m) * 8u;
		dds[off + 0] = 0x00;
		dds[off + 1] = 0xF8; // c0 = RGB565 red (c0 > c1 -> opaque 4-color mode)
		dds[off + 2] = 0xE0;
		dds[off + 3] = 0x07; // c1 = RGB565 green
	}
	return dds;
}

std::vector<uint8_t> make_normal_16x16_rgba(bool p_flat) {
	constexpr int N = 16;
	constexpr double kTwoPi = 6.28318530717958647692;
	std::vector<uint8_t> rgba(static_cast<size_t>(N * N * 4), 255);
	for (int y = 0; y < N; y++) {
		for (int x = 0; x < N; x++) {
			double nx = 0.0;
			double ny = 0.0;
			double nz = 1.0;
			if (!p_flat) {
				const double ax = kTwoPi * static_cast<double>(x) / static_cast<double>(N);
				const double ay = kTwoPi * static_cast<double>(y) / static_cast<double>(N);
				const double dhdx = (kTwoPi / static_cast<double>(N)) * 2.0 * std::cos(ax) * std::cos(ay);
				const double dhdy = -(kTwoPi / static_cast<double>(N)) * 2.0 * std::sin(ax) * std::sin(ay);
				// dx=true (green_down): r_p = -nx/nz, r_q = -ny/nz -> nx=-dhdx, ny=-dhdy.
				const double len = std::sqrt(dhdx * dhdx + dhdy * dhdy + 1.0);
				nx = -dhdx / len;
				ny = -dhdy / len;
				nz = 1.0 / len;
			}
			const size_t o = static_cast<size_t>(y * N + x) * 4u;
			rgba[o + 0] = static_cast<uint8_t>(std::lround((nx * 0.5 + 0.5) * 255.0));
			rgba[o + 1] = static_cast<uint8_t>(std::lround((ny * 0.5 + 0.5) * 255.0));
			rgba[o + 2] = static_cast<uint8_t>(std::lround((nz * 0.5 + 0.5) * 255.0));
			rgba[o + 3] = 255;
		}
	}
	return rgba;
}

bool is_gstf_v2(const std::vector<uint8_t> &p_buf) {
	return p_buf.size() >= 28u && std::memcmp(p_buf.data(), "GSTF", 4) == 0 && read_u32_le(p_buf, 4) >= 2u;
}

bool expect_contains(const char *p_label, const char *p_json, const char *p_needle) {
	if (p_json == nullptr || std::strstr(p_json, p_needle) == nullptr) {
		std::fprintf(stderr, "FAIL [%s]: expected '%s' in '%s'\n", p_label, p_needle, p_json ? p_json : "(null)");
		return false;
	}
	return true;
}

int test_dds_bake(const std::string &p_dds_b64) {
	char *out = nullptr;
	if (garden_baker_dds_bake_batch_v1(nullptr, &out) == 0 || !expect_contains("dds_null", out, "\"ok\":false")) {
		garden_baker_free_string(out);
		return 1;
	}
	garden_baker_free_string(out);

	const std::string req = "{\"specs\":[{\"dds_bytes_base64\":\"" + p_dds_b64 + "\",\"virtual_path\":\"textures/test.stex\"}]}";
	const int32_t rc = garden_baker_dds_bake_batch_v1(req.c_str(), &out);
	std::vector<uint8_t> stex;
	const bool ok = rc == 0 &&
			expect_contains("dds_ok", out, "\"ok\":true") &&
			expect_contains("dds_w", out, "\"width\":4") &&
			decode_b64_key(out, "\"stex_bytes_base64\":\"", stex) &&
			is_gstf_v2(stex);
	if (!ok) {
		std::fprintf(stderr, "FAIL [dds_bake]: rc=%d stex_sz=%zu json=%s\n", rc, stex.size(), out ? out : "(null)");
	}
	garden_baker_free_string(out);
	return ok ? 0 : 1;
}

int test_openpbr_pack(const std::string &p_dds_b64) {
	char *out = nullptr;
	if (garden_baker_openpbr_pack_v1("{\"mode\":\"bogus\",\"specs\":[]}", &out) == 0 || !expect_contains("pbr_bad_mode", out, "\"ok\":false")) {
		garden_baker_free_string(out);
		return 1;
	}
	garden_baker_free_string(out);

	const std::string slots_req = "{\"mode\":\"slots\",\"specs\":[{\"dds_bytes_base64\":\"" + p_dds_b64 +
			"\",\"smooth_spec_rel_path\":\"textures/test/brick_s.dds\"}]}";
	int32_t rc = garden_baker_openpbr_pack_v1(slots_req.c_str(), &out);
	std::vector<uint8_t> rough_stex;
	bool ok = rc == 0 && expect_contains("pbr_slots", out, "\"ok\":true") &&
			decode_b64_key(out, "\"rough_stex_bytes_base64\":\"", rough_stex) && is_gstf_v2(rough_stex);
	if (!ok) {
		std::fprintf(stderr, "FAIL [openpbr_slots]: rc=%d json=%s\n", rc, out ? out : "(null)");
		garden_baker_free_string(out);
		return 1;
	}
	garden_baker_free_string(out);

	const std::vector<uint8_t> nrm = make_normal_16x16_rgba(false);
	const std::string h_req = "{\"mode\":\"heights\",\"specs\":[{\"normal_rgba8_base64\":\"" + b64_encode(nrm.data(), nrm.size()) +
			"\",\"normal_width\":16,\"normal_height\":16,\"min_dim\":16,\"max_dim\":16,\"dx\":true,\"min_relief_texels\":0.01}]}";
	rc = garden_baker_openpbr_pack_v1(h_req.c_str(), &out);
	std::vector<uint8_t> h_stex;
	ok = rc == 0 && expect_contains("pbr_h_ok", out, "\"status\":\"baked\"") &&
			expect_contains("pbr_h_sidecar", out, "Fo4OpenPbrHeights") &&
			decode_b64_key(out, "\"stex_bytes_base64\":\"", h_stex) && is_gstf_v2(h_stex);
	if (!ok) {
		std::fprintf(stderr, "FAIL [openpbr_heights]: rc=%d json=%s\n", rc, out ? out : "(null)");
		garden_baker_free_string(out);
		return 1;
	}
	garden_baker_free_string(out);

	const std::vector<uint8_t> flat = make_normal_16x16_rgba(true);
	const std::string f_req = "{\"mode\":\"heights\",\"specs\":[{\"normal_rgba8_base64\":\"" + b64_encode(flat.data(), flat.size()) +
			"\",\"normal_width\":16,\"normal_height\":16,\"min_dim\":16,\"max_dim\":16}]}";
	rc = garden_baker_openpbr_pack_v1(f_req.c_str(), &out);
	ok = rc != 0 && expect_contains("pbr_h_flat", out, "\"status\":\"flat\"");
	garden_baker_free_string(out);
	return ok ? 0 : 1;
}

int test_nif_convert() {
	char *out = nullptr;
	if (garden_baker_nif_convert_batch_v1("{\"specs\":[]}", &out) == 0 || !expect_contains("nif_no_radicle", out, "\"ok\":false")) {
		garden_baker_free_string(out);
		return 1;
	}
	garden_baker_free_string(out);

	const char *lod_req = "{\"radicle_lib_path\":\"nonexistent.so\",\"specs\":[{\"mesh_lods\":true}]}";
	if (garden_baker_nif_convert_batch_v1(lod_req, &out) == 0 || !expect_contains("nif_lod_needs_bytes", out, "nif_bytes_base64")) {
		garden_baker_free_string(out);
		return 1;
	}
	garden_baker_free_string(out);

	const char *uv_req = "{\"radicle_lib_path\":\"nonexistent.so\",\"specs\":[{\"unwrap_texel_size\":0.5}]}";
	if (garden_baker_nif_convert_batch_v1(uv_req, &out) == 0 || !expect_contains("nif_uv_needs_bytes", out, "nif_bytes_base64")) {
		garden_baker_free_string(out);
		return 1;
	}
	garden_baker_free_string(out);

	const char *no_bytes_req = "{\"radicle_lib_path\":\"/nonexistent/libradicle.so\",\"specs\":[{\"virtual_path\":\"meshes/test.scn\"}]}";
	if (garden_baker_nif_convert_batch_v1(no_bytes_req, &out) == 0 || !expect_contains("nif_no_bytes", out, "nif_bytes_base64")) {
		garden_baker_free_string(out);
		return 1;
	}
	garden_baker_free_string(out);

	const char *miss_req = "{\"radicle_lib_path\":\"/nonexistent/libradicle.so\",\"specs\":[{\"virtual_path\":\"meshes/test.scn\",\"nif_bytes_base64\":\"TklG\"}]}";
	const int32_t rc = garden_baker_nif_convert_batch_v1(miss_req, &out);
	const bool ok = rc != 0 && expect_contains("nif_fallback", out, "\"fallback\":true");
	garden_baker_free_string(out);
	return ok ? 0 : 1;
}

std::vector<uint8_t> make_uncompressed_dds(
		uint32_t p_w,
		uint32_t p_h,
		uint32_t p_mips,
		uint32_t p_pf_flags,
		uint32_t p_bpp,
		const uint32_t p_masks[4],
		const std::vector<uint8_t> &p_pixels) {
	std::vector<uint8_t> dds(128 + p_pixels.size(), 0);
	std::memcpy(dds.data(), "DDS ", 4);
	put_u32_le(dds, 4, 124);
	put_u32_le(dds, 8, 0x1u | 0x2u | 0x4u | 0x8u | 0x1000u | 0x20000u);
	put_u32_le(dds, 12, p_h);
	put_u32_le(dds, 16, p_w);
	put_u32_le(dds, 20, p_w * (p_bpp / 8u));
	put_u32_le(dds, 28, p_mips);
	put_u32_le(dds, 76, 32);
	put_u32_le(dds, 80, p_pf_flags);
	put_u32_le(dds, 88, p_bpp);
	put_u32_le(dds, 92, p_masks[0]);
	put_u32_le(dds, 96, p_masks[1]);
	put_u32_le(dds, 100, p_masks[2]);
	put_u32_le(dds, 104, p_masks[3]);
	put_u32_le(dds, 108, 0x1000u | (p_mips > 1u ? (0x8u | 0x400000u) : 0u));
	if (!p_pixels.empty()) {
		std::memcpy(dds.data() + 128, p_pixels.data(), p_pixels.size());
	}
	return dds;
}

std::vector<uint8_t> make_dx10_dds(
		uint32_t p_w,
		uint32_t p_h,
		uint32_t p_mips,
		uint32_t p_dxgi,
		const std::vector<uint8_t> &p_pixels) {
	std::vector<uint8_t> dds(148 + p_pixels.size(), 0);
	std::memcpy(dds.data(), "DDS ", 4);
	put_u32_le(dds, 4, 124);
	put_u32_le(dds, 8, 0x1u | 0x2u | 0x4u | 0x1000u | 0x20000u);
	put_u32_le(dds, 12, p_h);
	put_u32_le(dds, 16, p_w);
	put_u32_le(dds, 28, p_mips);
	put_u32_le(dds, 76, 32);
	put_u32_le(dds, 80, 0x4u);
	std::memcpy(dds.data() + 84, "DX10", 4);
	put_u32_le(dds, 108, 0x1000u | (p_mips > 1u ? (0x8u | 0x400000u) : 0u));
	put_u32_le(dds, 128, p_dxgi);
	put_u32_le(dds, 132, 3u); // D3D10_RESOURCE_DIMENSION_TEXTURE2D
	put_u32_le(dds, 140, 1u); // arraySize
	if (!p_pixels.empty()) {
		std::memcpy(dds.data() + 148, p_pixels.data(), p_pixels.size());
	}
	return dds;
}

bool expect_dds_bake_ok(
		const char *p_label,
		const std::vector<uint8_t> &p_dds,
		const char *p_want_w,
		const uint8_t *p_expect_thumb_px = nullptr) {
	const std::string req = "{\"specs\":[{\"dds_bytes_base64\":\"" + b64_encode(p_dds.data(), p_dds.size()) +
			"\",\"virtual_path\":\"textures/fmt_test.stex\",\"need_thumbnail\":true}]}";
	char *out = nullptr;
	const int32_t rc = garden_baker_dds_bake_batch_v1(req.c_str(), &out);
	std::vector<uint8_t> stex;
	std::vector<uint8_t> thumb;
	bool ok = rc == 0 &&
			expect_contains(p_label, out, "\"ok\":true") &&
			expect_contains(p_label, out, p_want_w) &&
			decode_b64_key(out, "\"stex_bytes_base64\":\"", stex) &&
			is_gstf_v2(stex);
	if (!ok) {
		std::fprintf(stderr, "FAIL [%s]: rc=%d stex_sz=%zu json=%s\n", p_label, rc, stex.size(), out ? out : "(null)");
	}
	if (ok && p_expect_thumb_px != nullptr) {
		ok = decode_b64_key(out, "\"thumb_rgba8_base64\":\"", thumb) &&
				thumb.size() >= 4u &&
				thumb[0] == p_expect_thumb_px[0] &&
				thumb[1] == p_expect_thumb_px[1] &&
				thumb[2] == p_expect_thumb_px[2] &&
				thumb[3] == p_expect_thumb_px[3];
		if (!ok) {
			std::fprintf(stderr, "FAIL [%s]: thumb got (%u,%u,%u,%u) expected (%u,%u,%u,%u)\n",
					p_label,
					thumb.size() > 0 ? thumb[0] : 0, thumb.size() > 1 ? thumb[1] : 0,
					thumb.size() > 2 ? thumb[2] : 0, thumb.size() > 3 ? thumb[3] : 0,
					p_expect_thumb_px[0], p_expect_thumb_px[1], p_expect_thumb_px[2], p_expect_thumb_px[3]);
		}
	}
	garden_baker_free_string(out);
	return ok;
}

int test_extra_dds_formats() {
	const uint32_t rgba_masks[4] = { 0x000000FFu, 0x0000FF00u, 0x00FF0000u, 0xFF000000u };
	const uint32_t bgrx_masks[4] = { 0x00FF0000u, 0x0000FF00u, 0x000000FFu, 0x00000000u };
	const uint32_t la16_masks[4] = { 0x000000FFu, 0u, 0u, 0x0000FF00u };
	const uint32_t a8_masks[4] = { 0u, 0u, 0u, 0x000000FFu };

	// 1x1 RGBA8 utility texture (e.g. colorblackzeroalphautility).
	const std::vector<uint8_t> px_1x1 = { 0, 0, 0, 0 };
	if (!expect_dds_bake_ok("rgba8_1x1", make_uncompressed_dds(1, 1, 1, 0x41u, 32, rgba_masks, px_1x1), "\"width\":1", px_1x1.data())) {
		return 1;
	}
	// 2x2 RGBA8 with full mip chain (2x2 + 1x1 = 5 texels).
	const std::vector<uint8_t> px_2x2(20, 128);
	if (!expect_dds_bake_ok("rgba8_2x2", make_uncompressed_dds(2, 2, 2, 0x41u, 32, rgba_masks, px_2x2), "\"width\":2")) {
		return 1;
	}
	// 4x4 legacy 16-bit 0x20001 (L8A8) -> RGBA8 (L,L,L,A).
	std::vector<uint8_t> la_px(42, 0);
	for (size_t i = 0; i < 21; i++) {
		la_px[i * 2 + 0] = 90;
		la_px[i * 2 + 1] = 200;
	}
	const uint8_t la_want[4] = { 90, 90, 90, 200 };
	if (!expect_dds_bake_ok("la16_legacy", make_uncompressed_dds(4, 4, 3, 0x20001u, 16, la16_masks, la_px), "\"width\":4", la_want)) {
		return 1;
	}
	// 4x4 legacy 8-bit A8 -> RGBA8 (0,0,0,A).
	const std::vector<uint8_t> a8_px(21, 173);
	const uint8_t a8_want[4] = { 0, 0, 0, 173 };
	if (!expect_dds_bake_ok("a8_legacy", make_uncompressed_dds(4, 4, 3, 0x2u, 8, a8_masks, a8_px), "\"width\":4", a8_want)) {
		return 1;
	}
	// 4x4 legacy 32-bit BGRX8 -> RGBA8 (R,G,B,255).
	std::vector<uint8_t> bgrx_px(84, 0);
	for (size_t i = 0; i < 21; i++) {
		bgrx_px[i * 4 + 0] = 10; // B
		bgrx_px[i * 4 + 1] = 20; // G
		bgrx_px[i * 4 + 2] = 30; // R
		bgrx_px[i * 4 + 3] = 0;  // X (must expand to 255)
	}
	const uint8_t bgrx_want[4] = { 30, 20, 10, 255 };
	if (!expect_dds_bake_ok("bgrx8_legacy", make_uncompressed_dds(4, 4, 3, 0x40u, 32, bgrx_masks, bgrx_px), "\"width\":4", bgrx_want)) {
		return 1;
	}
	// 2x2 DX10 equivalents (49=R8G8_UNORM, 65=A8, 88=BGRX8).
	std::vector<uint8_t> rg_px(10, 0);
	for (size_t i = 0; i < 5; i++) {
		rg_px[i * 2 + 0] = 32;
		rg_px[i * 2 + 1] = 192;
	}
	const uint8_t rg_want[4] = { 32, 192, 0, 255 };
	if (!expect_dds_bake_ok("dx10_49_2x2", make_dx10_dds(2, 2, 2, 49u, rg_px), "\"width\":2", rg_want)) {
		return 1;
	}
	if (!expect_dds_bake_ok("dx10_65_2x2", make_dx10_dds(2, 2, 2, 65u, std::vector<uint8_t>(5, 128)), "\"width\":2")) {
		return 1;
	}
	if (!expect_dds_bake_ok("dx10_88_2x2", make_dx10_dds(2, 2, 2, 88u, std::vector<uint8_t>(20, 40)), "\"width\":2")) {
		return 1;
	}
	// 4x4 RGBA8 with DDSD_PITCH (0x8) and row pitch 24 bytes (16 pixel bytes + 8 sentinel padding bytes).
	{
		const uint32_t pitch_mip0 = 24u;
		std::vector<uint8_t> pitched_px;
		const uint8_t row_colors[4][4] = {
			{ 10, 20, 30, 255 },
			{ 200, 100, 50, 255 },
			{ 40, 180, 90, 255 },
			{ 25, 75, 225, 255 },
		};
		for (int y = 0; y < 4; y++) {
			for (int x = 0; x < 4; x++) {
				pitched_px.insert(pitched_px.end(), row_colors[y], row_colors[y] + 4);
			}
			pitched_px.insert(pitched_px.end(), pitch_mip0 - 16u, 0xAAu);
		}
		// Mip 1 (2x2) and mip 2 (1x1), tightly 4-byte aligned.
		for (int i = 0; i < 4 + 1; i++) {
			pitched_px.insert(pitched_px.end(), row_colors[0], row_colors[0] + 4);
		}
		std::vector<uint8_t> pitched_dds = make_uncompressed_dds(4, 4, 3, 0x41u, 32, rgba_masks, pitched_px);
		put_u32_le(pitched_dds, 20, pitch_mip0);
		const std::string req = "{\"specs\":[{\"dds_bytes_base64\":\"" + b64_encode(pitched_dds.data(), pitched_dds.size()) +
				"\",\"virtual_path\":\"textures/pitched_test.stex\",\"need_thumbnail\":true}]}";
		char *pout = nullptr;
		const int32_t prc = garden_baker_dds_bake_batch_v1(req.c_str(), &pout);
		std::vector<uint8_t> pthumb;
		bool pok = prc == 0 &&
				expect_contains("rgba8_pitched", pout, "\"ok\":true") &&
				expect_contains("rgba8_pitched", pout, "\"width\":4") &&
				decode_b64_key(pout, "\"thumb_rgba8_base64\":\"", pthumb) &&
				pthumb.size() >= 64u;
		if (pok) {
			for (int y = 0; y < 4 && pok; y++) {
				for (int x = 0; x < 4 && pok; x++) {
					const size_t o = static_cast<size_t>((y * 4 + x) * 4);
					for (int c = 0; c < 4; c++) {
						if (pthumb[o + c] != row_colors[y][c]) {
							std::fprintf(stderr, "FAIL [rgba8_pitched]: px(%d,%d) ch %d got %u expected %u\n",
									x, y, c, pthumb[o + c], row_colors[y][c]);
							pok = false;
							break;
						}
					}
				}
			}
		} else {
			std::fprintf(stderr, "FAIL [rgba8_pitched]: rc=%d thumb_sz=%zu json=%s\n", prc, pthumb.size(), pout ? pout : "(null)");
		}
		garden_baker_free_string(pout);
		if (!pok) {
			return 1;
		}
	}
	// 6x6 DX10 RG8 (49) with DDSD_PITCH (0x8): mip 0 pitch 20 (12 px + 8 pad),
	// mip 1 (3x3) DWORD-aligned pitch 8 (6 px + 2 pad), mip 2 (1x1) pitch 4 (2 px + 2 pad).
	// Bake with max_dim=3 to select mip 1 and assert exact mip-1 colors with zero padding bleed.
	{
		const uint32_t mip0_pitch = 20u;
		std::vector<uint8_t> rg_pitched_px;
		// Mip 0 (6x6): distinct decoy color + 0xAA row padding.
		for (int y = 0; y < 6; y++) {
			for (int x = 0; x < 6; x++) {
				rg_pitched_px.push_back(5u);
				rg_pitched_px.push_back(10u);
			}
			rg_pitched_px.insert(rg_pitched_px.end(), mip0_pitch - 12u, 0xAAu);
		}
		// Mip 1 (3x3): distinct per-row (R,G) colors + 2 bytes of 0xBB padding per row (pitch 8).
		const uint8_t mip1_rg[3][2] = {
			{ 16, 200 },
			{ 120, 40 },
			{ 220, 100 },
		};
		for (int y = 0; y < 3; y++) {
			for (int x = 0; x < 3; x++) {
				rg_pitched_px.push_back(mip1_rg[y][0]);
				rg_pitched_px.push_back(mip1_rg[y][1]);
			}
			rg_pitched_px.push_back(0xBBu);
			rg_pitched_px.push_back(0xBBu);
		}
		// Mip 2 (1x1): 2 bytes + 2 bytes of 0xCC padding (pitch 4).
		rg_pitched_px.push_back(77u);
		rg_pitched_px.push_back(88u);
		rg_pitched_px.push_back(0xCCu);
		rg_pitched_px.push_back(0xCCu);

		std::vector<uint8_t> rg_pitched_dds = make_dx10_dds(6, 6, 3, 49u, rg_pitched_px);
		put_u32_le(rg_pitched_dds, 8, 0x1u | 0x2u | 0x4u | 0x8u | 0x1000u | 0x20000u); // add DDSD_PITCH
		put_u32_le(rg_pitched_dds, 20, mip0_pitch);
		const std::string req = "{\"specs\":[{\"dds_bytes_base64\":\"" + b64_encode(rg_pitched_dds.data(), rg_pitched_dds.size()) +
				"\",\"virtual_path\":\"textures/rg8_pitched_mip1.stex\",\"max_dim\":3,\"need_thumbnail\":true}]}";
		char *rout = nullptr;
		const int32_t rrc = garden_baker_dds_bake_batch_v1(req.c_str(), &rout);
		std::vector<uint8_t> rthumb;
		bool rok = rrc == 0 &&
				expect_contains("rg8_pitched_mip1", rout, "\"ok\":true") &&
				expect_contains("rg8_pitched_mip1", rout, "\"width\":3") &&
				expect_contains("rg8_pitched_mip1", rout, "\"height\":3") &&
				decode_b64_key(rout, "\"thumb_rgba8_base64\":\"", rthumb) &&
				rthumb.size() >= 36u;
		if (rok) {
			for (int y = 0; y < 3 && rok; y++) {
				for (int x = 0; x < 3 && rok; x++) {
					const size_t o = static_cast<size_t>((y * 3 + x) * 4);
					const uint8_t want[4] = { mip1_rg[y][0], mip1_rg[y][1], 0u, 255u };
					for (int c = 0; c < 4; c++) {
						if (rthumb[o + c] != want[c]) {
							std::fprintf(stderr, "FAIL [rg8_pitched_mip1]: px(%d,%d) ch %d got %u expected %u\n",
									x, y, c, rthumb[o + c], want[c]);
							rok = false;
							break;
						}
					}
				}
			}
		} else {
			std::fprintf(stderr, "FAIL [rg8_pitched_mip1]: rc=%d thumb_sz=%zu json=%s\n", rrc, rthumb.size(), rout ? rout : "(null)");
		}
		garden_baker_free_string(rout);
		if (!rok) {
			return 1;
		}
	}
	// Block-compressed DXT1 < 4x4 must still be rejected.
	const std::vector<uint8_t> dxt_2x2 = make_dx10_dds(2, 2, 1, 71u, std::vector<uint8_t>(8, 0));
	const std::string bad_req = "{\"specs\":[{\"dds_bytes_base64\":\"" + b64_encode(dxt_2x2.data(), dxt_2x2.size()) + "\"}]}";
	char *out = nullptr;
	const int32_t bad_rc = garden_baker_dds_bake_batch_v1(bad_req.c_str(), &out);
	const bool bad_ok = bad_rc != 0 && expect_contains("dxt1_2x2_rejected", out, "\"ok\":false");
	if (!bad_ok) {
		std::fprintf(stderr, "FAIL [dxt1_2x2_rejected]: rc=%d json=%s\n", bad_rc, out ? out : "(null)");
	}
	garden_baker_free_string(out);
	return bad_ok ? 0 : 1;
}

} // namespace

int main() {
	const std::vector<uint8_t> dds = make_dxt1_4x4_full_dds();
	const std::string dds_b64 = b64_encode(dds.data(), dds.size());
	if (test_dds_bake(dds_b64) != 0) {
		std::fprintf(stderr, "FAIL: test_dds_bake\n");
		return 1;
	}
	if (test_extra_dds_formats() != 0) {
		std::fprintf(stderr, "FAIL: test_extra_dds_formats\n");
		return 1;
	}
	if (test_openpbr_pack(dds_b64) != 0) {
		std::fprintf(stderr, "FAIL: test_openpbr_pack\n");
		return 1;
	}
	if (test_nif_convert() != 0) {
		std::fprintf(stderr, "FAIL: test_nif_convert\n");
		return 1;
	}
	std::printf("garden_baker_smoke_meshes: ALL PASSED\n");
	return 0;
}

/**************************************************************************/
/*  ucaps.h                                                               */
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

#pragma once

// This file was generated using the `misc/scripts/ucaps_fetch.py` script.

#define LTU_LEN 1525
#define UTL_LEN 1508


static const int caps_table[LTU_LEN][2] = {
#include "ucaps_ltu_a.inc"
#include "ucaps_ltu_b.inc"
};

static const int reverse_caps_table[UTL_LEN][2] = {
#include "ucaps_utl_a.inc"
#include "ucaps_utl_b.inc"
};

inline int _find_upper(int p_char) {
	int low = 0;
	int high = LTU_LEN - 1;
	int middle;

	while (low <= high) {
		middle = (low + high) / 2;

		if (p_char < caps_table[middle][0]) {
			high = middle - 1; // Search low end of array.
		} else if (caps_table[middle][0] < p_char) {
			low = middle + 1; // Search high end of array.
		} else {
			return caps_table[middle][1];
		}
	}

	return p_char;
}

inline int _find_lower(int p_char) {
	int low = 0;
	int high = UTL_LEN - 1;
	int middle;

	while (low <= high) {
		middle = (low + high) / 2;

		if (p_char < reverse_caps_table[middle][0]) {
			high = middle - 1; // Search low end of array.
		} else if (reverse_caps_table[middle][0] < p_char) {
			low = middle + 1; // Search high end of array.
		} else {
			return reverse_caps_table[middle][1];
		}
	}

	return p_char;
}

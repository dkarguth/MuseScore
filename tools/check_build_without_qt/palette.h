/*
 * SPDX-License-Identifier: GPL-3.0-only
 * MuseScore-CLA-applies
 *
 * MuseScore
 * Music Composition & Notation
 *
 * Copyright (C) 2026 MuseScore Limited and others
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 3 as
 * published by the Free Software Foundation.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <https://www.gnu.org/licenses/>.
 */
#pragma once

#include <cstdint>

namespace noqt {
//! Prepares a rendered RGB image for a 256-colour (palette) display.
//!
//! In palette modes Windows maps every pixel to the nearest colour of the
//! current palette, which turns anti-aliased greys into whatever happens to be
//! close (often the desktop blue). Only the 20 reserved "static" colours are
//! guaranteed to be there in every palette, so this rewrites the image to use
//! only those:
//! - neutral pixels (all of the music, normally) become the nearest of the four
//!   pure greys black, #808080, #C0C0C0 and white: a coarser anti-aliasing,
//!   but without a tint, and thin lines stay solid;
//! - coloured pixels become the nearest of the 16 standard VGA colours.
//!
//! rgb: width x height pixels, 3 bytes each, `stride` bytes per row.
void reduceToStaticPalette(uint8_t* rgb, int width, int height, int stride);
}

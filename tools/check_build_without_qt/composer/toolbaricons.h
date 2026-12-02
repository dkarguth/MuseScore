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
#include <string>
#include <vector>

#include <wx/wx.h>

namespace icons {
//! Icons are square, this big
const int BOX = 20;

//! A glyph of MuseScore's icon font (src/framework/ui/view/iconcodes.h), as 8-bit coverage
std::vector<uint8_t> glyph(uint32_t code);
//! A drawing of our own, or what the palette shows for a piece of notation ("fermata"...), by its name
std::vector<uint8_t> named(const std::string& name);

//! A toolbar icon, and its disabled form
void make(const std::vector<uint8_t>& coverage, const wxColour& colour, bool paletteMode, wxBitmap& normal, wxBitmap& disabled);
}

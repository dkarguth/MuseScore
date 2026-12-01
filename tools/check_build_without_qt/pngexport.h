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
#include <functional>
#include <string>

//! Renders rows [y, y + count) of the picture, 3 bytes per pixel, over what the buffer holds
using RenderRows = std::function<void (int y, int count, uint8_t* rgb)>;

struct PngOptions {
    int width = 0;
    int height = 0;
    double dpi = 300.0;
    bool transparent = false;   // the background
    bool grayscale = false;
};

//! The picture as a PNG file, rendered and compressed a band of rows at a time (a
//! page at 600 dpi would need 100 MB at once)
std::string makePng(const PngOptions& options, const RenderRows& render);

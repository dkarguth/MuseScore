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
#include "palette.h"

#include <algorithm>
#include <cstdlib>

namespace {
// The pure greys among Windows' reserved palette colours
const int GREYS[] = { 0, 128, 192, 255 };

// The 16 standard VGA colours (all reserved palette colours)
const uint8_t VGA[16][3] = {
    { 0, 0, 0 }, { 128, 0, 0 }, { 0, 128, 0 }, { 128, 128, 0 },
    { 0, 0, 128 }, { 128, 0, 128 }, { 0, 128, 128 }, { 192, 192, 192 },
    { 128, 128, 128 }, { 255, 0, 0 }, { 0, 255, 0 }, { 255, 255, 0 },
    { 0, 0, 255 }, { 255, 0, 255 }, { 0, 255, 255 }, { 255, 255, 255 },
};

// Anti-aliased black on white stays (nearly) neutral; real colours don't
const int NEUTRAL_TOLERANCE = 24;

// Nearest pure grey. (Ordered dithering was tried: it breaks the sub-pixel
// thin staff lines and stems into dotted lines.)
uint8_t nearestGrey(int value)
{
    int best = GREYS[0];
    for (int g : GREYS) {
        if (std::abs(value - g) < std::abs(value - best)) {
            best = g;
        }
    }
    return static_cast<uint8_t>(best);
}

const uint8_t* nearestVga(int r, int g, int b)
{
    const uint8_t* best = VGA[0];
    int bestDist = 1 << 30;
    for (const auto& c : VGA) {
        const int dr = r - c[0];
        const int dg = g - c[1];
        const int db = b - c[2];
        const int d = 2 * dr * dr + 4 * dg * dg + 3 * db * db;
        if (d < bestDist) {
            bestDist = d;
            best = c;
        }
    }
    return best;
}
}

void noqt::reduceToStaticPalette(uint8_t* rgb, int width, int height, int stride)
{
    for (int y = 0; y < height; ++y) {
        uint8_t* p = rgb + static_cast<ptrdiff_t>(y) * stride;
        for (int x = 0; x < width; ++x, p += 3) {
            const int r = p[0];
            const int g = p[1];
            const int b = p[2];
            if (std::max({ r, g, b }) - std::min({ r, g, b }) <= NEUTRAL_TOLERANCE) {
                const int luma = (r * 299 + g * 587 + b * 114) / 1000;
                p[0] = p[1] = p[2] = nearestGrey(luma);
            } else {
                const uint8_t* c = nearestVga(r, g, b);
                p[0] = c[0];
                p[1] = c[1];
                p[2] = c[2];
            }
        }
    }
}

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

#include <cstddef>

//! What a page export or render drew (and skipped)
struct RenderStats {
    size_t paths = 0;
    size_t polygons = 0;
    size_t texts = 0;
    size_t glyphs = 0;
    size_t missingGlyphs = 0;
    size_t pixmaps = 0;       // not drawn
    size_t dashedAsSolid = 0; // raster only: dashed pens drawn solid
};

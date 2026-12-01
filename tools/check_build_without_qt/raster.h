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

#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_STROKER_H

#include "draw/types/drawdata.h"

#include "renderstats.h"
#include "textoutliner.h"

//! Anti-aliased software renderer for recorded drawing commands (DrawData),
//! using only FreeType: its "smooth" rasterizer fills any outline (not just
//! glyphs) and FT_Stroker turns pen strokes into outlines.
//! Toolkit independent: the result is a plain RGB buffer.
class PageRasterizer
{
public:
    PageRasterizer();
    ~PageRasterizer();
    PageRasterizer(const PageRasterizer&) = delete;
    PageRasterizer& operator=(const PageRasterizer&) = delete;

    //! Renders onto a white background (or, with clear false, over what the buffer holds).
    //! rgb: width x height pixels, 3 bytes each, `stride` bytes per row.
    //! scale: pixels per logical (page) unit; (originX, originY): the page
    //! position, in logical units, that maps to pixel (0, 0).
    void render(const muse::draw::DrawData& data, double scale, double originX, double originY,
                uint8_t* rgb, int width, int height, int stride, RenderStats& stats, bool clear = true);

private:
    struct Target;
    struct DevPath;

    void renderItem(const muse::draw::DrawData& dd, const muse::draw::DrawData::Item& item, Target& t);
    //! Splits a path (in pixels) into the dashes of a pen
    static void dash(const DevPath& path, const std::vector<double>& pattern, DevPath& out);
    void fill(const DevPath& path, const muse::draw::Color& color, bool evenOdd, Target& t);
    void stroke(const DevPath& path, const muse::draw::Pen& pen, double penScale, Target& t);

    FT_Library m_lib = nullptr;
    FT_Stroker m_stroker = nullptr;
    TextOutliner m_text;
};

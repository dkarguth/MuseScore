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

#include <map>
#include <memory>
#include <string>

#include <ft2build.h>
#include FT_FREETYPE_H

#include "draw/types/drawdata.h"
#include "global/types/bytearray.h"

#include "renderstats.h"

namespace muse::draw {
class IFontsDatabase;
}

//! Receives outlines (contours are implicitly closed when filled)
class OutlineSink
{
public:
    virtual ~OutlineSink() = default;
    virtual void moveTo(double x, double y) = 0;
    virtual void lineTo(double x, double y) = 0;
    virtual void quadTo(double cx, double cy, double x, double y) = 0;
    virtual void cubicTo(double c1x, double c1y, double c2x, double c2y, double x, double y) = 0;
};

//! Converts recorded text (DrawText + its state's font) into glyph outlines with
//! FreeType, using the font files registered in the IFontsDatabase.
class TextOutliner
{
public:
    TextOutliner();
    ~TextOutliner();
    TextOutliner(const TextOutliner&) = delete;
    TextOutliner& operator=(const TextOutliner&) = delete;

    //! Emits the outlines in the text's logical coordinates
    void outline(const muse::draw::DrawText& text, const muse::draw::Font& font, OutlineSink& sink, RenderStats& stats);

private:
    FT_Face face(const std::string& path);

    FT_Library m_lib = nullptr;
    std::shared_ptr<muse::draw::IFontsDatabase> m_fdb;
    std::map<std::string, FT_Face> m_faces;
    std::map<std::string, muse::ByteArray> m_data; // FreeType keeps pointers into these
};

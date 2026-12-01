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

#include <memory>
#include <string>
#include <vector>

#include "draw/types/drawdata.h"
#include "draw/types/geometry.h"

#include "renderstats.h"
#include "textoutliner.h"

//! Writes pages of recorded drawing commands as a PDF file, without Qt. Text is drawn as
//! glyph outlines (so no fonts are needed), with the words as invisible text over them
//! so that they can be searched and copied.
class PdfExporter
{
public:
    PdfExporter(const std::string& title, const std::string& author);

    //! pageSize: in the drawing's units, 1200 per inch
    void addPage(const muse::draw::DrawData& data, const muse::SizeF& pageSize, RenderStats& stats);
    //! The whole file
    std::string finish();

private:
    int addObject(const std::string& body);
    std::string opacity(double fill, double stroke);

    std::string m_title;
    std::string m_author;
    std::vector<std::string> m_objects;     // bodies; number = index + 1
    std::vector<int> m_pages;
    std::vector<std::string> m_opacities;   // /G0, /G1...: "ca CA" pairs
    TextOutliner m_outliner;
};

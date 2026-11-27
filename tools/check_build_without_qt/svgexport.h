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

#include <string>

#include "draw/types/drawdata.h"
#include "draw/types/geometry.h"

#include "renderstats.h"

//! Writes recorded drawing commands (BufferedPaintProvider's DrawData) as SVG,
//! without Qt. Text is converted to glyph outlines with FreeType, using the
//! font files registered in the IFontsDatabase, so the SVG needs no fonts.
using SvgExportStats = RenderStats;

bool writeSvg(const muse::draw::DrawData& data, const muse::SizeF& pageSize, const std::string& outPath,
              SvgExportStats& stats);

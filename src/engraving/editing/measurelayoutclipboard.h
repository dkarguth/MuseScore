/*
 * SPDX-License-Identifier: GPL-3.0-only
 * MuseScore-Studio-CLA-applies
 *
 * MuseScore Studio
 * Music Composition & Notation
 *
 * Copyright (C) 2025 MuseScore Limited and others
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

#include <vector>

#include "types/bytearray.h"

#include "../types/fraction.h"

namespace mu::engraving {
class Score;
class Selection;

//! Copies and pastes the "shape" of a range of whole measures: their actual
//! lengths, system/page/section breaks, stretch and measure-count exclusion.
//! Used by "Paste with measure layout" so that a passage can be duplicated
//! without having to re-split measures and re-insert breaks by hand.
class MeasureLayoutClipboard
{
public:
    static constexpr const char* MIME_TYPE = "application/musescore/measurelayout";

    struct MeasureInfo {
        Fraction ticks;
        bool irregular = false;
        double userStretch = 1.0;
        bool lineBreak = false;
        bool pageBreak = false;
        bool sectionBreak = false;
        bool noBreak = false;
    };

    using Layout = std::vector<MeasureInfo>;

    /// Layout of the measures in a range selection. Empty if the selection is not a
    /// range that starts and ends on measure boundaries.
    static Layout read(const Selection& selection);

    static muse::ByteArray toMimeData(const Layout& layout);
    static Layout fromMimeData(const muse::ByteArray& data);

    /// Pastes `staffListData` (regular range clipboard content) at the start of the
    /// measure selected in `score`, after first resizing (and, if needed, appending)
    /// destination measures to match `layout`; then applies the layout's breaks,
    /// stretch and count exclusion to those measures. Must be called inside a command.
    /// Returns false (and sets MScore error) on failure.
    static bool paste(Score* score, const muse::ByteArray& staffListData, const Layout& layout);
};
}

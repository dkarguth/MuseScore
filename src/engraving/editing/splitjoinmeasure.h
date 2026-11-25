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

#include "../types/fraction.h"

namespace mu::engraving {
class MasterScore;
class Measure;

struct SplitMeasureOptions {
    /// Put a system break between the two resulting measures. If the original
    /// measure ended with a system break, that break is moved here instead.
    bool lineBreakBetween = false;
    /// Mark the second resulting measure as excluded from measure count.
    bool excludeSecondFromCount = false;
};

class SplitJoinMeasure
{
public:
    using SplitOptions = SplitMeasureOptions;

    /// Splits the measure at the given tick. The tick does not need to coincide with a
    /// note or rest: notes that cross the split point are divided and tied.
    /// Layout breaks and measure properties of the original measure are preserved.
    static void splitMeasure(MasterScore* masterScore, const Fraction& tick, const SplitOptions& options = SplitOptions());

    /// Splits every measure in [startTick, endTick) at `offset` from the start of each
    /// measure (or from the end, if `fromEnd`). Measures too short to split are skipped.
    /// Returns the number of measures that were split.
    static int splitMeasures(MasterScore* masterScore, const Fraction& startTick, const Fraction& endTick, const Fraction& offset,
                             bool fromEnd, const SplitOptions& options = SplitOptions());

    /// Joins the measures from tick1 up to (including) tick2.
    static void joinMeasures(MasterScore* masterScore, const Fraction& tick1, const Fraction& tick2);
};
}

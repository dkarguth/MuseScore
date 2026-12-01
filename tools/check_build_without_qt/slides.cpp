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

//! Convert to Slides for noqt::Document, as MuseScore's SlidesDialog does it with the
//! engine's hymnal tools.

#include "documentimpl.h"

#include <algorithm>

#include "engraving/dom/measure.h"
#include "engraving/editing/hymnaltools.h"
#include "engraving/style/style.h"

using namespace muse;
using namespace mu::engraving;

noqt::SlidesInfo noqt::Document::slidesInfo() const
{
    SlidesInfo info;
    MasterScore* score = m->score;
    info.lyricLines = std::max(1, hymnal::detectVerseCount(score));
    info.linesPerVerse = std::min(std::max(1, score->style().styleI(Sid::lyricsLinesPerVerse)), 4);
    const Fraction chorus = hymnal::chorusTick(score);
    if (chorus >= Fraction(0, 1)) {
        const Measure* measure = score->tick2measure(chorus);
        info.chorusMeasure = measure ? measure->no() + 1 : 1;
    }
    info.hasRepeats = hymnal::hasRepeats(score);
    return info;
}

bool noqt::Document::saveSlides(const SlidesOptions& o, const std::string& path, std::string& error)
{
    m->endEditText();
    hymnal::SlidesOptions options;
    options.verseCount = o.verses;
    options.linesPerVerse = o.linesPerVerse;
    options.pageWidth = o.width;
    options.pageHeight = o.height;
    options.marginLeftRight = o.marginLeftRight;
    options.marginTop = o.marginTop;
    options.marginBottom = o.marginBottom;
    options.removeBreaks = o.removeBreaks;
    options.expandRepeats = o.expandRepeats;
    options.removeFrames = o.removeFrames;
    options.newSlidePerVerse = o.newSlidePerVerse;
    options.chorusOnNewSlide = o.chorusOnNewSlide;
    options.measuresPerSystem = o.measuresPerSystem;
    options.onlyManualSystemBreaks = o.onlyManualSystemBreaks;
    options.slideSpacing = o.slideSpacing;
    options.spatiumMM = o.staffSpace * 25.4;
    options.hidePageNumbersHeadersFooters = o.hidePageNumbers;
    options.lyricsFontSize = o.lyricsSize;
    options.lyricsBold = o.lyricsBold;
    options.justifyLyrics = o.evenOutLyrics;

    std::unique_ptr<MasterScore> slides(hymnal::convertToSlides(m->score, options));
    m->repaint(); // (repeats are unrolled on a copy, but the score is laid out again)
    if (!slides) {
        error = "the slides couldn't be made";
        return false;
    }
    if (!hymnal::saveAsMscz(slides.get(), io::path_t(path))) {
        error = "can't write the file";
        return false;
    }
    return true;
}

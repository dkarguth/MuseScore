/*
 * SPDX-License-Identifier: GPL-3.0-only
 * MuseScore-Studio-CLA-applies
 *
 * MuseScore Studio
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

#include "global/io/path.h"

#include "../types/fraction.h"

namespace mu::engraving {
class ChordRest;
class MasterScore;
class Score;
class Segment;
class StaffText;

//! Tools for preparing hymns: the chorus tag and the "page score to slides" converter.
namespace hymnal {
//! The chorus tag marks where the verses end and the chorus begins.
//! It is a non-printing staff text; a score has at most one.
StaffText* findChorusTag(const Score* score);

//! Tick of the chorus tag, or -1 if the score has none
Fraction chorusTick(const Score* score);

//! Puts the chorus tag at the given note/rest, replacing an existing tag (undoable; call within a command)
void setChorusTag(Score* score, ChordRest* cr);

//! Removes the chorus tag, if any (undoable; call within a command)
void removeChorusTag(Score* score);

//! Number of lyric lines used before the chorus tag (or in the whole score without one).
//! This is the number of verses, unless verses use more than one line (see SlidesOptions::linesPerVerse).
int detectVerseCount(const Score* score);

//! Whether the score has repeats, voltas or jumps that would play some measures more than once
bool hasRepeats(MasterScore* score);

//! The words sung after a D.S. are a lyric line starting with "D.S." (often in italics, on the
//! tenor's line), at the measures the D.S. goes back to. A D.S. without a segno there (hymnals
//! often print the words instead of the sign): adds the segno where the words begin. Returns
//! whether it did.
bool addSegnoAtDSWords(MasterScore* score);

struct SlidesOptions {
    int verseCount = 1;
    //! Lyric lines per verse. Hymns often give each verse one line for the first time through a
    //! repeat and another for the second time: with 2, verse k uses line 2k the first time and
    //! line 2k+1 the second time (needs expandRepeats).
    int linesPerVerse = 1;

    // slide size in inches
    double pageWidth = 7.11;
    double pageHeight = 4.0;
    double marginLeftRight = 0.45;
    double marginTop = 0.3;
    double marginBottom = 0.15;

    bool removeBreaks = true;           // existing line, page and section breaks
    bool expandRepeats = true;          // write out repeats, voltas, D.S./D.C. and codas
    bool removeFrames = true;           // title and other vertical/text frames
    bool newSlidePerVerse = true;       // page break before each verse's copy
    bool chorusOnNewSlide = true;       // page break before the chorus (which comes once, after the last verse)
    int measuresPerSystem = 0;          // 0 = automatic
    bool onlyManualSystemBreaks = false; // "disable automatic system breaks" on the slides

    bool slideSpacing = true;           // wider staff and system distances
    double spatiumMM = 0.064 * 25.4;    // staff space in mm (0.064 in), 0 = keep
    bool hidePageNumbersHeadersFooters = true;
    double lyricsFontSize = 15.0;       // 0 = keep
    double melismaDotDiameter = 0.35;   // lyric extender dot size in sp, 0 = keep
    bool lyricsBold = true;
    bool justifyLyrics = false;         // "even out space between words" for the lyrics
};

//! Builds a new score for slides from `original` (which is not modified):
//! the music is written out once per verse; in each copy the verse part keeps
//! only that verse's lyrics (moved to the first lyric line), the chorus keeps all its lyrics.
//! The caller owns the returned score.
MasterScore* convertToSlides(MasterScore* original, const SlidesOptions& options);

//! Saves a score (e.g. one made by convertToSlides) as a .mscz file
bool saveAsMscz(MasterScore* score, const muse::io::path_t& path);

//! Puts a verse tag (start of verse `verse`, 1-based) at the given segment (undoable; call within a command)
void setVerseTag(Score* score, Segment* segment, int verse);

//! Slides metadata, stored as score properties (metaTags) of a score made by convertToSlides,
//! for scripts that turn the exported slide images into a presentation:
//!   slidesFormat         "1" (version of this format)
//!   slidesTitle          song title
//!   slidesComposer       composer
//!   slidesLyricist       lyricist (author of the words)
//!   slidesVerses         number of verses, e.g. "3"
//!   slidesVerseSlides    slides per verse, comma-separated, e.g. "2,2,2"
//!   slidesChorusSlides   slides in the chorus, e.g. "3" ("0" if no chorus)
//!   slidesPages          one label per page/slide in order: "<verse>-<slide>" or "C-<slide>",
//!                        e.g. "1-1,1-2,2-1,2-2,3-1,3-2,C-1,C-2,C-3"
//! The slide lists depend on the layout, so they are recomputed whenever the score is saved.
inline constexpr const char16_t* SLIDES_FORMAT_TAG = u"slidesFormat";
inline constexpr const char16_t* SLIDES_TITLE_TAG = u"slidesTitle";
inline constexpr const char16_t* SLIDES_COMPOSER_TAG = u"slidesComposer";
inline constexpr const char16_t* SLIDES_LYRICIST_TAG = u"slidesLyricist";
inline constexpr const char16_t* SLIDES_VERSES_TAG = u"slidesVerses";
inline constexpr const char16_t* SLIDES_VERSE_SLIDES_TAG = u"slidesVerseSlides";
inline constexpr const char16_t* SLIDES_CHORUS_SLIDES_TAG = u"slidesChorusSlides";
inline constexpr const char16_t* SLIDES_PAGES_TAG = u"slidesPages";

//! Recomputes the slides metadata from the current layout. Does nothing for scores without slides metadata.
void updateSlidesInfo(Score* score);

//! Fills the title, subtitle, composer and lyricist texts of the title frame from the score's
//! metadata (File > Project properties), creating the frame and texts as needed. Empty
//! properties leave the score alone. Must be called inside a command. Returns true if anything changed.
bool fillTitleFrameFromProperties(Score* score);
}
}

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

#include <gtest/gtest.h>

#include "engraving/dom/barline.h"
#include "engraving/dom/chord.h"
#include "engraving/dom/lyrics.h"
#include "engraving/dom/masterscore.h"
#include "engraving/dom/measure.h"
#include "engraving/dom/note.h"
#include "engraving/dom/segment.h"
#include "engraving/dom/tie.h"
#include "engraving/editing/measurelayoutclipboard.h"
#include "engraving/editing/splitjoinmeasure.h"
#include "engraving/editing/undo.h"

#include "utils/scorerw.h"

using namespace mu::engraving;

static const String DATA_DIR(u"measurelayout_data/");

namespace {
struct NoteInfo {
    Fraction tick;
    Fraction ticks;
    int pitch = 0;
    String lyric;
    bool tiedForward = false;
    bool tiedBack = false;
};

std::vector<NoteInfo> notesOf(Measure* m)
{
    std::vector<NoteInfo> result;
    for (Segment* s = m->first(SegmentType::ChordRest); s; s = s->next(SegmentType::ChordRest)) {
        EngravingItem* e = s->element(0);
        if (!e || !e->isChord()) {
            continue;
        }
        Chord* c = toChord(e);
        NoteInfo info;
        info.tick = c->tick();
        info.ticks = c->ticks();
        info.pitch = c->upNote()->pitch();
        info.lyric = c->lyrics().empty() ? String() : c->lyrics().front()->plainText();
        info.tiedForward = c->upNote()->tieFor() != nullptr;
        info.tiedBack = c->upNote()->tieBack() != nullptr;
        result.push_back(info);
    }
    return result;
}

std::vector<Measure*> measures(Score* score)
{
    std::vector<Measure*> result;
    for (Measure* m = score->firstMeasure(); m; m = m->nextMeasure()) {
        result.push_back(m);
    }
    return result;
}

size_t lyricCount(Score* score)
{
    size_t n = 0;
    for (Measure* m : measures(score)) {
        for (const NoteInfo& ni : notesOf(m)) {
            if (!ni.lyric.isEmpty()) {
                ++n;
            }
        }
    }
    return n;
}
}

class Engraving_MeasureLayoutTests : public ::testing::Test
{
};

// Split the last beat off a measure that ends a system: notes and lyrics are
// kept, the system break moves between the parts, and undo restores everything.
TEST_F(Engraving_MeasureLayoutTests, splitAtBeatKeepsNotesLyricsAndMovesBreak)
{
    MasterScore* score = ScoreRW::readScore(DATA_DIR + u"hymn.mscx");
    ASSERT_TRUE(score);
    ASSERT_EQ(measures(score).size(), 3u);
    ASSERT_TRUE(score->firstMeasure()->lineBreak());

    SplitJoinMeasure::SplitOptions options;
    options.lineBreakBetween = true;
    options.excludeSecondFromCount = true;

    score->startCmd(TranslatableString::untranslatable("test"));
    SplitJoinMeasure::splitMeasure(score, Fraction(3, 4), options);
    score->endCmd();
    EXPECT_EQ(MScore::_error, MsError::MS_NO_ERROR);

    std::vector<Measure*> ms = measures(score);
    ASSERT_EQ(ms.size(), 4u);
    EXPECT_EQ(ms[0]->ticks(), Fraction(3, 4));
    EXPECT_EQ(ms[1]->ticks(), Fraction(1, 4));
    EXPECT_TRUE(ms[0]->lineBreak());
    EXPECT_FALSE(ms[1]->lineBreak());
    EXPECT_FALSE(ms[0]->irregular());
    EXPECT_TRUE(ms[1]->irregular());

    std::vector<NoteInfo> n0 = notesOf(ms[0]);
    std::vector<NoteInfo> n1 = notesOf(ms[1]);
    ASSERT_EQ(n0.size(), 3u);
    ASSERT_EQ(n1.size(), 1u);
    EXPECT_EQ(n0[0].lyric, u"Hal");
    EXPECT_EQ(n0[2].lyric, u"lu");
    EXPECT_EQ(n1[0].pitch, 65);
    EXPECT_EQ(n1[0].lyric, u"jah");
    EXPECT_EQ(lyricCount(score), 7u);

    // Undo restores the original measure and its break
    score->undoRedo(true, nullptr);
    ms = measures(score);
    ASSERT_EQ(ms.size(), 3u);
    EXPECT_EQ(ms[0]->ticks(), Fraction(4, 4));
    EXPECT_TRUE(ms[0]->lineBreak());
    EXPECT_EQ(notesOf(ms[0]).size(), 4u);
    EXPECT_EQ(lyricCount(score), 7u);

    delete score;
}

// Without the option, layout breaks stay at the end of the original measure
TEST_F(Engraving_MeasureLayoutTests, splitKeepsBreakAtEnd)
{
    MasterScore* score = ScoreRW::readScore(DATA_DIR + u"hymn.mscx");
    ASSERT_TRUE(score);

    score->startCmd(TranslatableString::untranslatable("test"));
    SplitJoinMeasure::splitMeasure(score, Fraction(1, 4));
    score->endCmd();

    std::vector<Measure*> ms = measures(score);
    ASSERT_EQ(ms.size(), 4u);
    EXPECT_FALSE(ms[0]->lineBreak());
    EXPECT_TRUE(ms[1]->lineBreak());
    EXPECT_FALSE(ms[1]->irregular());

    delete score;
}

// Splitting where no note starts: the half note is divided and tied, the lyric stays on its first part
TEST_F(Engraving_MeasureLayoutTests, splitInsideNoteTies)
{
    MasterScore* score = ScoreRW::readScore(DATA_DIR + u"hymn.mscx");
    ASSERT_TRUE(score);

    score->startCmd(TranslatableString::untranslatable("test"));
    SplitJoinMeasure::splitMeasure(score, Fraction(1, 1) + Fraction(3, 4));
    score->endCmd();
    EXPECT_EQ(MScore::_error, MsError::MS_NO_ERROR);

    std::vector<Measure*> ms = measures(score);
    ASSERT_EQ(ms.size(), 4u);
    EXPECT_EQ(ms[1]->ticks(), Fraction(3, 4));
    EXPECT_EQ(ms[2]->ticks(), Fraction(1, 4));

    std::vector<NoteInfo> a = notesOf(ms[1]);
    std::vector<NoteInfo> b = notesOf(ms[2]);
    ASSERT_EQ(a.size(), 2u);
    ASSERT_EQ(b.size(), 1u);
    EXPECT_EQ(a[0].ticks, Fraction(1, 2));
    EXPECT_EQ(a[0].lyric, u"Praise");
    EXPECT_EQ(a[1].pitch, 69);
    EXPECT_EQ(a[1].ticks, Fraction(1, 4));
    EXPECT_EQ(a[1].lyric, u"him");
    EXPECT_TRUE(a[1].tiedForward);
    EXPECT_EQ(b[0].pitch, 69);
    EXPECT_TRUE(b[0].tiedBack);
    EXPECT_TRUE(b[0].lyric.isEmpty());
    EXPECT_EQ(lyricCount(score), 7u);

    delete score;
}

TEST_F(Engraving_MeasureLayoutTests, splitMultipleMeasuresFromEnd)
{
    MasterScore* score = ScoreRW::readScore(DATA_DIR + u"hymn.mscx");
    ASSERT_TRUE(score);

    score->startCmd(TranslatableString::untranslatable("test"));
    int count = SplitJoinMeasure::splitMeasures(score, Fraction(0, 1), score->endTick(), Fraction(1, 4), true);
    score->endCmd();

    EXPECT_EQ(count, 3);
    std::vector<Measure*> ms = measures(score);
    ASSERT_EQ(ms.size(), 6u);
    for (size_t i = 0; i < ms.size(); ++i) {
        EXPECT_EQ(ms[i]->ticks(), i % 2 == 0 ? Fraction(3, 4) : Fraction(1, 4));
    }
    EXPECT_EQ(score->endTick(), Fraction(3, 1));
    EXPECT_EQ(lyricCount(score), 7u);

    delete score;
}

TEST_F(Engraving_MeasureLayoutTests, splitRejectsTooLongOffset)
{
    MasterScore* score = ScoreRW::readScore(DATA_DIR + u"hymn.mscx");
    ASSERT_TRUE(score);

    score->startCmd(TranslatableString::untranslatable("test"));
    int count = SplitJoinMeasure::splitMeasures(score, Fraction(0, 1), Fraction(1, 1), Fraction(4, 4), false);
    score->endCmd();

    EXPECT_EQ(count, 0);
    EXPECT_EQ(MScore::_error, MsError::CANNOT_SPLIT_MEASURE_TOO_SHORT);
    EXPECT_EQ(measures(score).size(), 3u);
    MScore::setError(MsError::MS_NO_ERROR);

    delete score;
}

TEST_F(Engraving_MeasureLayoutTests, layoutMimeRoundTrip)
{
    MeasureLayoutClipboard::Layout layout(2);
    layout[0].ticks = Fraction(3, 4);
    layout[0].lineBreak = true;
    layout[0].userStretch = 1.5;
    layout[1].ticks = Fraction(1, 4);
    layout[1].irregular = true;
    layout[1].pageBreak = true;

    MeasureLayoutClipboard::Layout back = MeasureLayoutClipboard::fromMimeData(MeasureLayoutClipboard::toMimeData(layout));
    ASSERT_EQ(back.size(), 2u);
    EXPECT_EQ(back[0].ticks, Fraction(3, 4));
    EXPECT_TRUE(back[0].lineBreak);
    EXPECT_DOUBLE_EQ(back[0].userStretch, 1.5);
    EXPECT_FALSE(back[0].irregular);
    EXPECT_EQ(back[1].ticks, Fraction(1, 4));
    EXPECT_TRUE(back[1].irregular);
    EXPECT_TRUE(back[1].pageBreak);
    EXPECT_FALSE(back[1].lineBreak);
}

// Copy a 3/4 + 1/4 pair of measures (with a system break) onto a regular 4/4
// measure: the destination is reshaped and extended to match, breaks included.
TEST_F(Engraving_MeasureLayoutTests, pasteWithMeasureLayout)
{
    MasterScore* score = ScoreRW::readScore(DATA_DIR + u"hymn.mscx");
    ASSERT_TRUE(score);

    SplitJoinMeasure::SplitOptions options;
    options.lineBreakBetween = true;
    options.excludeSecondFromCount = true;
    score->startCmd(TranslatableString::untranslatable("test"));
    SplitJoinMeasure::splitMeasure(score, Fraction(3, 4), options);
    score->endCmd();

    std::vector<Measure*> ms = measures(score);
    ASSERT_EQ(ms.size(), 4u);

    // Copy the first two (split) measures
    score->select(ms[0], SelectType::RANGE, 0);
    score->select(ms[1], SelectType::RANGE, 0);
    MeasureLayoutClipboard::Layout layout = MeasureLayoutClipboard::read(score->selection());
    ASSERT_EQ(layout.size(), 2u);
    EXPECT_EQ(layout[0].ticks, Fraction(3, 4));
    EXPECT_TRUE(layout[0].lineBreak);
    EXPECT_TRUE(layout[1].irregular);
    muse::ByteArray staffData = score->selection().mimeData();

    // Paste at the last measure (whole note), which needs reshaping plus one extra measure
    score->deselectAll();
    score->select(ms[3], SelectType::RANGE, 0);
    score->startCmd(TranslatableString::untranslatable("test"));
    bool ok = MeasureLayoutClipboard::paste(score, staffData, layout);
    score->endCmd();
    ASSERT_TRUE(ok);

    ms = measures(score);
    ASSERT_EQ(ms.size(), 5u);
    EXPECT_EQ(ms[3]->ticks(), Fraction(3, 4));
    EXPECT_EQ(ms[4]->ticks(), Fraction(1, 4));
    EXPECT_TRUE(ms[3]->lineBreak());
    EXPECT_TRUE(ms[4]->irregular());

    std::vector<NoteInfo> a = notesOf(ms[3]);
    std::vector<NoteInfo> b = notesOf(ms[4]);
    ASSERT_EQ(a.size(), 3u);
    ASSERT_EQ(b.size(), 1u);
    EXPECT_EQ(a[0].pitch, 60);
    EXPECT_EQ(a[0].lyric, u"Hal");
    EXPECT_EQ(b[0].pitch, 65);
    EXPECT_EQ(b[0].lyric, u"jah");

    // Source untouched
    EXPECT_EQ(notesOf(ms[0]).size(), 3u);
    EXPECT_TRUE(ms[0]->lineBreak());

    delete score;
}

TEST_F(Engraving_MeasureLayoutTests, layoutRequiresWholeMeasures)
{
    MasterScore* score = ScoreRW::readScore(DATA_DIR + u"hymn.mscx");
    ASSERT_TRUE(score);

    Measure* m = score->firstMeasure();
    Segment* s1 = m->first(SegmentType::ChordRest)->next(SegmentType::ChordRest);
    score->selection().setRange(s1, m->last(), 0, 1);
    EXPECT_TRUE(MeasureLayoutClipboard::read(score->selection()).empty());

    delete score;
}

// With the style option on, a short measure ending a system gets a blank end barline;
// full measures and short measures in the middle of a system keep a normal barline.
TEST_F(Engraving_MeasureLayoutTests, openBarlineAfterPartialMeasureAtSystemEnd)
{
    MasterScore* score = ScoreRW::readScore(DATA_DIR + u"hymn.mscx");
    ASSERT_TRUE(score);

    // 3/4 | 1/4 (system break between) | 4/4 | 4/4
    SplitJoinMeasure::SplitOptions options;
    options.lineBreakBetween = true;
    score->startCmd(TranslatableString::untranslatable("test"));
    SplitJoinMeasure::splitMeasure(score, Fraction(3, 4), options);
    score->endCmd();

    auto barlineType = [](Measure* m) {
        const BarLine* bl = m->endBarLine();
        return bl ? bl->barLineType() : BarLineType::NORMAL;
    };

    std::vector<Measure*> ms = measures(score);
    ASSERT_EQ(ms.size(), 4u);
    EXPECT_EQ(barlineType(ms[0]), BarLineType::NORMAL);   // option off by default

    score->startCmd(TranslatableString::untranslatable("test"));
    score->undoChangeStyleVal(Sid::openBarlineAfterPartialMeasureAtSystemEnd, true);
    score->endCmd();

    ms = measures(score);
    EXPECT_EQ(barlineType(ms[0]), BarLineType::BLANK);    // 3/4 measure ending a system: blank
    EXPECT_EQ(barlineType(ms[1]), BarLineType::NORMAL);   // 1/4 pickup mid-system: normal barline
    EXPECT_EQ(barlineType(ms[2]), BarLineType::NORMAL);   // full measure

    // Remove the system break: the short measure is no longer at the end of a system
    score->startCmd(TranslatableString::untranslatable("test"));
    ms[0]->undoSetBreak(false, LayoutBreakType::LINE);
    score->endCmd();
    EXPECT_EQ(barlineType(measures(score)[0]), BarLineType::NORMAL);

    delete score;
}

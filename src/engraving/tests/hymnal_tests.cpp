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

#include <gtest/gtest.h>

#include "engraving/dom/beam.h"
#include "engraving/dom/chord.h"
#include "engraving/dom/stem.h"
#include "engraving/engravingproject.h"
#include "engraving/compat/mscxcompat.h"
#include "engraving/dom/factory.h"
#include "engraving/dom/lyrics.h"
#include "engraving/dom/masterscore.h"
#include "engraving/dom/measure.h"
#include "engraving/dom/note.h"
#include "engraving/dom/notedot.h"
#include "engraving/dom/rest.h"
#include "engraving/dom/segment.h"
#include "engraving/dom/system.h"
#include "engraving/dom/stafftext.h"
#include "engraving/editing/hymnaltools.h"
#include "engraving/editing/splitjoinmeasure.h"
#include "engraving/dom/barline.h"
#include "engraving/dom/box.h"
#include "engraving/dom/text.h"

#include "utils/scorerw.h"

using namespace mu::engraving;

static const String HYMNAL_DATA_DIR("hymnal_data/");

// hymnal.mscx, 4/4, one staff:
//   m1 voice 1: quarter G4 | quarter chord C4+D4 | half G5
//   m2 voice 1: half rest | half G4;  voice 2: half rest | half E4

class Engraving_HymnalTests : public ::testing::Test
{
protected:
    static Segment* crSegment(Score* score, int ticks)
    {
        return score->tick2segment(Fraction::fromTicks(ticks), true, SegmentType::ChordRest);
    }

    static bool hasVisibleRestInMeasure(const Measure* m, track_idx_t track)
    {
        for (const Segment* s = m->first(SegmentType::ChordRest); s; s = s->next(SegmentType::ChordRest)) {
            const EngravingItem* e = s->element(track);
            if (e && e->isRest() && !toRest(e)->isGap()) {
                return true;
            }
        }
        return false;
    }
};

TEST_F(Engraving_HymnalTests, doubleStemSingleNote)
{
    MasterScore* score = ScoreRW::readScore(HYMNAL_DATA_DIR + u"hymnal.mscx");
    ASSERT_TRUE(score);

    Chord* chord = toChord(crSegment(score, 0)->element(0));
    score->select(chord->notes().front(), SelectType::SINGLE, 0);

    score->startCmd(TranslatableString::untranslatable("Double stem"));
    score->cmdDoubleStem();
    score->endCmd();

    Segment* s = crSegment(score, 0);
    ASSERT_TRUE(s->element(0) && s->element(0)->isChord());
    ASSERT_TRUE(s->element(1) && s->element(1)->isChord());
    EXPECT_EQ(toChord(s->element(0))->notes().size(), 1);
    EXPECT_EQ(toChord(s->element(1))->notes().size(), 1);
    EXPECT_EQ(toChord(s->element(1))->notes().front()->pitch(), 67);
    EXPECT_TRUE(toChord(s->element(0))->up());
    EXPECT_FALSE(toChord(s->element(1))->up());
    // one head shown, on the down stem (voice 2); voice 1 keeps its stem; heads shared (no offset)
    EXPECT_FALSE(toChord(s->element(0))->notes().front()->visible());
    EXPECT_TRUE(toChord(s->element(1))->notes().front()->visible());
    ASSERT_TRUE(toChord(s->element(0))->stem());
    EXPECT_TRUE(toChord(s->element(0))->stem()->visible());
    EXPECT_DOUBLE_EQ(toChord(s->element(1))->notes().front()->pageX(), toChord(s->element(0))->notes().front()->pageX());
    // voice 2 was empty: no rests may have been left behind
    EXPECT_FALSE(hasVisibleRestInMeasure(score->firstMeasure(), 1));

    // undo restores the original
    score->undoRedo(true, nullptr);
    s = crSegment(score, 0);
    EXPECT_FALSE(s->element(1));
    EXPECT_EQ(toChord(s->element(0))->notes().size(), 1);
    EXPECT_TRUE(toChord(s->element(0))->notes().front()->visible());

    delete score;
}

TEST_F(Engraving_HymnalTests, doubleStemSecond)
{
    MasterScore* score = ScoreRW::readScore(HYMNAL_DATA_DIR + u"hymnal.mscx");
    ASSERT_TRUE(score);

    Chord* chord = toChord(crSegment(score, 480)->element(0));
    ASSERT_EQ(chord->notes().size(), 2);
    score->select(chord->notes().back(), SelectType::SINGLE, 0);

    score->startCmd(TranslatableString::untranslatable("Double stem"));
    score->cmdDoubleStem();
    score->endCmd();

    Segment* s = crSegment(score, 480);
    ASSERT_TRUE(s->element(0) && s->element(0)->isChord());
    ASSERT_TRUE(s->element(1) && s->element(1)->isChord());
    Chord* upper = toChord(s->element(0));
    Chord* lower = toChord(s->element(1));
    ASSERT_EQ(upper->notes().size(), 1);
    ASSERT_EQ(lower->notes().size(), 1);
    EXPECT_EQ(upper->notes().front()->pitch(), 62);
    EXPECT_EQ(lower->notes().front()->pitch(), 60);
    // a second is two different notes: both heads stay visible
    EXPECT_TRUE(upper->notes().front()->visible());
    EXPECT_TRUE(lower->notes().front()->visible());
    EXPECT_TRUE(upper->up());
    EXPECT_FALSE(lower->up());
    EXPECT_FALSE(hasVisibleRestInMeasure(score->firstMeasure(), 1));

    delete score;
}

TEST_F(Engraving_HymnalTests, stemDirectionByVoice)
{
    MasterScore* score = ScoreRW::readScore(HYMNAL_DATA_DIR + u"hymnal.mscx");
    ASSERT_TRUE(score);

    // high G5 in a single voice normally points down
    EXPECT_FALSE(toChord(crSegment(score, 960)->element(0))->up());

    score->style().set(Sid::stemDirectionByVoice, true);
    score->doLayout();
    EXPECT_TRUE(toChord(crSegment(score, 960)->element(0))->up());

    delete score;
}

TEST_F(Engraving_HymnalTests, implodeIdenticalRests)
{
    MasterScore* score = ScoreRW::readScore(HYMNAL_DATA_DIR + u"hymnal.mscx");
    ASSERT_TRUE(score);

    Measure* m2 = score->firstMeasure()->nextMeasure();
    score->selection().setRange(m2->first(SegmentType::ChordRest), nullptr, 0, 1);
    score->selection().updateSelectedElements();

    score->startCmd(TranslatableString::untranslatable("Implode identical rests"));
    score->cmdImplodeIdenticalRests();
    score->endCmd();

    Segment* s = m2->first(SegmentType::ChordRest);
    ASSERT_TRUE(s->element(0) && s->element(0)->isRest());
    EXPECT_FALSE(toRest(s->element(0))->isGap());
    EngravingItem* v2 = s->element(1);
    EXPECT_TRUE(!v2 || (v2->isRest() && toRest(v2)->isGap()));
    // the voice 2 note is untouched
    Segment* s2 = crSegment(score, 1920 + 960);
    ASSERT_TRUE(s2->element(1) && s2->element(1)->isChord());

    delete score;
}

static const String EMPTY_SCORE(u"durationtype_data/empty.mscx");

static void startNoteInput(MasterScore* score, DurationType d)
{
    score->inputState().setTrack(0);
    score->inputState().setSegment(score->tick2segment(Fraction(0, 1), false, SegmentType::ChordRest));
    score->inputState().setDuration(d);
    score->inputState().setNoteEntryMode(true);
}

TEST_F(Engraving_HymnalTests, breakBeamsInNoteInput)
{
    MasterScore* score = ScoreRW::readScore(EMPTY_SCORE);
    ASSERT_TRUE(score);
    startNoteInput(score, DurationType::V_EIGHTH);

    score->startCmd(TranslatableString::untranslatable("Enter notes"));
    score->inputState().setBeamMode(BeamMode::NONE);
    score->cmdAddPitch(60, false, false);
    score->cmdAddPitch(62, false, false);
    score->inputState().setBeamMode(BeamMode::AUTO);
    score->cmdAddPitch(64, false, false);
    score->cmdAddPitch(65, false, false);
    score->endCmd();

    Measure* m = score->firstMeasure();
    Chord* c1 = m->findChord(Fraction(0, 8), 0);
    Chord* c2 = m->findChord(Fraction(1, 8), 0);
    Chord* c3 = m->findChord(Fraction(2, 8), 0);
    Chord* c4 = m->findChord(Fraction(3, 8), 0);
    ASSERT_TRUE(c1 && c2 && c3 && c4);
    EXPECT_EQ(c1->beamMode(), BeamMode::NONE);
    EXPECT_EQ(c2->beamMode(), BeamMode::NONE);
    EXPECT_EQ(c3->beamMode(), BeamMode::AUTO);
    EXPECT_EQ(c4->beamMode(), BeamMode::AUTO);
    EXPECT_FALSE(c1->beam());
    EXPECT_FALSE(c2->beam());
    ASSERT_TRUE(c3->beam());
    EXPECT_EQ(c3->beam(), c4->beam());

    delete score;
}

TEST_F(Engraving_HymnalTests, onlyManualSystemBreaks)
{
    MasterScore* score = ScoreRW::readScore(EMPTY_SCORE);
    ASSERT_TRUE(score);

    // the test score has manual line breaks: remove them so only automatic breaks remain
    score->startCmd(TranslatableString::untranslatable("Remove breaks"));
    for (MeasureBase* mb = score->first(); mb; mb = mb->next()) {
        std::vector<EngravingItem*> breaks;
        for (EngravingItem* e : mb->el()) {
            if (e->isLayoutBreak()) {
                breaks.push_back(e);
            }
        }
        for (EngravingItem* e : breaks) {
            score->undoRemoveElement(e);
        }
    }
    score->endCmd();

    // the title frame gets a system of its own: count only systems holding measures
    auto musicSystems = [score]() {
        size_t n = 0;
        for (const System* sys : score->systems()) {
            if (sys->firstMeasure()) {
                ++n;
            }
        }
        return n;
    };

    score->doLayout();
    EXPECT_GT(musicSystems(), 1);

    score->style().set(Sid::onlyManualSystemBreaks, true);
    score->doLayout();
    EXPECT_EQ(musicSystems(), 1);

    delete score;
}

TEST_F(Engraving_HymnalTests, lyricsJustifyWords)
{
    MasterScore* score = ScoreRW::readScore(EMPTY_SCORE);
    ASSERT_TRUE(score);
    startNoteInput(score, DurationType::V_QUARTER);

    // a long word between short ones leaves uneven gaps
    const std::vector<String> texts = { u"I", u"am", u"wonderfully", u"so", u"a", u"b", u"c", u"d" };
    score->startCmd(TranslatableString::untranslatable("Enter notes"));
    for (size_t i = 0; i < texts.size(); ++i) {
        score->cmdAddPitch(67, false, false);
    }
    std::vector<Chord*> chords;
    for (size_t i = 0; i < texts.size(); ++i) {
        Chord* c = score->firstMeasure()->findChord(Fraction(int(i % 4), 4), 0);
        if (i >= 4) {
            c = score->firstMeasure()->nextMeasure()->findChord(score->firstMeasure()->nextMeasure()->tick() + Fraction(int(i % 4), 4), 0);
        }
        ASSERT_TRUE(c);
        Lyrics* l = Factory::createLyrics(c);
        l->setTrack(c->track());
        l->setParent(c);
        l->setPlainText(texts[i]);
        score->undoAddElement(l);
        chords.push_back(c);
    }
    score->endCmd();
    score->doLayout();

    auto lyricOf = [](Chord* c) { return c->lyrics().front(); };
    auto gaps = [&]() {
        std::vector<double> g;
        for (size_t i = 0; i + 1 < chords.size(); ++i) {
            Lyrics* a = lyricOf(chords[i]);
            Lyrics* b = lyricOf(chords[i + 1]);
            if (chords[i]->measure()->system() != chords[i + 1]->measure()->system()) {
                continue;
            }
            g.push_back((b->pageX() + b->ldata()->bbox().left()) - (a->pageX() + a->ldata()->bbox().right()));
        }
        return g;
    };

    const std::vector<double> before = gaps();

    score->style().set(Sid::lyricsJustifyWords, true);
    score->doLayout();
    const std::vector<double> after = gaps();

    // the long word doesn't affect the spacing of the notes: quarter notes in a measure are evenly spaced
    for (size_t m = 0; m < 2; ++m) {
        const double d1 = chords[4 * m + 1]->pageX() - chords[4 * m]->pageX();
        const double d2 = chords[4 * m + 2]->pageX() - chords[4 * m + 1]->pageX();
        const double d3 = chords[4 * m + 3]->pageX() - chords[4 * m + 2]->pageX();
        EXPECT_NEAR(d1, d2, 0.01);
        EXPECT_NEAR(d2, d3, 0.01);
    }
    // every gap is at least the min word gap, and something moved
    ASSERT_EQ(before.size(), after.size());
    ASSERT_FALSE(before.empty());
    const double minGap = score->style().styleMM(Sid::lyricsJustifyMinWordGap);
    for (double g : after) {
        EXPECT_GE(g, minGap - 0.01);
    }
    bool anyMoved = false;
    for (Chord* c : chords) {
        anyMoved |= std::abs(lyricOf(c)->justifyShift()) > 0.001;
    }
    EXPECT_TRUE(anyMoved);
    // gaps are more even than before
    auto spread = [](const std::vector<double>& g) {
        return *std::max_element(g.begin(), g.end()) - *std::min_element(g.begin(), g.end());
    };
    EXPECT_LT(spread(after), spread(before));
    // relayout is stable (shifts don't accumulate)
    std::vector<double> shifts;
    for (Chord* c : chords) {
        shifts.push_back(lyricOf(c)->pageX());
    }
    score->doLayout();
    for (size_t i = 0; i < chords.size(); ++i) {
        EXPECT_NEAR(lyricOf(chords[i])->pageX(), shifts[i], 0.001);
    }

    delete score;
}

// crowded words at the start of a system start further left, but not left of the clefs
TEST_F(Engraving_HymnalTests, lyricsJustifyWordsLeftOverhang)
{
    MasterScore* score = ScoreRW::readScore(EMPTY_SCORE);
    ASSERT_TRUE(score);
    startNoteInput(score, DurationType::V_QUARTER);

    score->startCmd(TranslatableString::untranslatable("Enter notes"));
    const std::vector<String> texts = { u"strengthened", u"throughout", u"straightened", u"thoughts" };
    for (size_t i = 0; i < texts.size(); ++i) {
        score->cmdAddPitch(67, false, false);
    }
    std::vector<Lyrics*> lyrics;
    for (size_t i = 0; i < texts.size(); ++i) {
        Chord* c = score->firstMeasure()->findChord(Fraction(int(i), 4), 0);
        ASSERT_TRUE(c);
        Lyrics* l = Factory::createLyrics(c);
        l->setTrack(c->track());
        l->setParent(c);
        l->setPlainText(texts[i]);
        score->undoAddElement(l);
        lyrics.push_back(l);
    }
    score->endCmd();
    score->style().set(Sid::lyricsJustifyWords, true);
    score->style().set(Sid::spacingDensity, 3.0);
    score->doLayout();

    auto left = [](const Lyrics* l) { return l->pageX() + l->ldata()->bbox().left(); };
    const System* system = score->firstMeasure()->system();
    const double limit = system->pageX() + system->leftMargin() + score->style().styleMM(Sid::clefLeftMargin);
    EXPECT_GE(left(lyrics[0]), limit - 0.01);
    EXPECT_LT(lyrics[0]->justifyShift(), -0.01);

    const double minGap = score->style().styleMM(Sid::lyricsJustifyMinWordGap);
    for (size_t i = 0; i + 1 < lyrics.size(); ++i) {
        EXPECT_GE(left(lyrics[i + 1]) - (lyrics[i]->pageX() + lyrics[i]->ldata()->bbox().right()), minGap - 0.1);
    }

    // not needed: the first word stays centered on its note
    for (Lyrics* l : lyrics) {
        l->setPlainText(u"a");
    }
    score->doLayout();
    EXPECT_NEAR(lyrics[0]->justifyShift(), 0.0, 0.01);

    delete score;
}

// the margin to barlines is a minimum: it doesn't affect notes that are further away
TEST_F(Engraving_HymnalTests, barlineMargin)
{
    MasterScore* score = ScoreRW::readScore(EMPTY_SCORE);
    ASSERT_TRUE(score);
    startNoteInput(score, DurationType::V_QUARTER);
    score->startCmd(TranslatableString::untranslatable("Enter notes"));
    for (int i = 0; i < 8; ++i) {
        score->cmdAddPitch(67, false, false);
    }
    score->endCmd();
    score->doLayout();

    Measure* m1 = score->firstMeasure();
    Measure* m2 = m1->nextMeasure();
    auto before = [&]() {
        const Chord* c = m1->findChord(Fraction(3, 4), 0);
        return m1->endBarLine()->pageX() - (c->upNote()->pageX() + c->upNote()->ldata()->bbox().right());
    };
    auto after = [&]() {
        const BarLine* bl = m1->endBarLine();
        const Note* n = m2->findChord(m2->tick(), 0)->upNote();
        return n->pageX() + n->ldata()->bbox().left() - (bl->pageX() + bl->ldata()->bbox().right());
    };
    const double b0 = before();
    const double a0 = after();

    // smaller than the spacing anyway: no effect
    score->style().set(Sid::barlineMargin, Spatium(0.5));
    score->doLayout();
    EXPECT_NEAR(before(), b0, 0.001);
    EXPECT_NEAR(after(), a0, 0.001);

    // larger: enforced on both sides
    score->style().set(Sid::barlineMargin, Spatium(8.0));
    score->doLayout();
    const double margin = score->style().styleMM(Sid::barlineMargin);
    EXPECT_GE(before(), margin - 0.01);
    EXPECT_GE(after(), margin - 0.01);

    delete score;
}

TEST_F(Engraving_HymnalTests, stemDirectionByVoiceBassClef)
{
    MasterScore* score = ScoreRW::readScore(HYMNAL_DATA_DIR + u"hymnal.mscx");
    ASSERT_TRUE(score);

    // turn the staff into a bass-clef ("bottom") staff
    score->startCmd(TranslatableString::untranslatable("Clef"));
    score->undoChangeClef(score->staff(0), score->firstMeasure()->first(SegmentType::ChordRest)->element(0), ClefType::F);
    score->endCmd();

    score->style().set(Sid::stemDirectionByVoice, true);
    score->doLayout();

    // m1: voice 1 alone -> stems down, even for a low note (C4/D4 on a bass staff are high)
    EXPECT_FALSE(toChord(crSegment(score, 0)->element(0))->up());
    EXPECT_FALSE(toChord(crSegment(score, 960)->element(0))->up());
    // m2: voices 1 and 2 present -> voice 1 up, voice 2 down
    Segment* s = crSegment(score, 1920 + 960);
    EXPECT_TRUE(toChord(s->element(0))->up());
    EXPECT_FALSE(toChord(s->element(1))->up());

    delete score;
}

TEST_F(Engraving_HymnalTests, doubleStemKeepsNoteInputVoice)
{
    MasterScore* score = ScoreRW::readScore(EMPTY_SCORE);
    ASSERT_TRUE(score);
    startNoteInput(score, DurationType::V_QUARTER);

    score->startCmd(TranslatableString::untranslatable("Enter note"));
    score->cmdAddPitch(67, false, false);
    score->endCmd();
    ASSERT_EQ(score->inputState().tick(), Fraction(1, 4));

    score->startCmd(TranslatableString::untranslatable("Double stem"));
    score->cmdDoubleStem();
    score->endCmd();

    EXPECT_EQ(score->inputState().voice(), 0);
    EXPECT_EQ(score->inputState().tick(), Fraction(1, 4));
    Segment* s = crSegment(score, 0);
    ASSERT_TRUE(s->element(1) && s->element(1)->isChord());

    delete score;
}

// two measures of quarter notes (G4); measure 1 has verses 1 and 2, measure 2 is the chorus
static MasterScore* makeVerseChorusScore(std::vector<Chord*>& chords)
{
    MasterScore* score = ScoreRW::readScore(EMPTY_SCORE);
    if (!score) {
        return nullptr;
    }
    // keep the score short: two measures
    score->startCmd(TranslatableString::untranslatable("Trim"));
    score->deleteMeasures(score->firstMeasure()->nextMeasure()->nextMeasure(), score->lastMeasure());
    score->endCmd();

    startNoteInput(score, DurationType::V_QUARTER);
    score->startCmd(TranslatableString::untranslatable("Enter notes"));
    for (int i = 0; i < 8; ++i) {
        score->cmdAddPitch(67, false, false);
    }
    score->endCmd();

    score->startCmd(TranslatableString::untranslatable("Lyrics"));
    for (int i = 0; i < 8; ++i) {
        Chord* c = toChord(score->tick2segment(Fraction(i, 4), true, SegmentType::ChordRest)->element(0));
        chords.push_back(c);
        const int verses = i < 4 ? 2 : 1;
        for (int v = 0; v < verses; ++v) {
            Lyrics* l = Factory::createLyrics(c);
            l->setTrack(c->track());
            l->setParent(c);
            l->setVerse(v);
            l->setPlainText(i < 4 ? String(u"v%1s%2").arg(v + 1).arg(i) : String(u"ch%1").arg(i));
            score->undoAddElement(l);
        }
    }
    score->endCmd();
    return score;
}

TEST_F(Engraving_HymnalTests, chorusTag)
{
    std::vector<Chord*> chords;
    MasterScore* score = makeVerseChorusScore(chords);
    ASSERT_TRUE(score);

    EXPECT_EQ(hymnal::chorusTick(score), Fraction(-1, 1));
    // without a tag, every lyric line counts as a verse
    EXPECT_EQ(hymnal::detectVerseCount(score), 2);

    score->startCmd(TranslatableString::untranslatable("Tag"));
    hymnal::setChorusTag(score, chords[5]);
    score->endCmd();
    EXPECT_EQ(hymnal::chorusTick(score), Fraction(5, 4));

    // setting it again moves it (only one tag)
    score->startCmd(TranslatableString::untranslatable("Tag"));
    hymnal::setChorusTag(score, chords[4]);
    score->endCmd();
    EXPECT_EQ(hymnal::chorusTick(score), Fraction(4, 4));
    StaffText* tag = hymnal::findChorusTag(score);
    ASSERT_TRUE(tag);
    EXPECT_FALSE(tag->visible());

    // survives save and reload
    ASSERT_TRUE(ScoreRW::saveScore(score, u"hymnal-chorustag.mscx"));
    MasterScore* reread = ScoreRW::readScore(u"hymnal-chorustag.mscx", true);
    ASSERT_TRUE(reread);
    EXPECT_EQ(hymnal::chorusTick(reread), Fraction(4, 4));
    delete reread;

    delete score;
}

TEST_F(Engraving_HymnalTests, convertToSlides)
{
    std::vector<Chord*> chords;
    MasterScore* score = makeVerseChorusScore(chords);
    ASSERT_TRUE(score);
    score->startCmd(TranslatableString::untranslatable("Tag"));
    hymnal::setChorusTag(score, chords[4]);
    score->endCmd();
    hymnal::findChorusTag(score)->setVisible(true);   // the user made the marker visible
    score->style().set(Sid::lyricsJustifyWords, true);
    const size_t originalMeasures = score->nmeasures();
    // manual-only system breaks would put everything on one system once the breaks are removed
    score->style().set(Sid::onlyManualSystemBreaks, true);

    hymnal::SlidesOptions o;
    o.verseCount = hymnal::detectVerseCount(score);
    ASSERT_EQ(o.verseCount, 2);
    o.pageWidth = 5.0;
    o.pageHeight = 4.0;
    o.marginLeftRight = 0.25;
    MasterScore* slides = hymnal::convertToSlides(score, o);
    ASSERT_TRUE(slides);

    // the original is untouched
    EXPECT_EQ(score->nmeasures(), originalMeasures);
    EXPECT_EQ(chords[0]->lyrics().size(), 2);

    // verse part written out twice, then the chorus once: v1 | v2 | chorus
    EXPECT_EQ(slides->nmeasures(), 3);
    EXPECT_DOUBLE_EQ(slides->style().styleD(Sid::pageWidth), 5.0);
    EXPECT_DOUBLE_EQ(slides->style().styleD(Sid::pageHeight), 4.0);
    EXPECT_FALSE(slides->style().styleB(Sid::onlyManualSystemBreaks));
    EXPECT_TRUE(score->style().styleB(Sid::onlyManualSystemBreaks));

    auto lyricsAt = [slides](Fraction tick) {
        std::vector<String> texts;
        const Segment* s = slides->tick2segment(tick, true, SegmentType::ChordRest);
        if (s && s->element(0)) {
            for (const Lyrics* l : toChordRest(s->element(0))->lyrics()) {
                texts.push_back(String(u"%1:%2").arg(l->verse()).arg(l->plainText()));
            }
        }
        return texts;
    };
    const Fraction verseLen = Fraction(1, 1);   // one 4/4 measure

    // verse 1
    EXPECT_EQ(lyricsAt(Fraction(0, 1)), std::vector<String>({ u"0:v1s0" }));
    // verse 2, moved to the first line
    EXPECT_EQ(lyricsAt(verseLen), std::vector<String>({ u"0:v2s0" }));
    EXPECT_EQ(lyricsAt(verseLen + Fraction(3, 4)), std::vector<String>({ u"0:v2s3" }));
    // chorus once at the end, lyrics kept
    EXPECT_EQ(lyricsAt(verseLen * 2 + Fraction(1, 4)), std::vector<String>({ u"0:ch5" }));
    EXPECT_EQ(hymnal::chorusTick(slides), verseLen * 2);
    // the chorus marker is hidden on the slides (but still visible in the original)
    ASSERT_TRUE(hymnal::findChorusTag(slides));
    EXPECT_FALSE(hymnal::findChorusTag(slides)->visible());
    EXPECT_TRUE(hymnal::findChorusTag(score)->visible());
    EXPECT_DOUBLE_EQ(slides->style().styleS(Sid::lyricsMelismaDotDiameter).val(), 0.35);
    EXPECT_FALSE(slides->style().styleB(Sid::lyricsJustifyWords));   // off unless asked for

    // page breaks before verse 2 and before the chorus
    const Measure* m1 = slides->firstMeasure();
    ASSERT_TRUE(m1 && m1->nextMeasure() && m1->nextMeasure()->nextMeasure());
    EXPECT_TRUE(m1->pageBreak());
    EXPECT_TRUE(m1->nextMeasure()->pageBreak());
    EXPECT_FALSE(m1->nextMeasure()->nextMeasure()->pageBreak());

    // double barline at the end of each verse (there is a chorus), final at the end
    EXPECT_EQ(m1->endBarLine()->barLineType(), BarLineType::DOUBLE);
    EXPECT_EQ(m1->nextMeasure()->endBarLine()->barLineType(), BarLineType::DOUBLE);
    EXPECT_EQ(slides->lastMeasure()->endBarLine()->barLineType(), BarLineType::END);

    // slides metadata
    EXPECT_EQ(slides->metaTag(hymnal::SLIDES_FORMAT_TAG), u"1");
    EXPECT_EQ(slides->metaTag(hymnal::SLIDES_VERSES_TAG), u"2");
    EXPECT_EQ(slides->metaTag(hymnal::SLIDES_VERSE_SLIDES_TAG), u"1,1");
    EXPECT_EQ(slides->metaTag(hymnal::SLIDES_CHORUS_SLIDES_TAG), u"1");
    EXPECT_EQ(slides->metaTag(hymnal::SLIDES_PAGES_TAG), u"1-1,2-1,C-1");

    delete slides;
    delete score;
}

TEST_F(Engraving_HymnalTests, convertToSlidesSplitsMidMeasureChorus)
{
    std::vector<Chord*> chords;
    MasterScore* score = makeVerseChorusScore(chords);
    ASSERT_TRUE(score);
    // chorus starts on beat 4 of measure 1 (a pickup)
    score->startCmd(TranslatableString::untranslatable("Tag"));
    hymnal::setChorusTag(score, chords[3]);
    score->endCmd();

    hymnal::SlidesOptions o;
    o.verseCount = 1;
    MasterScore* slides = hymnal::convertToSlides(score, o);
    ASSERT_TRUE(slides);

    // measure 1 was split at the pickup, with a page break before it
    const Measure* m = slides->tick2measure(Fraction(3, 4));
    ASSERT_TRUE(m);
    EXPECT_EQ(m->tick(), Fraction(3, 4));
    ASSERT_TRUE(m->prevMeasure());
    EXPECT_TRUE(m->prevMeasure()->pageBreak());

    delete slides;
    delete score;
}


// the slides dialog saves the converted score as .mscz this way
TEST_F(Engraving_HymnalTests, convertToSlidesSavesMscz)
{
    std::vector<Chord*> chords;
    MasterScore* score = makeVerseChorusScore(chords);
    ASSERT_TRUE(score);
    score->startCmd(TranslatableString::untranslatable("Tag"));
    hymnal::setChorusTag(score, chords[4]);
    score->endCmd();
    hymnal::SlidesOptions o;
    o.verseCount = 2;
    MasterScore* slides = hymnal::convertToSlides(score, o);
    ASSERT_TRUE(slides);

    const String path = u"hymnal-slides-test.mscz";   // written to the working directory, like other test output
    ASSERT_TRUE(hymnal::saveAsMscz(slides, path));
    MasterScore* reread = ScoreRW::readScore(path, true);
    ASSERT_TRUE(reread);
    EXPECT_EQ(reread->nmeasures(), slides->nmeasures());
    EXPECT_DOUBLE_EQ(reread->style().styleD(Sid::pageWidth), o.pageWidth);
    EXPECT_EQ(reread->metaTag(hymnal::SLIDES_PAGES_TAG), u"1-1,2-1,C-1");

    // the slide list follows the layout when saving: remove the break before verse 2
    reread->startCmd(TranslatableString::untranslatable("Edit"));
    for (EngravingItem* e : reread->firstMeasure()->el()) {
        if (e->isLayoutBreak()) {
            reread->undoRemoveElement(e);
            break;
        }
    }
    reread->endCmd();
    reread->doLayout();
    ASSERT_TRUE(hymnal::saveAsMscz(reread, path));
    EXPECT_EQ(reread->metaTag(hymnal::SLIDES_PAGES_TAG), u"1-1,C-1");
    EXPECT_EQ(reread->metaTag(hymnal::SLIDES_VERSE_SLIDES_TAG), u"1,0");

    delete reread;
    delete slides;
    delete score;
}

// double-stemming tied notes, together or one at a time, gives a second tie in voice 2
TEST_F(Engraving_HymnalTests, doubleStemTiedNotes)
{
    for (bool oneAtATime : { false, true }) {
        MasterScore* score = ScoreRW::readScore(EMPTY_SCORE);
        ASSERT_TRUE(score);
        startNoteInput(score, DurationType::V_QUARTER);
        score->startCmd(TranslatableString::untranslatable("Enter notes"));
        score->cmdAddPitch(67, false, false);
        score->cmdAddPitch(67, false, false);
        score->endCmd();

        Chord* c1 = toChord(crSegment(score, 0)->element(0));
        Chord* c2 = toChord(crSegment(score, 480)->element(0));
        score->startCmd(TranslatableString::untranslatable("Tie"));
        Tie* tie = Factory::createTie(score->dummy());
        tie->setStartNote(c1->notes().front());
        tie->setEndNote(c2->notes().front());
        tie->setTick(c1->tick());
        tie->setTick2(c2->tick());
        tie->setTrack(0);
        score->undoAddElement(tie);
        score->endCmd();
        score->inputState().setNoteEntryMode(false);

        if (oneAtATime) {
            for (Chord* c : { c1, c2 }) {
                score->select(c->notes().front(), SelectType::SINGLE, 0);
                score->startCmd(TranslatableString::untranslatable("Double stem"));
                score->cmdDoubleStem();
                score->endCmd();
            }
        } else {
            score->select(c1->notes().front(), SelectType::SINGLE, 0);
            score->select(c2->notes().front(), SelectType::ADD, 0);
            score->startCmd(TranslatableString::untranslatable("Double stem"));
            score->cmdDoubleStem();
            score->endCmd();
        }

        EngravingItem* v2a = crSegment(score, 0)->element(1);
        EngravingItem* v2b = crSegment(score, 480)->element(1);
        ASSERT_TRUE(v2a && v2a->isChord() && v2b && v2b->isChord()) << "oneAtATime=" << oneAtATime;
        Note* n2a = toChord(v2a)->notes().front();
        Note* n2b = toChord(v2b)->notes().front();
        ASSERT_TRUE(n2a->tieFor()) << "oneAtATime=" << oneAtATime;
        EXPECT_EQ(n2a->tieFor()->endNote(), n2b);
        // the voice 1 tie is still there
        ASSERT_TRUE(c1->notes().front()->tieFor());
        EXPECT_EQ(c1->notes().front()->tieFor()->endNote(), c2->notes().front());

        delete score;
    }
}

// a chorus starting mid-measure must not be glued back onto the end of the last verse,
// even though the two partial measures add up to a full measure
TEST_F(Engraving_HymnalTests, convertToSlidesKeepsPartialMeasures)
{
    std::vector<Chord*> chords;
    MasterScore* score = makeVerseChorusScore(chords);
    ASSERT_TRUE(score);
    // chorus starts on beat 3 of measure 2: measure 2 is split into 2/4 + 2/4
    score->startCmd(TranslatableString::untranslatable("Tag"));
    hymnal::setChorusTag(score, chords[6]);
    score->endCmd();

    hymnal::SlidesOptions o;
    o.verseCount = 2;
    MasterScore* slides = hymnal::convertToSlides(score, o);
    ASSERT_TRUE(slides);

    // verse = 4/4 + 2/4, written twice, then the 2/4 chorus
    std::vector<Fraction> lengths;
    for (const Measure* m = slides->firstMeasure(); m; m = m->nextMeasure()) {
        lengths.push_back(m->ticks());
    }
    EXPECT_EQ(lengths, std::vector<Fraction>({ Fraction(1, 1), Fraction(1, 2), Fraction(1, 1), Fraction(1, 2), Fraction(1, 2) }));
    EXPECT_EQ(hymnal::chorusTick(slides), Fraction(3, 1));

    delete slides;
    delete score;
}

// with "even out space between words", the first lyric of each verse on a system is left-aligned
TEST_F(Engraving_HymnalTests, lyricsJustifyAlignsFirstLyricOfVerses)
{
    MasterScore* score = ScoreRW::readScore(EMPTY_SCORE);
    ASSERT_TRUE(score);
    startNoteInput(score, DurationType::V_QUARTER);
    score->startCmd(TranslatableString::untranslatable("Enter notes"));
    for (int i = 0; i < 4; ++i) {
        score->cmdAddPitch(67, false, false);
    }
    score->endCmd();

    score->startCmd(TranslatableString::untranslatable("Lyrics"));
    const std::vector<std::vector<String> > verses = { { u"1. I", u"am", u"so", u"glad" }, { u"2. Wonderful", u"is", u"the", u"day" } };
    for (int i = 0; i < 4; ++i) {
        Chord* c = toChord(score->tick2segment(Fraction(i, 4), true, SegmentType::ChordRest)->element(0));
        for (int v = 0; v < 2; ++v) {
            Lyrics* l = Factory::createLyrics(c);
            l->setTrack(c->track());
            l->setParent(c);
            l->setVerse(v);
            l->setPlainText(verses[v][i]);
            score->undoAddElement(l);
        }
    }
    score->endCmd();

    Chord* first = toChord(score->tick2segment(Fraction(0, 1), true, SegmentType::ChordRest)->element(0));
    auto left = [first](int verse) {
        const Lyrics* l = first->lyrics(verse, PlacementV::BELOW);
        return l->pageX() + l->ldata()->bbox().left();
    };

    score->doLayout();
    EXPECT_GT(std::abs(left(0) - left(1)), 1.0);   // centered: staggered

    score->style().set(Sid::lyricsJustifyWords, true);
    score->doLayout();
    EXPECT_NEAR(left(0), left(1), 0.01);

    // stable on relayout
    const double before = left(0);
    score->doLayout();
    EXPECT_NEAR(left(0), before, 0.01);

    delete score;
}

// a partial measure at the end of a system gets a blank barline (style), a normal one elsewhere
TEST_F(Engraving_HymnalTests, blankBarlineAfterPartialMeasureAtSystemEnd)
{
    MasterScore* score = ScoreRW::readScore(EMPTY_SCORE);
    ASSERT_TRUE(score);
    // 4/4: split measure 2 at beat 3, with a system break between the two parts
    score->startCmd(TranslatableString::untranslatable("Split"));
    SplitJoinMeasure::SplitOptions so;
    so.lineBreakBetween = true;
    const Fraction t = score->firstMeasure()->nextMeasure()->tick() + Fraction(1, 2);
    SplitJoinMeasure::splitMeasure(score, t, so);
    score->endCmd();

    Measure* m = score->tick2measure(t)->prevMeasure();
    ASSERT_EQ(m->ticks(), Fraction(1, 2));
    auto barlineType = [m]() {
        const BarLine* bl = m->endBarLine();
        return bl ? bl->barLineType() : BarLineType::NORMAL;
    };

    score->doLayout();
    EXPECT_EQ(barlineType(), BarLineType::NORMAL);

    score->style().set(Sid::openBarlineAfterPartialMeasureAtSystemEnd, true);
    score->doLayout();
    EXPECT_EQ(m->system()->lastMeasure(), m);
    EXPECT_EQ(barlineType(), BarLineType::BLANK);

    // not at the end of a system any more: back to normal
    score->startCmd(TranslatableString::untranslatable("Remove break"));
    for (EngravingItem* e : m->el()) {
        if (e->isLayoutBreak()) {
            score->undoRemoveElement(e);
            break;
        }
    }
    score->endCmd();
    score->doLayout();
    ASSERT_NE(m->system()->lastMeasure(), m);
    EXPECT_EQ(barlineType(), BarLineType::NORMAL);

    delete score;
}

// without a chorus every verse ends with a final barline
TEST_F(Engraving_HymnalTests, convertToSlidesFinalBarlinesWithoutChorus)
{
    std::vector<Chord*> chords;
    MasterScore* score = makeVerseChorusScore(chords);
    ASSERT_TRUE(score);
    hymnal::SlidesOptions o;
    o.verseCount = 2;
    MasterScore* slides = hymnal::convertToSlides(score, o);
    ASSERT_TRUE(slides);
    ASSERT_EQ(slides->nmeasures(), 4);
    const Measure* m2 = slides->firstMeasure()->nextMeasure();
    EXPECT_EQ(slides->firstMeasure()->endBarLine()->barLineType(), BarLineType::NORMAL);
    EXPECT_EQ(m2->endBarLine()->barLineType(), BarLineType::END);
    EXPECT_EQ(slides->lastMeasure()->endBarLine()->barLineType(), BarLineType::END);
    delete slides;
    delete score;
}

// the voice 2 copies get the beam mode of the originals: unbeamed eighths stay unbeamed, beamed ones beamed
TEST_F(Engraving_HymnalTests, doubleStemKeepsBeamMode)
{
    for (BeamMode mode : { BeamMode::NONE, BeamMode::AUTO }) {
        MasterScore* score = ScoreRW::readScore(EMPTY_SCORE);
        ASSERT_TRUE(score);
        startNoteInput(score, DurationType::V_EIGHTH);
        score->startCmd(TranslatableString::untranslatable("Enter notes"));
        score->inputState().setBeamMode(mode);
        score->cmdAddPitch(67, false, false);
        score->cmdAddPitch(67, false, false);
        score->endCmd();
        score->inputState().setNoteEntryMode(false);

        Chord* c1 = toChord(crSegment(score, 0)->element(0));
        Chord* c2 = toChord(crSegment(score, 240)->element(0));
        ASSERT_EQ(c1->beamMode(), mode);
        score->select(c1->notes().front(), SelectType::SINGLE, 0);
        score->select(c2->notes().front(), SelectType::ADD, 0);
        score->startCmd(TranslatableString::untranslatable("Double stem"));
        score->cmdDoubleStem();
        score->endCmd();

        Chord* d1 = toChord(crSegment(score, 0)->element(1));
        Chord* d2 = toChord(crSegment(score, 240)->element(1));
        ASSERT_TRUE(d1 && d2);
        EXPECT_EQ(d1->beamMode(), mode);
        EXPECT_EQ(d2->beamMode(), mode);
        if (mode == BeamMode::NONE) {
            EXPECT_FALSE(c1->beam());
            EXPECT_FALSE(d1->beam());
            EXPECT_FALSE(d2->beam());
        } else {
            ASSERT_TRUE(c1->beam());
            ASSERT_TRUE(d1->beam());
            EXPECT_EQ(d1->beam(), d2->beam());
        }
        delete score;
    }
}

// deleting a clone (the slides converter makes several) must not detach the original from its project;
// that left the project without a score and crashed the next save
TEST_F(Engraving_HymnalTests, deletingCloneKeepsProjectScore)
{
    // a score that belongs to a project, as when a file is opened in the app
    std::shared_ptr<EngravingProject> project = EngravingProject::create(nullptr);
    ASSERT_TRUE(bool(compat::loadMsczOrMscx(project, ScoreRW::rootPath() + u"/" + HYMNAL_DATA_DIR + u"hymnal.mscx")));
    MasterScore* score = project->masterScore();
    ASSERT_TRUE(score);
    score->doLayout();

    MasterScore* copy = score->clone();
    delete copy;
    EXPECT_EQ(project->masterScore(), score);

    hymnal::SlidesOptions o;
    MasterScore* slides = hymnal::convertToSlides(score, o);
    ASSERT_TRUE(slides);
    delete slides;
    EXPECT_EQ(project->masterScore(), score);
    EXPECT_TRUE(bool(project->checkCorrupted()));   // what Save runs first
}

// shape notes: the "fa" head is drawn differently for up and down stems; the double stem shows a single
// head, the down-stem one (voice 1 hidden and shared with voice 2, not offset beside it)
TEST_F(Engraving_HymnalTests, doubleStemShapeNoteFa)
{
    MasterScore* score = ScoreRW::readScore(EMPTY_SCORE);
    ASSERT_TRUE(score);
    score->staff(0)->staffType(Fraction(0, 1))->setNoteHeadScheme(NoteHeadScheme::HEAD_SHAPE_NOTE_7_AIKIN);
    startNoteInput(score, DurationType::V_QUARTER);
    score->startCmd(TranslatableString::untranslatable("Enter note"));
    score->cmdAddPitch(65, false, false);   // F4: "fa" in C major
    score->endCmd();
    score->inputState().setNoteEntryMode(false);

    Chord* c = toChord(crSegment(score, 0)->element(0));
    score->select(c->notes().front(), SelectType::SINGLE, 0);
    score->startCmd(TranslatableString::untranslatable("Double stem"));
    score->cmdDoubleStem();
    score->endCmd();

    Note* n1 = toChord(crSegment(score, 0)->element(0))->notes().front();
    Note* n2 = toChord(crSegment(score, 0)->element(1))->notes().front();
    EXPECT_FALSE(n1->visible());
    EXPECT_TRUE(n2->visible());
    EXPECT_FALSE(n2->chord()->up());
    EXPECT_DOUBLE_EQ(n1->pageX(), n2->pageX());   // but in the same place: one visible head
    delete score;
}

// a dotted note keeps one visible dot after double stem, whether the note is on a line or in a space
TEST_F(Engraving_HymnalTests, doubleStemDottedNoteKeepsDot)
{
    for (int pitch : { 64, 65 }) {   // E4 and F4: one on a line, one in a space
        MasterScore* score = ScoreRW::readScore(EMPTY_SCORE);
        ASSERT_TRUE(score);
        startNoteInput(score, DurationType::V_QUARTER);
        score->inputState().setDots(1);
        score->startCmd(TranslatableString::untranslatable("Enter note"));
        score->cmdAddPitch(pitch, false, false);
        score->endCmd();
        score->inputState().setNoteEntryMode(false);

        Chord* c = toChord(crSegment(score, 0)->element(0));
        ASSERT_EQ(c->dots(), 1);
        score->select(c->notes().front(), SelectType::SINGLE, 0);
        score->startCmd(TranslatableString::untranslatable("Double stem"));
        score->cmdDoubleStem();
        score->endCmd();

        int shownDots = 0;
        for (track_idx_t t : { 0, 1 }) {
            const Note* n = toChord(crSegment(score, 0)->element(t))->notes().front();
            for (const NoteDot* dot : n->dots()) {
                if (n->visible() && dot->visible() && !n->dotsHidden()) {
                    ++shownDots;
                }
            }
        }
        EXPECT_EQ(shownDots, 1) << "pitch " << pitch;
        delete score;
    }
}

// "Fill title frame from project properties" creates/updates the title, composer and lyricist texts
TEST_F(Engraving_HymnalTests, fillTitleFrameFromProperties)
{
    MasterScore* score = ScoreRW::readScore(EMPTY_SCORE);
    ASSERT_TRUE(score);

    auto texts = [score]() {
        std::map<TextStyleType, std::vector<String> > result;
        for (MeasureBase* mb = score->first(); mb && !mb->isMeasure(); mb = mb->next()) {
            for (EngravingItem* e : mb->el()) {
                if (e->isText()) {
                    result[toTextBase(e)->textStyleType()].push_back(toTextBase(e)->plainText());
                }
            }
        }
        return result;
    };
    auto fill = [score]() {
        score->startCmd(TranslatableString::untranslatable("Fill"));
        const bool changed = hymnal::fillTitleFrameFromProperties(score);
        score->endCmd();
        return changed;
    };

    // nothing set: nothing happens
    score->setMetaTag(u"workTitle", u"");
    score->setMetaTag(u"composer", u"");
    score->setMetaTag(u"lyricist", u"");
    score->setMetaTag(u"subtitle", u"");
    EXPECT_FALSE(fill());

    score->setMetaTag(u"workTitle", u"Day is Dying in the West");
    score->setMetaTag(u"composer", u"William F. Sherwin");
    score->setMetaTag(u"lyricist", u"Mary A. Lathbury");
    EXPECT_TRUE(fill());
    ASSERT_TRUE(score->first()->isVBox());
    auto t = texts();
    EXPECT_EQ(t[TextStyleType::TITLE], std::vector<String>({ u"Day is Dying in the West" }));
    EXPECT_EQ(t[TextStyleType::COMPOSER], std::vector<String>({ u"William F. Sherwin" }));
    EXPECT_EQ(t[TextStyleType::LYRICIST], std::vector<String>({ u"Mary A. Lathbury" }));
    EXPECT_TRUE(t[TextStyleType::SUBTITLE].empty());

    // changed properties update the existing texts instead of adding new ones
    score->setMetaTag(u"composer", u"W. F. Sherwin");
    EXPECT_TRUE(fill());
    t = texts();
    EXPECT_EQ(t[TextStyleType::COMPOSER], std::vector<String>({ u"W. F. Sherwin" }));
    EXPECT_EQ(t[TextStyleType::TITLE].size(), 1u);
    EXPECT_FALSE(fill());   // already up to date

    // undo
    score->undoRedo(true, nullptr);
    EXPECT_EQ(texts()[TextStyleType::COMPOSER], std::vector<String>({ u"William F. Sherwin" }));

    delete score;
}

// lyric lines grouped per verse get a brace with the verse number where they split,
// and a closing brace where they join again
TEST_F(Engraving_HymnalTests, lyricsVerseBraces)
{
    MasterScore* score = ScoreRW::readScore(EMPTY_SCORE);
    ASSERT_TRUE(score);
    startNoteInput(score, DurationType::V_QUARTER);
    score->startCmd(TranslatableString::untranslatable("Enter notes"));
    for (int i = 0; i < 8; ++i) {
        score->cmdAddPitch(67, false, false);
    }
    score->endCmd();

    // measure 1: four lines (verse 1 = lines 0-1, verse 2 = lines 2-3); measure 2: one shared line
    std::vector<Chord*> chords;
    score->startCmd(TranslatableString::untranslatable("Lyrics"));
    for (int i = 0; i < 8; ++i) {
        Chord* c = toChord(score->tick2segment(Fraction(i, 4), true, SegmentType::ChordRest)->element(0));
        chords.push_back(c);
        const int lines = i < 4 ? 4 : 1;
        for (int v = 0; v < lines; ++v) {
            Lyrics* l = Factory::createLyrics(c);
            l->setTrack(c->track());
            l->setParent(c);
            l->setVerse(v);
            l->setPlainText(String(u"w%1").arg(i));
            score->undoAddElement(l);
        }
    }
    score->endCmd();

    auto braces = [&](int chord, int verse) {
        return chords[chord]->lyrics(verse, PlacementV::BELOW)->verseBraces();
    };
    auto braceCount = [&]() {
        size_t n = 0;
        for (Chord* c : chords) {
            for (Lyrics* l : c->lyrics()) {
                n += l->verseBraces().size();
            }
        }
        return n;
    };

    score->doLayout();
    EXPECT_EQ(braceCount(), 0u);   // off by default

    score->style().set(Sid::lyricsLinesPerVerse, 2);
    score->doLayout();
    ASSERT_EQ(braceCount(), 4u);
    // opening braces with the verse numbers, in front of the first lyrics
    ASSERT_EQ(braces(0, 0).size(), 1u);
    EXPECT_FALSE(braces(0, 0).front().closing);
    EXPECT_EQ(braces(0, 0).front().number.text, u"1.");
    EXPECT_LT(braces(0, 0).front().rect.right(), chords[0]->lyrics(0, PlacementV::BELOW)->ldata()->bbox().left());
    ASSERT_EQ(braces(0, 2).size(), 1u);
    EXPECT_EQ(braces(0, 2).front().number.text, u"2.");
    // the brace spans both lines of the verse
    const Lyrics* top = chords[0]->lyrics(0, PlacementV::BELOW);
    const Lyrics* bottom = chords[0]->lyrics(1, PlacementV::BELOW);
    const RectF r = braces(0, 0).front().rect.translated(top->pagePos());
    EXPECT_LE(r.top(), top->pagePos().y() + top->ldata()->bbox().top() + 0.01);
    EXPECT_GE(r.bottom(), bottom->pagePos().y() + bottom->ldata()->bbox().bottom() - 0.01);
    // closing braces after the last split note of each verse
    size_t closing = 0;
    for (int v = 0; v < 4; ++v) {
        for (const Lyrics::VerseBrace& b : braces(3, v)) {
            closing += b.closing ? 1 : 0;
        }
    }
    EXPECT_EQ(closing, 2u);

    // stable on relayout
    score->doLayout();
    EXPECT_EQ(braceCount(), 4u);

    delete score;
}

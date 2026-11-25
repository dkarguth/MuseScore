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
#include "engraving/dom/factory.h"
#include "engraving/dom/lyrics.h"
#include "engraving/dom/masterscore.h"
#include "engraving/dom/measure.h"
#include "engraving/dom/note.h"
#include "engraving/dom/rest.h"
#include "engraving/dom/segment.h"
#include "engraving/dom/system.h"
#include "engraving/dom/stafftext.h"
#include "engraving/editing/hymnaltools.h"
#include "engraving/editing/splitjoinmeasure.h"
#include "engraving/dom/barline.h"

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
    // voice 2 was empty: no rests may have been left behind
    EXPECT_FALSE(hasVisibleRestInMeasure(score->firstMeasure(), 1));

    // undo restores the original
    score->undoRedo(true, nullptr);
    s = crSegment(score, 0);
    EXPECT_FALSE(s->element(1));
    EXPECT_EQ(toChord(s->element(0))->notes().size(), 1);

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

    std::vector<double> chordX;
    for (Chord* c : chords) {
        chordX.push_back(c->pageX());
    }
    const std::vector<double> before = gaps();

    score->style().set(Sid::lyricsJustifyWords, true);
    score->doLayout();
    const std::vector<double> after = gaps();

    // notes don't move
    for (size_t i = 0; i < chords.size(); ++i) {
        EXPECT_NEAR(chords[i]->pageX(), chordX[i], 0.001);
    }
    // the smallest gap never shrinks, and something moved
    ASSERT_EQ(before.size(), after.size());
    ASSERT_FALSE(before.empty());
    EXPECT_GE(*std::min_element(after.begin(), after.end()) + 0.001, *std::min_element(before.begin(), before.end()));
    bool anyMoved = false;
    for (Chord* c : chords) {
        anyMoved |= std::abs(lyricOf(c)->justifyShift()) > 0.001;
    }
    EXPECT_TRUE(anyMoved);
    // every syllable still covers its notehead centre
    for (Chord* c : chords) {
        Lyrics* l = lyricOf(c);
        const Note* n = c->upNote();
        const double anchor = n->pageX() + n->headWidth() * 0.5;
        EXPECT_LE(l->pageX() + l->ldata()->bbox().left(), anchor + 0.001);
        EXPECT_GE(l->pageX() + l->ldata()->bbox().right(), anchor - 0.001);
    }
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
    const size_t originalMeasures = score->nmeasures();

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

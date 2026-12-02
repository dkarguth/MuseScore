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

#include "hymnaltools.h"

#include "../dom/barline.h"
#include "../dom/box.h"
#include "../dom/chordrest.h"
#include "../dom/factory.h"
#include "../dom/jump.h"
#include "../dom/marker.h"
#include "../dom/layoutbreak.h"
#include "../dom/lyrics.h"
#include "../dom/masterscore.h"
#include "../dom/measure.h"
#include "../dom/page.h"
#include "../dom/system.h"
#include "../dom/textbase.h"
#include "../dom/repeatlist.h"
#include "../dom/segment.h"
#include "../dom/stafftext.h"
#include "../dom/text.h"
#include "../style/style.h"

#include "global/io/buffer.h"
#include "global/io/file.h"

#include "../infrastructure/mscwriter.h"
#include "../rw/mscsaver.h"

#include "splitjoinmeasure.h"

using namespace mu::engraving;

namespace mu::engraving::hymnal {
static std::vector<StaffText*> allChorusTags(const Score* score)
{
    std::vector<StaffText*> tags;
    for (const Segment* s = score->firstSegment(SegmentType::ChordRest); s; s = s->next1(SegmentType::ChordRest)) {
        for (EngravingItem* e : s->annotations()) {
            if (e->isStaffText() && toStaffText(e)->isChorusTag()) {
                tags.push_back(toStaffText(e));
            }
        }
    }
    return tags;
}

StaffText* findChorusTag(const Score* score)
{
    std::vector<StaffText*> tags = allChorusTags(score);
    return tags.empty() ? nullptr : tags.front();
}

Fraction chorusTick(const Score* score)
{
    const StaffText* tag = findChorusTag(score);
    return tag ? tag->tick() : Fraction(-1, 1);
}

void removeChorusTag(Score* score)
{
    for (StaffText* tag : allChorusTags(score)) {
        score->undoRemoveElement(tag);
    }
}

void setChorusTag(Score* score, ChordRest* cr)
{
    if (!cr || !cr->segment()) {
        return;
    }
    removeChorusTag(score);

    Segment* s = cr->segment();
    StaffText* tag = Factory::createStaffText(s);
    tag->setTrack(cr->staffIdx() * VOICES);
    tag->setParent(s);
    tag->setXmlText(u"Chorus ▸");
    tag->setIsChorusTag(true);
    tag->setVisible(false);   // shown on screen with "Show invisible", never printed
    score->undoAddElement(tag);
}

void setVerseTag(Score* score, Segment* s, int verse)
{
    StaffText* tag = Factory::createStaffText(s);
    tag->setTrack(0);
    tag->setParent(s);
    tag->setXmlText(String(u"Verse %1 ▸").arg(verse));
    tag->setVerseTag(verse);
    tag->setVisible(false);   // shown on screen with "Show invisible", never printed
    score->undoAddElement(tag);
}

bool fillTitleFrameFromProperties(Score* score)
{
    struct Field {
        const char16_t* tag;
        TextStyleType style;
    };
    static const Field fields[] = {
        { u"workTitle", TextStyleType::TITLE },
        { u"subtitle", TextStyleType::SUBTITLE },
        { u"composer", TextStyleType::COMPOSER },
        { u"lyricist", TextStyleType::LYRICIST },
    };

    MasterScore* master = score->masterScore();
    bool anyValue = false;
    for (const Field& f : fields) {
        anyValue |= !master->metaTag(f.tag).trimmed().isEmpty();
    }
    if (!anyValue) {
        return false;
    }

    // the title frame is the first vertical frame before the music
    VBox* frame = nullptr;
    for (MeasureBase* mb = score->first(); mb && !mb->isMeasure(); mb = mb->next()) {
        if (mb->isVBox()) {
            frame = toVBox(mb);
            break;
        }
    }
    if (!frame) {
        MeasureBase* mb = score->insertBox(ElementType::VBOX, score->first());
        if (!mb || !mb->isVBox()) {
            return false;
        }
        frame = toVBox(mb);
    }

    bool changed = false;
    for (const Field& f : fields) {
        const String value = master->metaTag(f.tag).trimmed();
        if (value.isEmpty()) {
            continue;
        }
        TextBase* existing = nullptr;
        for (EngravingItem* e : frame->el()) {
            if (e->isText() && toTextBase(e)->textStyleType() == f.style) {
                existing = toTextBase(e);
                break;
            }
        }
        if (existing) {
            if (existing->plainText() != value) {
                existing->undoChangeProperty(Pid::TEXT, TextBase::plainToXmlText(value));
                changed = true;
            }
        } else {
            Text* t = Factory::createText(frame, f.style);
            t->setParent(frame);
            t->setTrack(0);
            t->setPlainText(value);
            score->undoAddElement(t);
            changed = true;
        }
    }
    return changed;
}

void updateSlidesInfo(Score* score)
{
    if (score->metaTag(SLIDES_TITLE_TAG).isEmpty() && score->metaTag(SLIDES_FORMAT_TAG).isEmpty()) {
        return;   // not a slides score
    }

    // section starts: verse tags and the chorus tag, in score order (section 0 = chorus)
    std::vector<std::pair<Fraction, int> > sections;
    for (const Segment* s = score->firstSegment(SegmentType::ChordRest); s; s = s->next1(SegmentType::ChordRest)) {
        for (const EngravingItem* e : s->annotations()) {
            if (!e->isStaffText()) {
                continue;
            }
            const StaffText* t = toStaffText(e);
            if (t->verseTag() > 0) {
                sections.push_back({ s->tick(), t->verseTag() });
            } else if (t->isChorusTag()) {
                sections.push_back({ s->tick(), 0 });
            }
        }
    }
    auto sectionAt = [&sections](const Fraction& tick) {
        int section = 1;
        for (const auto& [start, sec] : sections) {
            if (start > tick) {
                break;
            }
            section = sec;
        }
        return section;
    };

    int verses = 0;
    for (const auto& [start, sec] : sections) {
        verses = std::max(verses, sec);
    }
    verses = std::max(verses, 1);

    std::vector<int> verseSlides(verses, 0);
    int chorusSlides = 0;
    StringList labels;
    for (const Page* page : score->pages()) {
        const Measure* first = nullptr;
        for (const System* sys : page->systems()) {
            if ((first = sys->firstMeasure())) {
                break;
            }
        }
        if (!first) {
            continue;   // a page with only frames
        }
        const int section = sectionAt(first->tick());
        if (section == 0) {
            labels.push_back(String(u"C-%1").arg(++chorusSlides));
        } else {
            const int v = std::clamp(section, 1, verses);
            labels.push_back(String(u"%1-%2").arg(v).arg(++verseSlides[v - 1]));
        }
    }

    StringList perVerse;
    for (int n : verseSlides) {
        perVerse.push_back(String::number(n));
    }

    score->setMetaTag(SLIDES_FORMAT_TAG, u"1");
    score->setMetaTag(SLIDES_VERSES_TAG, String::number(verses));
    score->setMetaTag(SLIDES_VERSE_SLIDES_TAG, perVerse.join(u","));
    score->setMetaTag(SLIDES_CHORUS_SLIDES_TAG, String::number(chorusSlides));
    score->setMetaTag(SLIDES_PAGES_TAG, labels.join(u","));
}

int detectVerseCount(const Score* score)
{
    const Fraction endTick = chorusTick(score);
    int maxVerse = -1;
    for (const Segment* s = score->firstSegment(SegmentType::ChordRest); s; s = s->next1(SegmentType::ChordRest)) {
        if (endTick >= Fraction(0, 1) && s->tick() >= endTick) {
            break;
        }
        for (const EngravingItem* e : s->elist()) {
            if (!e || !e->isChordRest()) {
                continue;
            }
            for (const Lyrics* l : toChordRest(e)->lyrics()) {
                maxVerse = std::max(maxVerse, l->verse());
            }
        }
    }
    return std::max(1, maxVerse + 1);
}

static Measure* missingSegno(const Score* score, String& label);

bool hasRepeats(MasterScore* score)
{
    // (a D.S. whose segno is only given by where its words are: see addSegnoAtDSWords)
    String label;
    if (missingSegno(score, label)) {
        return true;
    }
    const bool expand = score->expandRepeats();
    score->setExpandRepeats(true);
    const bool result = score->repeatList().size() > 1;
    score->setExpandRepeats(expand);
    return result;
}

//---------------------------------------------------------
//   D.S. words
//    Hymnals print the words sung after a D.S. once, as a lyric line starting with "D.S."
//    (usually in italics, on the tenor's line). The slides sing them where the D.S. goes back to.
//---------------------------------------------------------

//! The text of a lyric starting with "D.S." (as "D.S. - Send", "D.S.: Send", "D. S. Send"),
//! without it; empty if it doesn't start so
static String withoutDS(const String& plain, bool& isDS)
{
    const std::string s = plain.toStdString();
    size_t i = 0;
    auto skipSpaces = [&]() {
        for (;;) {
            if (i < s.size() && (s[i] == ' ' || s[i] == '\t')) {
                ++i;
            } else if (s.compare(i, 2, "\xc2\xa0") == 0) { // no-break space
                i += 2;
            } else {
                break;
            }
        }
    };
    int dots = 0;
    auto letter = [&](char c) {
        skipSpaces();
        if (i < s.size() && (s[i] == c || s[i] == c + ('a' - 'A'))) {
            ++i;
            skipSpaces();
            if (i < s.size() && s[i] == '.') {
                ++i;
                ++dots;
            }
            return true;
        }
        return false;
    };
    isDS = letter('D') && letter('S') && dots > 0; // (not a word starting with "Ds")
    if (!isDS) {
        return plain;
    }
    skipSpaces();
    // a dash or colon after it
    if (i < s.size() && (s[i] == '-' || s[i] == ':')) {
        ++i;
    } else if (s.compare(i, 3, "\xe2\x80\x93") == 0 || s.compare(i, 3, "\xe2\x80\x94") == 0) { // en, em dash
        i += 3;
    }
    skipSpaces();
    return String::fromStdString(s.substr(i));
}

struct DSSyllable {
    track_idx_t track = 0;
    int verse = 0;
    bool above = false;
    Fraction tick;          // in the score it came from
    String text;            // without "D.S."
    LyricsSyllabic syllabic = LyricsSyllabic::SINGLE;
    Fraction ticks;         // its melisma
};

//! The D.S. lines: from a lyric starting with "D.S." on, the lyrics of its line on the
//! following chords of its voice, until a chord without one (rests don't end it)
static std::vector<DSSyllable> dsWords(const Score* score)
{
    std::vector<DSSyllable> words;
    struct Line {
        bool active = false;
        Fraction melismaEnd;
        const Measure* lastMeasure = nullptr; // of its last syllable
    };
    std::map<std::tuple<track_idx_t, int, bool>, Line> lines;
    for (const Segment* s = score->firstSegment(SegmentType::ChordRest); s; s = s->next1(SegmentType::ChordRest)) {
        for (const EngravingItem* e : s->elist()) {
            if (!e || !e->isChordRest()) {
                continue;
            }
            const ChordRest* cr = toChordRest(e);
            std::set<std::tuple<track_idx_t, int, bool> > here;
            for (const Lyrics* l : cr->lyrics()) {
                const auto key = std::make_tuple(cr->track(), l->verse(), l->placeAbove());
                here.insert(key);
                bool isDS = false;
                const String text = withoutDS(l->plainText(), isDS);
                Line& line = lines[key];
                if (isDS) {
                    line.active = true;
                }
                if (line.active) {
                    words.push_back({ cr->track(), l->verse(), l->placeAbove(), cr->tick(), text, l->syllabic(), l->ticks() });
                    line.melismaEnd = cr->tick() + l->ticks();
                    line.lastMeasure = cr->measure();
                }
            }
            if (!cr->isChord()) {
                continue;
            }
            // a whole measure of chords without a syllable of an active line ends it (not one chord:
            // a voice can have more notes than syllables), unless a melisma covers them
            for (auto& [key, line] : lines) {
                const Measure* m = cr->measure();
                const bool measureLater = line.lastMeasure && m != line.lastMeasure && m != line.lastMeasure->nextMeasure();
                if (line.active && std::get<0>(key) == cr->track() && !here.count(key) && cr->tick() >= line.melismaEnd && measureLater) {
                    line.active = false;
                }
            }
        }
    }
    return words;
}

//! A syllable ending a phrase: with punctuation (before any closing quotes)
static bool endsPhrase(const Lyrics* l)
{
    std::u32string t = l->plainText().toStdU32String();
    while (!t.empty() && (t.back() == U' ' || t.back() == U'"' || t.back() == U'\'' || t.back() == U'\u2019' || t.back() == U'\u201D')) {
        t.pop_back();
    }
    if (t.empty()) {
        return false;
    }
    const char32_t c = t.back();
    return c == U',' || c == U'.' || c == U';' || c == U':' || c == U'!' || c == U'?';
}

//! A D.S. without a segno to go back to, in a score with D.S. words: hymnals often print the
//! words instead of the sign. The measure where the words begin, and the label to give the
//! segno there; null if none is missing.
static Measure* missingSegno(const Score* score, String& label)
{
    std::set<String> labels;
    std::vector<String> wanted;
    for (const MeasureBase* mb = score->first(); mb; mb = mb->next()) {
        for (const EngravingItem* e : mb->el()) {
            if (e->isMarker()) {
                labels.insert(toMarker(e)->label());
            } else if (e->isJump()) {
                wanted.push_back(toJump(e)->jumpTo());
            }
        }
    }
    label.clear();
    for (const String& to : wanted) {
        if (to.startsWith(u"segno") && !labels.count(to)) {
            label = to;
            break;
        }
    }
    if (label.isEmpty()) {
        return nullptr;
    }
    const std::vector<DSSyllable> words = dsWords(score);
    if (words.empty()) {
        return nullptr;
    }
    Fraction first = words.front().tick;
    for (const DSSyllable& w : words) {
        first = std::min(first, w.tick);
    }
    return score->tick2measure(first);
}

bool addSegnoAtDSWords(MasterScore* score)
{
    String label;
    Measure* m = missingSegno(score, label);
    if (!m) {
        return false;
    }
    Marker* segno = Factory::createMarker(m);
    segno->setTrack(0);
    segno->setParent(m);
    segno->setMarkerType(MarkerType::SEGNO);
    segno->setLabel(label);
    score->startCmd(TranslatableString::untranslatable("Add segno"));
    score->undoAddElement(segno);
    score->endCmd();
    return true;
}

static void addBreak(Score* score, Measure* m, LayoutBreakType type)
{
    if (!m) {
        return;
    }
    for (EngravingItem* e : m->el()) {
        if (e->isLayoutBreak() && toLayoutBreak(e)->layoutBreakType() == type) {
            return;
        }
    }
    LayoutBreak* lb = Factory::createLayoutBreak(m);
    lb->setLayoutBreakType(type);
    lb->setTrack(0);
    lb->setParent(m);
    score->undoAddElement(lb);
}

static bool hasPageOrLineBreak(const Measure* m)
{
    return m->pageBreak() || m->lineBreak() || m->sectionBreak();
}

//! A copy of `score` whose D.S./D.C. jumps that play to the end are made al Fine when the score has a
//! Fine mark, or `score` itself if nothing needs changing. The caller deletes a copy.
static MasterScore* fixJumpsToFine(MasterScore* score)
{
    auto needsFix = [](MasterScore* s, bool apply) {
        bool hasFine = false;
        std::vector<Jump*> jumps;
        for (Measure* m = s->firstMeasure(); m; m = m->nextMeasure()) {
            for (EngravingItem* e : m->el()) {
                if (e->isMarker() && toMarker(e)->label() == u"fine") {
                    hasFine = true;
                } else if (e->isJump() && toJump(e)->playUntil() == u"end") {
                    jumps.push_back(toJump(e));
                }
            }
        }
        if (!hasFine || jumps.empty()) {
            return false;
        }
        if (apply) {
            for (Jump* j : jumps) {
                j->setPlayUntil(u"fine");
            }
            s->setPlaylistDirty();
        }
        return true;
    };

    if (!needsFix(score, false)) {
        return score;
    }
    MasterScore* copy = score->clone();
    needsFix(copy, true);
    return copy;
}

MasterScore* convertToSlides(MasterScore* original, const SlidesOptions& o)
{
    // a D.S. without its segno: the segno where the D.S. words begin (on a copy; the original stays)
    std::unique_ptr<MasterScore> withSegno;
    {
        String label;
        if (missingSegno(original, label)) {
            withSegno.reset(original->clone());
            addSegnoAtDSWords(withSegno.get());
            withSegno->doLayout();
            original = withSegno.get();
        }
    }
    const bool expandWas = original->expandRepeats();
    const bool unroll = o.expandRepeats && hasRepeats(original);
    // the words sung after a D.S., where the original prints them
    const std::vector<DSSyllable> dsLines = unroll ? dsWords(original) : std::vector<DSSyllable>();

    // Hymnals write "D.S." or "D.C." next to a "Fine" mark to mean D.S./D.C. al Fine. If the jump is set
    // to play to the end although there is a Fine, write it out as al Fine (on a copy; the original stays)
    MasterScore* source = original;
    if (unroll) {
        source = fixJumpsToFine(original);
    }

    // for each written-out measure: start tick, which time through a repeat it is (0 = first time),
    // and the tick of the measure it came from in the original
    struct WrittenOut {
        Fraction start;
        int pass = 0;
        Fraction sourceTick;
    };
    std::vector<WrittenOut> writtenOut;
    if (unroll) {
        source->setExpandRepeats(true);
        std::map<const Measure*, int> visits;
        Fraction t = source->firstMeasure() ? source->firstMeasure()->tick() : Fraction(0, 1);
        for (const RepeatSegment* rs : source->repeatList()) {
            for (const Measure* m : rs->measureList()) {
                writtenOut.push_back({ t, visits[m]++, m->tick() });
                t += m->ticks();
            }
        }
    }
    auto writtenOutAt = [&writtenOut](const Fraction& tick) {
        WrittenOut found { tick, 0, tick };
        for (const WrittenOut& w : writtenOut) {
            if (w.start > tick) {
                break;
            }
            found = w;
        }
        return found;
    };
    auto passAt = [&writtenOutAt](const Fraction& tick) {
        return writtenOutAt(tick).pass;
    };
    auto sourceTickAt = [&writtenOutAt](const Fraction& tick) {
        const WrittenOut w = writtenOutAt(tick);
        return w.sourceTick + (tick - w.start);
    };
    const Fraction sourceChorusTick = chorusTick(source);

    MasterScore* base = unroll ? source->unrollRepeats() : original->clone();
    original->setExpandRepeats(expandWas);
    if (source != original) {
        delete source;
        source = nullptr;
    }

    // song information for the slides metadata; the title frame may be removed below
    String title = original->metaTag(u"workTitle");
    String composer = original->metaTag(u"composer");
    String lyricist = original->metaTag(u"lyricist");
    for (MeasureBase* mb = base->first(); mb && !mb->isMeasure(); mb = mb->next()) {
        for (EngravingItem* e : mb->el()) {
            if (!e->isText()) {
                continue;
            }
            const TextBase* t = toTextBase(e);
            const String text = t->plainText().simplified();
            if (text.isEmpty()) {
                continue;
            }
            switch (t->textStyleType()) {
            case TextStyleType::TITLE: title = text;
                break;
            case TextStyleType::COMPOSER: composer = text;
                break;
            case TextStyleType::LYRICIST: lyricist = text;
                break;
            default: break;
            }
        }
    }

    //
    // 1. clean up the single copy: frames, breaks, chorus split
    //
    base->startCmd(TranslatableString::untranslatable("Prepare slides"));

    if (o.removeFrames) {
        std::vector<MeasureBase*> frames;
        for (MeasureBase* mb = base->first(); mb; mb = mb->next()) {
            if (mb->isVBox() || mb->isTBox() || mb->isFBox()) {
                frames.push_back(mb);
            }
        }
        for (MeasureBase* mb : frames) {
            base->deleteItem(mb);
        }
    }

    if (o.removeBreaks) {
        // without the breaks, "disable automatic system breaks" would put everything on one system
        base->undoChangeStyleVal(Sid::onlyManualSystemBreaks, false);
        for (MeasureBase* mb = base->first(); mb; mb = mb->next()) {
            std::vector<EngravingItem*> breaks;
            for (EngravingItem* e : mb->el()) {
                if (e->isLayoutBreak()) {
                    breaks.push_back(e);
                }
            }
            for (EngravingItem* e : breaks) {
                base->undoRemoveElement(e);
            }
        }
    }

    // written-out repeats can contain the chorus tag more than once: the first one counts
    {
        std::vector<StaffText*> tags = allChorusTags(base);
        for (size_t i = 1; i < tags.size(); ++i) {
            base->undoRemoveElement(tags[i]);
        }
        // the marker is for MuseScore only: never shown on the slides
        if (!tags.empty() && tags.front()->visible()) {
            tags.front()->undoChangeProperty(Pid::VISIBLE, false);
        }
    }

    // the chorus is moved to the end, so it must start on a measure boundary
    Fraction ctick = chorusTick(base);

    // Measures of the verse that are repeated inside the chorus (e.g. D.S. back into the verse) are sung
    // to other words, usually printed as text: clear their verse lyrics, to be entered by hand
    if (unroll && ctick >= Fraction(0, 1) && sourceChorusTick >= Fraction(0, 1)) {
        std::vector<Lyrics*> toRemove;
        for (Segment* s = base->tick2segment(ctick, true, SegmentType::ChordRest); s; s = s->next1(SegmentType::ChordRest)) {
            if (sourceTickAt(s->tick()) >= sourceChorusTick) {
                continue;
            }
            for (EngravingItem* e : s->elist()) {
                if (e && e->isChordRest()) {
                    for (Lyrics* l : toChordRest(e)->lyrics()) {
                        toRemove.push_back(l);
                    }
                }
            }
        }
        for (Lyrics* l : toRemove) {
            base->undoRemoveElement(l);
        }
    }
    // D.S. words (a lyric line starting with "D.S."): sung on the melody where the D.S. goes back
    // to, without "D.S." and in the lyrics' own style (not the italics of the printed line); not
    // shown where they are printed
    if (unroll && !dsLines.empty()) {
        std::set<std::tuple<track_idx_t, int, bool, Fraction> > printed;
        std::map<Fraction, const DSSyllable*> bySourceTick;   // (one line, if several voices have one)
        for (const DSSyllable& w : dsLines) {
            printed.insert({ w.track, w.verse, w.above, w.tick });
            bySourceTick.insert({ w.tick, &w });
        }
        std::vector<Lyrics*> toRemove;
        std::vector<std::pair<Fraction, const DSSyllable*> > sung;
        for (Segment* s = base->firstSegment(SegmentType::ChordRest); s; s = s->next1(SegmentType::ChordRest)) {
            const Fraction source = sourceTickAt(s->tick());
            for (EngravingItem* e : s->elist()) {
                if (e && e->isChordRest()) {
                    for (Lyrics* l : toChordRest(e)->lyrics()) {
                        if (printed.count({ l->track(), l->verse(), l->placeAbove(), source })) {
                            toRemove.push_back(l);
                        }
                    }
                }
            }
            auto it = bySourceTick.find(source);
            if (it != bySourceTick.end() && passAt(s->tick()) >= 1) {
                sung.push_back({ s->tick(), it->second });
            }
        }
        for (Lyrics* l : toRemove) {
            base->undoRemoveElement(l);
        }
        // in the verse part, each copy keeps its own verse (step 3): every verse sings them
        // the melody sings only them there: from the first to the end of the last
        if (!sung.empty()) {
            const Fraction from = sung.front().first;
            const Fraction to = sung.back().first + sung.back().second->ticks;
            std::vector<Lyrics*> melodyWords;
            for (Segment* s = base->tick2segment(from, true, SegmentType::ChordRest); s && s->tick() <= to;
                 s = s->next1(SegmentType::ChordRest)) {
                if (EngravingItem* e = s->element(0); e && e->isChordRest()) {
                    for (Lyrics* l : toChordRest(e)->lyrics()) {
                        melodyWords.push_back(l);
                    }
                }
            }
            for (Lyrics* l : melodyWords) {
                base->undoRemoveElement(l);
            }
        }
        const int verseLines = std::max(1, o.verseCount) * std::max(1, o.linesPerVerse);
        std::vector<Lyrics*> previous;
        for (const auto& [tick, w] : sung) {
            Segment* s = base->tick2segment(tick, true, SegmentType::ChordRest);
            EngravingItem* e = s ? s->element(0) : nullptr;
            if (!e || !e->isChord()) {
                // no melody note here: the syllable goes with the one before
                for (Lyrics* p : previous) {
                    const bool continues = p->syllabic() == LyricsSyllabic::BEGIN || p->syllabic() == LyricsSyllabic::MIDDLE;
                    const bool starts = p->syllabic() == LyricsSyllabic::BEGIN || p->syllabic() == LyricsSyllabic::SINGLE;
                    const bool ends = w->syllabic == LyricsSyllabic::END || w->syllabic == LyricsSyllabic::SINGLE;
                    p->setPlainText(p->plainText() + (continues ? String() : String(u" ")) + w->text);
                    p->setSyllabic(starts ? (ends ? LyricsSyllabic::SINGLE : LyricsSyllabic::BEGIN)
                                   : (ends ? LyricsSyllabic::END : LyricsSyllabic::MIDDLE));
                }
                continue;
            }
            ChordRest* melody = toChordRest(e);
            std::vector<Lyrics*> old(melody->lyrics().begin(), melody->lyrics().end());
            for (Lyrics* l : old) {
                base->undoRemoveElement(l);
            }
            previous.clear();
            const bool inChorus = ctick >= Fraction(0, 1) && tick >= ctick; // (the chorus keeps all its lines)
            for (int v = 0; v < (inChorus ? 1 : verseLines); ++v) {
                Lyrics* l = Factory::createLyrics(melody);
                l->setTrack(melody->track());
                l->setParent(melody);
                l->setVerse(v);
                l->setPlainText(w->text);
                l->setSyllabic(w->syllabic);
                l->setTicks(w->ticks);
                base->undoAddElement(l);
                previous.push_back(l);
            }
        }
    }
    if (ctick > Fraction(0, 1)) {
        const Measure* m = base->tick2measure(ctick);
        if (m && m->tick() != ctick) {
            SplitJoinMeasure::SplitOptions splitOptions;
            splitOptions.excludeSecondFromCount = true;
            SplitJoinMeasure::splitMeasure(base, ctick, splitOptions);
        }
    }

    base->endCmd();
    base->doLayout();

    //
    // 2. verse part once per verse, then the chorus once at the end
    //
    const Measure* firstMeasure = base->firstMeasure();
    if (!firstMeasure) {
        return base;
    }
    const Fraction startTick = firstMeasure->tick();
    const Fraction endTick = base->lastMeasure()->endTick();
    ctick = chorusTick(base);
    const bool hasChorus = ctick > startTick && ctick < endTick && base->tick2measure(ctick)
                           && base->tick2measure(ctick)->tick() == ctick;
    const Fraction verseLen = (hasChorus ? ctick : endTick) - startTick;
    const int verses = std::max(1, o.verseCount);

    if (verses > 1) {
        MasterScore* tmpl = base->clone();
        base->startCmd(TranslatableString::untranslatable("Prepare slides"));
        if (hasChorus) {
            base->deleteMeasures(base->tick2measure(ctick), base->lastMeasure());
        }
        base->endCmd();
        for (int k = 1; k < verses; ++k) {
            // keep the measures exactly as they are: a verse may end and the chorus begin with partial measures
            base->appendMeasuresFromScore(tmpl, startTick, hasChorus ? ctick : endTick, /*joinPickupMeasure*/ false);
        }
        if (hasChorus) {
            base->appendMeasuresFromScore(tmpl, ctick, endTick, /*joinPickupMeasure*/ false);
        }
        delete tmpl;
        base->setLayoutAll();
        base->doLayout();
    }
    const Fraction chorusStart = hasChorus ? startTick + verseLen * verses : Fraction(-1, 1);

    base->startCmd(TranslatableString::untranslatable("Prepare slides"));

    //
    // 3. lyrics: in copy k keep only verse k, on the first lyric line (the chorus keeps all its lines)
    //
    const int linesPerVerse = std::max(1, o.linesPerVerse);
    for (int k = 0; k < verses; ++k) {
        const Fraction copyStart = startTick + verseLen * k;
        const Fraction copyEnd = copyStart + verseLen;
        std::vector<Lyrics*> toRemove;
        std::vector<Lyrics*> toRenumber;
        // per voice, its chords and rests in order: this verse's syllable, verse 1's
        struct Note {
            ChordRest* cr;
            Lyrics* own;
            Lyrics* shared;
        };
        std::map<track_idx_t, std::vector<Note> > voices;
        for (Segment* s = base->tick2segment(copyStart, true, SegmentType::ChordRest); s && s->tick() < copyEnd;
             s = s->next1(SegmentType::ChordRest)) {
            for (EngravingItem* e : s->elist()) {
                if (!e || !e->isChordRest()) {
                    continue;
                }
                const int pass = passAt(s->tick() - copyStart + startTick);
                const int wanted = k * linesPerVerse + std::min(pass, linesPerVerse - 1);
                const int verseOne = std::min(pass, linesPerVerse - 1);
                ChordRest* cr = toChordRest(e);
                Note n { cr, nullptr, nullptr };
                for (Lyrics* l : cr->lyrics()) {
                    if (l->verse() == wanted) {
                        n.own = l;
                    } else if (l->verse() == verseOne) {
                        n.shared = l;
                    } else {
                        toRemove.push_back(l);
                    }
                }
                voices[cr->track()].push_back(n);
            }
        }
        // Words all verses share are often printed once, as verse 1: where this verse has no words
        // for a stretch of at least two of verse 1's syllables, starting with a word, it takes
        // verse 1's. Not a syllable held over slurred notes: after one ending in a hyphen, or held
        // by a melisma, or a single one.
        for (auto& [track, notes] : voices) {
            std::vector<bool> inherit(notes.size(), false);
            const Lyrics* lastOwn = nullptr;
            const Lyrics* lastShared = nullptr; // verse 1's syllable before
            Fraction heldUntil(-1, 1);
            size_t i = 0;
            while (i < notes.size()) {
                if (notes[i].own) {
                    lastOwn = notes[i].own;
                    heldUntil = notes[i].cr->tick() + lastOwn->ticks();
                    if (notes[i].shared) {
                        lastShared = notes[i].shared;
                    }
                    ++i;
                    continue;
                }
                size_t end = i;
                while (end < notes.size() && !notes[end].own) {
                    ++end;
                }
                // the stretch [i, end) without this verse's words
                std::vector<size_t> sharedAt;
                for (size_t j = i; j < end; ++j) {
                    if (notes[j].shared && notes[j].cr->tick() >= heldUntil) {
                        sharedAt.push_back(j);
                    }
                }
                // Verse 1 in the middle of the words this verse sang last (this one held its last
                // syllable): not those, but from where they end (punctuation), or else the next measure
                if (lastOwn && lastShared && !endsPhrase(lastShared) && !sharedAt.empty()) {
                    size_t p = 0;
                    while (p < sharedAt.size() && !endsPhrase(notes[sharedAt[p]].shared)) {
                        ++p;
                    }
                    if (p < sharedAt.size()) {
                        sharedAt.erase(sharedAt.begin(), sharedAt.begin() + p + 1);
                    } else {
                        const Measure* m = notes[i].cr->measure();
                        sharedAt.erase(std::remove_if(sharedAt.begin(), sharedAt.end(),
                                                      [&](size_t j) { return notes[j].cr->measure() == m; }), sharedAt.end());
                    }
                }
                const bool afterHyphen = lastOwn && (lastOwn->syllabic() == LyricsSyllabic::BEGIN
                                                     || lastOwn->syllabic() == LyricsSyllabic::MIDDLE);
                const bool startsWord = !sharedAt.empty()
                                        && (notes[sharedAt.front()].shared->syllabic() == LyricsSyllabic::BEGIN
                                            || notes[sharedAt.front()].shared->syllabic() == LyricsSyllabic::SINGLE);
                if (!afterHyphen && startsWord && sharedAt.size() >= 2) {
                    for (size_t j : sharedAt) {
                        inherit[j] = true;
                    }
                }
                for (size_t j = i; j < end; ++j) {
                    if (notes[j].shared) {
                        lastShared = notes[j].shared;
                    }
                }
                i = end;
            }
            for (size_t j = 0; j < notes.size(); ++j) {
                if (notes[j].own) {
                    toRenumber.push_back(notes[j].own);
                }
                if (notes[j].shared) {
                    (inherit[j] ? toRenumber : toRemove).push_back(notes[j].shared);
                }
            }
        }
        for (Lyrics* l : toRemove) {
            base->undoRemoveElement(l);
        }
        for (Lyrics* l : toRenumber) {
            if (l->verse() != 0) {
                l->undoChangeProperty(Pid::VERSE, 0);
            }
        }

        // verse tag: lets the slides metadata find where each verse starts
        if (Segment* s = base->tick2segment(copyStart, true, SegmentType::ChordRest)) {
            setVerseTag(base, s, k + 1);
        }
    }

    //
    // 4. breaks between verses, before the chorus, and every N measures
    //
    for (int k = 1; k < verses && o.newSlidePerVerse; ++k) {
        if (Measure* m = base->tick2measure(startTick + verseLen * k)) {
            addBreak(base, m->prevMeasure(), LayoutBreakType::PAGE);
        }
    }
    if (hasChorus && o.chorusOnNewSlide) {
        if (Measure* m = base->tick2measure(chorusStart)) {
            addBreak(base, m->prevMeasure(), LayoutBreakType::PAGE);
        }
    }

    if (o.measuresPerSystem > 0) {
        // count restarts after every existing break, i.e. at each verse copy and at the chorus
        int count = 0;
        for (Measure* m = base->firstMeasure(); m; m = m->nextMeasure()) {
            ++count;
            Measure* next = m->nextMeasure();
            if (hasPageOrLineBreak(m)) {
                count = 0;
                continue;
            }
            if (count >= o.measuresPerSystem && next) {
                addBreak(base, m, LayoutBreakType::LINE);
                count = 0;
            }
        }
    }

    //
    // 5. slide style
    //
    base->undoChangeStyleVal(Sid::pageWidth, o.pageWidth);
    base->undoChangeStyleVal(Sid::pageHeight, o.pageHeight);
    base->undoChangeStyleVal(Sid::pagePrintableWidth, std::max(0.5, o.pageWidth - 2 * o.marginLeftRight));
    base->undoChangeStyleVal(Sid::pageEvenLeftMargin, o.marginLeftRight);
    base->undoChangeStyleVal(Sid::pageOddLeftMargin, o.marginLeftRight);
    base->undoChangeStyleVal(Sid::pageEvenTopMargin, o.marginTop);
    base->undoChangeStyleVal(Sid::pageOddTopMargin, o.marginTop);
    base->undoChangeStyleVal(Sid::pageEvenBottomMargin, o.marginBottom);
    base->undoChangeStyleVal(Sid::pageOddBottomMargin, o.marginBottom);
    base->undoChangeStyleVal(Sid::pageTwosided, false);
    base->undoChangeStyleVal(Sid::enableIndentationOnFirstSystem, false);
    base->undoChangeStyleVal(Sid::createMultiMeasureRests, false);

    if (o.slideSpacing) {
        base->undoChangeStyleVal(Sid::staffDistance, Spatium(12.5));
        base->undoChangeStyleVal(Sid::akkoladeDistance, Spatium(9.5));
        base->undoChangeStyleVal(Sid::minSystemDistance, Spatium(4.0));
        base->undoChangeStyleVal(Sid::maxSystemDistance, Spatium(7.5));
        base->undoChangeStyleVal(Sid::lyricsMinTopDistance, Spatium(2.5));
        // larger slide lyrics need a clear gap between words, which also spreads the music out
        base->undoChangeStyleVal(Sid::lyricsMinDistance, Spatium(1.5));
    }
    if (o.spatiumMM > 0.0) {
        base->undoChangeStyleVal(Sid::spatium, o.spatiumMM * DPMM);
    }
    if (o.hidePageNumbersHeadersFooters) {
        base->undoChangeStyleVal(Sid::showPageNumber, false);
        base->undoChangeStyleVal(Sid::showHeader, false);
        base->undoChangeStyleVal(Sid::showFooter, false);
    }
    if (o.lyricsFontSize > 0.0) {
        base->undoChangeStyleVal(Sid::lyricsOddFontSize, o.lyricsFontSize);
        base->undoChangeStyleVal(Sid::lyricsEvenFontSize, o.lyricsFontSize);
    }
    base->undoChangeStyleVal(Sid::lyricsJustifyWords, o.justifyLyrics);
    base->undoChangeStyleVal(Sid::lyricsLinesPerVerse, 1);   // one verse line per slide: no verse braces
    base->undoChangeStyleVal(Sid::onlyManualSystemBreaks, o.onlyManualSystemBreaks);
    if (o.melismaDotDiameter > 0.0) {
        base->undoChangeStyleVal(Sid::lyricsMelismaDotDiameter, Spatium(o.melismaDotDiameter));
    }
    if (o.lyricsBold) {
        base->undoChangeStyleVal(Sid::lyricsOddFontStyle, int(FontStyle::Bold));
        base->undoChangeStyleVal(Sid::lyricsEvenFontStyle, int(FontStyle::Bold));
    }

    // manual lyric nudges made for the page layout don't fit the slide layout: let the
    // automatic placement (and word reflow) handle them
    for (Segment* s = base->firstSegment(SegmentType::ChordRest); s; s = s->next1(SegmentType::ChordRest)) {
        for (EngravingItem* e : s->elist()) {
            if (!e || !e->isChordRest()) {
                continue;
            }
            for (Lyrics* l : toChordRest(e)->lyrics()) {
                if (l->propertyFlags(Pid::OFFSET) == PropertyFlags::UNSTYLED) {
                    l->undoResetProperty(Pid::OFFSET);
                }
                if (!l->autoplace()) {
                    l->undoChangeProperty(Pid::AUTOPLACE, true);
                }
            }
        }
    }

    base->endCmd();
    base->setLayoutAll();
    base->doLayout();

    //
    // 6. barline at the end of each verse: double before the next verse or the chorus,
    //    final when there is no chorus (needs the barlines created by the layout)
    //
    base->startCmd(TranslatableString::untranslatable("Prepare slides"));
    const BarLineType verseEndType = hasChorus ? BarLineType::DOUBLE : BarLineType::END;
    for (int k = 0; k < verses; ++k) {
        const Fraction copyEnd = startTick + verseLen * (k + 1);
        Measure* next = base->tick2measure(copyEnd);
        Measure* last = (next && next->tick() == copyEnd) ? next->prevMeasure() : base->lastMeasure();
        if (!last) {
            continue;
        }
        if (BarLine* bl = const_cast<BarLine*>(last->endBarLine())) {
            if (bl->barLineType() != verseEndType) {
                base->undoChangeBarLineType(bl, verseEndType, /*allStaves*/ true);
            }
        }
    }
    base->endCmd();
    base->doLayout();

    base->setMetaTag(SLIDES_FORMAT_TAG, u"1");
    base->setMetaTag(SLIDES_TITLE_TAG, title);
    base->setMetaTag(SLIDES_COMPOSER_TAG, composer);
    base->setMetaTag(SLIDES_LYRICIST_TAG, lyricist);
    updateSlidesInfo(base);
    return base;
}

bool saveAsMscz(MasterScore* score, const muse::io::path_t& path)
{
    muse::io::Buffer buffer;
    MscWriter::Params params;
    params.filePath = path;
    params.mode = MscIoMode::Zip;
    params.device = &buffer;

    bool ok = false;
    {
        MscWriter writer(params);
        if (writer.open()) {
            MscSaver saver(score->iocContext());
            ok = saver.writeMscz(score, writer, /*createThumbnail*/ false);
            writer.close();
            ok = ok && !writer.hasError();
        }
    }
    if (!ok) {
        return false;
    }
    return bool(muse::io::File::writeFile(path, buffer.data()));
}
}

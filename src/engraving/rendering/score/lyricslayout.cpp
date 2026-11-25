/*
 * SPDX-License-Identifier: GPL-3.0-only
 * MuseScore-Studio-CLA-applies
 *
 * MuseScore Studio
 * Music Composition & Notation
 *
 * Copyright (C) 2023 MuseScore Limited and others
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
#include "lyricslayout.h"

#include "dom/factory.h"
#include "dom/masterscore.h"
#include "dom/repeatlist.h"
#include "style/styledef.h"

#include "dom/chord.h"
#include "dom/chordrest.h"
#include "dom/note.h"
#include "dom/lyrics.h"
#include "dom/measure.h"
#include "dom/score.h"
#include "dom/segment.h"
#include "dom/stafftype.h"
#include "dom/system.h"

#include "tlayout.h"
#include "textlayout.h"
#include "autoplace.h"

using namespace mu;
using namespace mu::engraving;
using namespace mu::engraving::rendering::score;

void LyricsLayout::layout(Lyrics* item, LayoutContext& ctx)
{
    if (!item->explicitParent()) {   // palette & clone trick
        item->setPos(PointF());
        TextLayout::layoutBaseTextBase1(item, ctx);
        return;
    }

    Lyrics::LayoutData* ldata = item->mutldata();

    //
    // parse leading verse number and/or punctuation, so we can factor it into layout separately
    //
    bool hasNumber = false;   // _verseNumber;

    // find:
    // 1) string of numbers and non-word characters at start of syllable
    // 2) at least one other character (indicating start of actual lyric)
    // 3) string of non-word characters at end of syllable
    //QRegularExpression leadingPattern("(^[\\d\\W]+)([^\\d\\W]+)");

    const String text = item->plainText();
    String leading;
    String trailing;

    if (ctx.conf().styleB(Sid::lyricsAlignVerseNumber)) {
        size_t leadingIdx = 0;
        for (size_t i = 0; i < text.size(); ++i) {
            Char ch = text.at(i);
            if (ch.isLetter()) {
                leadingIdx = i;
                break;
            }
        }

        if (leadingIdx != 0) {
            leading = text.mid(0, leadingIdx);
        }

        size_t trailingIdx = text.size() - 1;
        for (int i = static_cast<int>(text.size() - 1); i >= 0; --i) {
            Char ch = text.at(i);
            if (ch.isLetter()) {
                trailingIdx = i;
                break;
            }
        }

        if (trailingIdx != text.size() - 1) {
            trailing = text.mid(trailingIdx + 1);
        }

        if (!leading.isEmpty() && leading.at(0).isDigit()) {
            hasNumber = true;
        }
    }

    createOrRemoveLyricsLine(item, ctx);

    if (item->isMelisma() || hasNumber) {
        // use the melisma style alignment setting
        if (item->isStyled(Pid::POSITION)) {
            if (ctx.conf().styleB(Sid::lyricsCenterDashedSyllables) && !(item->separator() && item->separator()->isEndMelisma())) {
                item->setPosition(AlignH::HCENTER);
            } else {
                item->setPosition(ctx.conf().styleV(Sid::lyricsMelismaAlign).value<Align>().horizontal);
            }
        }
    } else {
        // use the text style alignment setting
        if (item->isStyled(Pid::POSITION)) {
            item->setPosition(item->propertyDefault(Pid::POSITION).value<AlignH>());
        }
    }

    PointF o(item->propertyDefault(Pid::OFFSET).value<PointF>());

    // Negate ChordRest offset
    ChordRest* cr = item->chordRest();
    double x = o.x() - cr->x();

    TextLayout::layoutBaseTextBase1(item, ctx);
    TextLayout::computeTextHighResShape(item, ldata);

    double centerAdjust = 0.0;
    double leftAdjust   = 0.0;

    if (ctx.conf().styleB(Sid::lyricsAlignVerseNumber)) {
        // Calculate leading and trailing parts widths. Lyrics
        // should have text layout to be able to do it correctly.
        DO_ASSERT(ldata->blocks.size() != 0);
        if (!leading.isEmpty() || !trailing.isEmpty()) {
//                   LOGD("create leading, trailing <%s> -- <%s><%s>", muPrintable(text), muPrintable(leading), muPrintable(trailing));
            const TextBlock& tb = ldata->blocks.at(0);

            const double leadingWidth = tb.xpos(leading.size(), item) - tb.boundingRect().x();
            const size_t trailingPos = text.size() - trailing.size();
            const double trailingWidth = tb.boundingRect().right() - tb.xpos(trailingPos, item);

            leftAdjust = leadingWidth;
            centerAdjust = leadingWidth - trailingWidth;
        }
    }

    if (item->position() == AlignH::HCENTER) {
        //
        // center under notehead, not origin
        // however, lyrics that are melismas or have verse numbers will be forced to left alignment
        //
        // center under note head
        x += -centerAdjust * 0.5;
    } else if (item->position() == AlignH::LEFT) {
        // even for left aligned syllables, ignore leading verse numbers and/or punctuation
        x -= leftAdjust;
    }

    ldata->setPosX(x);
    item->setJustifyShift(0.0);

    if (item->ticks().isNotZero()) {
        // set melisma end
        ChordRest* ecr = ctx.mutDom().findCR(item->endTick(), item->track());
        if (ecr) {
            ecr->setMelismaEnd(true);
        }
    }
}

void LyricsLayout::layout(LyricsLine* item)
{
    if (item->isDash()) {    // dash(es)
        item->setNextLyrics(searchNextLyrics(item->lyrics()->segment(),
                                             item->staffIdx(),
                                             item->lyrics()->verse(),
                                             item->lyrics()->placement()
                                             ));
        item->setTrack2(item->nextLyrics() ? item->nextLyrics()->track() : item->track());

        Fraction endTick = item->tick();
        const Measure* lyricsMeasure = item->lyrics()->segment()->measure();
        const Segment* endCRSeg = lyricsMeasure ? lyricsMeasure->last(SegmentType::ChordRest) : nullptr;

        const ChordRest* endCR = nullptr;
        if (endCRSeg && !endCRSeg->empty()) {
            for (EngravingItem* cr : endCRSeg->elist()) {
                if (cr && cr->isChordRest()) {
                    endCR = toChordRest(cr);
                    break;
                }
            }
        }

        if (item->nextLyrics()) {
            endTick = item->nextLyrics()->tick();
        } else if (endCR && endCR->hasFollowingJumpItem()) {
            endTick = endCR->tick();
        }

        item->setTick2(endTick);
    }
}

void LyricsLayout::layout(LyricsLineSegment* item, LayoutContext& ctx)
{
    UNUSED(ctx);

    assert(item->isPartialLyricsLineSegment() || item->lyrics());

    LyricsLineSegment::LayoutData* ldata = item->mutldata();
    ldata->clearDashes();

    if (item->lyricsLine()->isEndMelisma()) {
        layoutMelismaLine(item);
    } else {
        layoutDashes(item);
    }

    double halfLineWidth = item->absoluteFromSpatium(item->lineWidth());
    RectF rect(PointF(), item->pos2());
    rect.adjust(0.0, -halfLineWidth, 0.0, halfLineWidth);

    ldata->setShape(Shape(rect, item));
}

void LyricsLayout::layoutMelismaLine(LyricsLineSegment* item)
{
    const bool isPartialLyricsLine = item->isPartialLyricsLineSegment();
    LyricsLine* lyricsLine = item->lyricsLine();
    Lyrics* startLyrics = lyricsLine->lyrics();

    System* system = item->system();
    if (!system) {
        return;
    }
    const MStyle& style = item->style();

    double startX = lyricsLineStartX(item);
    double endX = lyricsLineEndX(item);

    double tolerance = 0.05 * item->spatium();
    if (endX - startX < style.styleMM(Sid::lyricsMelismaMinLength) - tolerance) {
        const Fraction ticks = isPartialLyricsLine ? lyricsLine->ticks() : startLyrics->ticks();
        if (style.styleB(Sid::lyricsMelismaForce) || ticks == Lyrics::TEMP_MELISMA_TICKS) {
            endX = startX + style.styleMM(Sid::lyricsMelismaMinLength);
        } else {
            endX = startX;
        }
    }

    adjustLyricsLineYOffset(item);

    item->mutldata()->setPosX(startX);
    item->setPos2(PointF(endX - startX, 0.0));

    item->mutldata()->addDash(LineF(PointF(), item->pos2()));
}

void LyricsLayout::layoutDashes(LyricsLineSegment* item)
{
    const bool isPartialLyricsLine = item->isPartialLyricsLineSegment();
    LyricsLine* lyricsLine = item->lyricsLine();

    ChordRest* endCR = lyricsLine->endElement()
                       && lyricsLine->endElement()->isChordRest() ? toChordRest(lyricsLine->endElement()) : nullptr;
    Lyrics* endLyrics = nullptr;
    if (endCR) {
        for (Lyrics* lyr : endCR->lyrics()) {
            if (lyr->verse() == item->verse()) {
                endLyrics = lyr;
                break;
            }
        }
    }

    // When the end element is a timetick segment rather than a chordrest, the start element should be a chord with a following repeat
    ChordRest* startCR = lyricsLine->startElement()
                         && lyricsLine->startElement()->isChordRest() ? toChordRest(lyricsLine->startElement()) : nullptr;
    bool hasFollowingJump = endCR ? endCR->hasFollowingJumpItem() : (startCR ? startCR->hasFollowingJumpItem() : false);

    if (!endLyrics && !isPartialLyricsLine && !hasFollowingJump) {
        return;
    }

    System* system = item->system();
    if (!system) {
        return;
    }
    const MStyle& style = item->style();

    double startX = lyricsLineStartX(item);
    double endX = 0.0;
    if (endCR) {
        endX = lyricsLineEndX(item, endLyrics);
    } else {
        endX = startCR ? startCR->measure()->endingXForOpenEndedLines() : endX;
    }

    adjustLyricsLineYOffset(item, endLyrics);

    item->mutldata()->setPosX(startX);
    item->setPos2(PointF(endX - startX, 0.0));

    bool isDashOnFirstSyllable = lyricsLine->tick2() == system->firstMeasure()->tick();
    const double userStart = startX + item->offset().x();
    const double userEnd = endX + item->userOff2().x();
    double curLength = userEnd - userStart;
    double dashMinLength = style.styleMM(Sid::lyricsDashMinLength);
    bool firstAndLastGapAreHalf = style.styleB(Sid::lyricsDashFirstAndLastGapAreHalf);
    bool forceDash = style.styleB(Sid::lyricsDashForce)
                     || (style.styleB(Sid::lyricsShowDashIfSyllableOnFirstNote) && isDashOnFirstSyllable);
    double maxDashDistance = style.styleMM(Sid::lyricsDashMaxDistance);
    int dashCount = firstAndLastGapAreHalf && curLength > maxDashDistance ? std::ceil(curLength / maxDashDistance)
                    : std::floor(curLength / maxDashDistance);

    if (curLength > dashMinLength || forceDash) {
        dashCount = std::max(dashCount, 1);
    }

    if (style.styleB(Sid::lyricsLimitDashCount)) {
        dashCount = std::min(dashCount, style.styleI(Sid::lyricsMaxDashCount));
    }

    if (curLength < dashMinLength && dashCount > 0) {
        double diff = dashMinLength - curLength;
        if (isDashOnFirstSyllable) {
            startX -= diff;
        } else {
            startX -= 0.5 * diff;
            endX += 0.5 * diff;
        }
        item->mutldata()->setPosX(startX);
        item->setPos2(PointF(endX - startX, 0.0));
        curLength = endX - startX;
    }

    double dashWidth = std::min(curLength, style.styleMM(Sid::lyricsDashMaxLength).val());

    LyricsDashSystemStart lyricsDashSystemStart = style.styleV(Sid::lyricsDashPosAtStartOfSystem).value<LyricsDashSystemStart>();
    bool dashesLeftAligned = lyricsDashSystemStart != LyricsDashSystemStart::STANDARD && !item->isSingleBeginType();
    double dashDist = curLength / (dashesLeftAligned || firstAndLastGapAreHalf ? dashCount : dashCount + 1);
    double xDash = 0.0;
    if (dashesLeftAligned) {
        for (int i = 0; i < dashCount; ++i) {
            item->mutldata()->addDash(LineF(PointF(xDash, 0.0), PointF(xDash + dashWidth, 0.0)));
            xDash += dashDist;
        }
    } else {
        for (int i = 0; i < dashCount; ++i) {
            if (firstAndLastGapAreHalf && i == 0) {
                xDash += 0.5 * dashDist;
            } else {
                xDash += dashDist;
            }
            item->mutldata()->addDash(LineF(PointF(xDash - 0.5 * dashWidth, 0.0), PointF(xDash + 0.5 * dashWidth, 0.0)));
        }
    }
}

Lyrics* LyricsLayout::findNextLyrics(const ChordRest* endChordRest, int verseNumber)
{
    if (!endChordRest) {
        return nullptr;
    }
    for (Segment* segment = endChordRest->segment()->next1(SegmentType::ChordRest); segment;
         segment = segment->next1(SegmentType::ChordRest)) {
        if (!segment->element(endChordRest->track())) {
            continue;
        }
        ChordRest* nextCR = toChordRest(segment->element(endChordRest->track()));
        for (Lyrics* lyr : nextCR->lyrics()) {
            if (lyr->verse() == verseNumber) {
                return lyr;
            }
        }
    }

    return nullptr;
}

void LyricsLayout::createOrRemoveLyricsLine(Lyrics* item, LayoutContext& ctx)
{
    if (item->needRemoveInvalidSegments()) {
        item->removeInvalidSegments();
    }

    auto isEndMelisma = [item]() {
        return item->ticks().isNotZero();
    };

    Fraction lyricsLineTicks = Lyrics::TEMP_MELISMA_TICKS;

    // Update the end tick
    if (isEndMelisma()) {
        const track_idx_t track = item->track();

        const Segment* const startSegment = item->segment();
        const Fraction startTick = startSegment->tick();

        // if lyrics has a temporary one-chord melisma, interpret as 0 ticks (just its own chord)
        Fraction itemEndTick = item->ticks() == Lyrics::TEMP_MELISMA_TICKS ? startTick : item->endTick();
        Fraction endTick = itemEndTick;

        const Segment* endSegment = startSegment;
        while (endSegment && endSegment->tick() < endTick) {
            endSegment = endSegment->nextCR(track, true);
        }
        if (!endSegment) {
            // user probably deleted measures at end of score, leaving this melisma too long
            // set endSegment to last segment and reset lyricsEndTick to trigger FIXUP code below
            endSegment = ctx.dom().lastSegment();
            endTick = Fraction(-1, 1);
        }

        EngravingItem* endSegmentElement = endSegment->element(track);
        if (endSegment->tick() == endTick && endSegmentElement && endSegmentElement->isChord()) {
            // everything is OK if we have reached a chord at right tick on right track
            // advance to next CR after duration of note, or last segment if no next CR
            const Segment* endChordSeg = endSegment;
            const Chord* endChord = toChord(endSegmentElement);

            endSegment = endChordSeg->nextCR(track, false);

            if (!endSegment || endSegment->tick() > endChord->endTick()) {
                endSegment = endChordSeg;
                while (endSegment && endSegment->tick() < endChord->endTick()) {
                    endSegment = endSegment->nextCR(muse::nidx, true);
                }
            }
        } else {
            // FIXUP - lyrics tick count not valid
            // this happens if edits to score have removed the original end segment
            // so let's fix it here
            // endSegment is already pointing to segment past endTick (or to last segment)
            // we should shorten the lyrics tick count to make this work
            const Segment* ns = endSegment;
            const Segment* ps = endSegment->prev1(SegmentType::ChordRest);
            while (ps && ps != startSegment) {
                EngravingItem* pe = ps->element(track);
                // we're looking for an actual chord on this track
                if (pe && pe->isChord()) {
                    break;
                }
                endSegment = ps;
                ps = ps->prev1(SegmentType::ChordRest);
            }

            if (!ps || ps == startSegment) {
                // either there is no valid previous CR, or the previous CR is the one the lyric starts on
                // we don't want to make the melisma longer arbitrarily, but there is a possibility that the next
                // CR won't extend the melisma, so let's check it
                ps = ns;
                endSegment = ps->nextCR(track, false);
                EngravingItem* e = endSegment ? endSegment->element(track) : nullptr;

                // check to make sure we have a chord
                if (!e || !e->isChord() || ps->tick() > itemEndTick) {
                    // nope, nothing to do but set ticks to 0
                    // this will result in no melisma
                    item->undoChangeProperty(Pid::LYRIC_TICKS, Fraction::fromTicks(0));
                } else {
                    item->undoChangeProperty(Pid::LYRIC_TICKS, ps->tick() - startTick);
                }
            } else {
                item->undoChangeProperty(Pid::LYRIC_TICKS, ps->tick() - startTick);
            }
        }

        if (endSegment) {
            // Lyrics::_ticks points to the beginning of the last spanned segment,
            // but the line shall include it:
            // include the duration of this last segment in the melisma duration
            lyricsLineTicks = endSegment->tick() - startTick;
        } else {
            lyricsLineTicks = item->score()->endTick() - startTick;
        }
    }

    ChordRest* cr = item->chordRest();

    if (isEndMelisma() || item->syllabic() == LyricsSyllabic::BEGIN || item->syllabic() == LyricsSyllabic::MIDDLE) {
        if (!item->separator()) {
            LyricsLine* separator = Factory::createLyricsLine(ctx.mutDom().dummyParent());
            separator->setTick(cr->tick());
            separator->setVisible(item->visible());
            item->setSeparator(separator);
            ctx.mutDom().addUnmanagedSpanner(item->separator());
        }
        item->separator()->setParent(item);
        item->separator()->setTick(cr->tick());
        item->separator()->setTicks(lyricsLineTicks);
        item->separator()->setTrack(item->track());
        item->separator()->setTrack2(item->track());
        item->separator()->styleChanged();
    } else {
        if (item->separator()) {
            item->separator()->removeUnmanaged();
            delete item->separator();
            item->setSeparator(nullptr);
        }
    }
}

//---------------------------------------------------------
//   justifyWords
//    Optional (Sid::lyricsJustifyWords): evens out the gaps between consecutive lyric words
//    of a verse by shifting whole words horizontally. Notes are never moved. Each word
//    may move at most Sid::lyricsJustifyMaxShift, and only so far that every syllable still
//    covers its notehead. Each step equalises a word's left and right gap, so the smallest
//    gap never shrinks and no new collisions are introduced. Words are only balanced
//    against neighbours on directly consecutive notes; rests, notes without lyrics and
//    melismas act as fixed boundaries.
//---------------------------------------------------------

void LyricsLayout::justifyWords(System* system, LayoutContext& ctx)
{
    if (!ctx.conf().styleB(Sid::lyricsJustifyWords)) {
        return;
    }

    struct VerseKey {
        staff_idx_t staff;
        int verse;
        bool above;
        bool operator<(const VerseKey& o) const
        {
            return std::tie(staff, verse, above) < std::tie(o.staff, o.verse, o.above);
        }
    };
    std::map<VerseKey, std::vector<Lyrics*> > verses;

    for (MeasureBase* mb : system->measures()) {
        if (!mb->isMeasure()) {
            continue;
        }
        for (Segment& segment : toMeasure(mb)->segments()) {
            if (!segment.isChordRestType()) {
                continue;
            }
            for (EngravingItem* element : segment.elist()) {
                if (!element || !element->isChordRest()) {
                    continue;
                }
                const Staff* staff = element->staff();
                if (staff && !staff->show()) {
                    continue;
                }
                for (Lyrics* lyrics : toChordRest(element)->lyrics()) {
                    if (lyrics->autoplace() && lyrics->visible() && !lyrics->plainText().isEmpty()) {
                        verses[{ element->staffIdx(), lyrics->verse(), lyrics->placeAbove() }].push_back(lyrics);
                    }
                }
            }
        }
    }

    // The leftmost lyric of each verse on the system is aligned with the other verses (left edges),
    // instead of each being centered on the note and staggered
    struct LineKey {
        staff_idx_t staff;
        bool above;
        bool operator<(const LineKey& o) const { return std::tie(staff, above) < std::tie(o.staff, o.above); }
    };
    auto leftEdge = [](const Lyrics* l) {
        return l->pageX() - l->justifyShift() + l->ldata()->bbox().left();
    };
    std::map<LineKey, std::pair<Fraction, double> > firstOnLine;   // earliest first-lyric tick, leftmost edge there
    for (const auto& [key, lyrics] : verses) {
        const Lyrics* first = lyrics.front();
        auto [it, inserted] = firstOnLine.insert({ { key.staff, key.above }, { first->tick(), leftEdge(first) } });
        if (!inserted) {
            if (first->tick() < it->second.first) {
                it->second = { first->tick(), leftEdge(first) };
            } else if (first->tick() == it->second.first) {
                it->second.second = std::min(it->second.second, leftEdge(first));
            }
        }
    }

    for (auto& [key, lyrics] : verses) {
        double firstShift = 0.0;
        const auto& [tick, left] = firstOnLine.at({ key.staff, key.above });
        if (lyrics.front()->tick() == tick) {
            firstShift = left - leftEdge(lyrics.front());
        }
        justifyWords(lyrics, ctx, firstShift);
    }
}

void LyricsLayout::justifyWords(const std::vector<Lyrics*>& lyrics, LayoutContext& ctx, double firstShift)
{
    struct Word {
        std::vector<Lyrics*> syllables;
        double left = 0.0;
        double right = 0.0;
        double minShift = 0.0;
        double maxShift = 0.0;
        double shift = 0.0;
        Fraction startTick;
        Fraction endTick;     // end of the last note the word occupies (incl. melisma)
        bool fixed = false;
    };

    const double maxShift = ctx.conf().styleMM(Sid::lyricsJustifyMaxShift);

    // build words in time order
    std::vector<Word> words;
    for (Lyrics* l : lyrics) {
        const bool startsWord = words.empty()
                                || words.back().syllables.back()->syllabic() == LyricsSyllabic::SINGLE
                                || words.back().syllables.back()->syllabic() == LyricsSyllabic::END
                                || l->syllabic() == LyricsSyllabic::SINGLE
                                || l->syllabic() == LyricsSyllabic::BEGIN;
        if (startsWord) {
            words.emplace_back();
        }
        words.back().syllables.push_back(l);
    }

    for (Word& w : words) {
        w.left = DBL_MAX;
        w.right = -DBL_MAX;
        w.minShift = -maxShift;
        w.maxShift = maxShift;
        w.startTick = w.syllables.front()->chordRest()->tick();
        w.endTick = w.startTick;

        for (Lyrics* l : w.syllables) {
            const ChordRest* cr = l->chordRest();
            const RectF bbox = l->ldata()->bbox();
            const double x = l->pageX() - l->justifyShift();   // position without an earlier justification
            const double left = x + bbox.left();
            const double right = x + bbox.right();
            w.left = std::min(w.left, left);
            w.right = std::max(w.right, right);
            w.endTick = std::max(w.endTick, cr->endTick());

            if (l->ticks().isNotZero() || l->isMelisma()) {
                // melisma lines run to a fixed note; keep such words where they are
                w.fixed = true;
                w.endTick = std::max(w.endTick, l->endTick());
            }

            // keep the syllable over its notehead
            double anchor = cr->pageX();
            double headHalf = 0.0;
            if (cr->isChord()) {
                const Note* n = toChord(cr)->upNote();
                headHalf = n->headWidth() * 0.5;
                anchor = n->pageX() + headHalf;
            } else {
                const RectF crBox = cr->ldata()->bbox();
                anchor += crBox.center().x();
                headHalf = crBox.width() * 0.5;
            }
            const double margin = std::min(headHalf, (right - left) * 0.5);
            double lo = anchor + margin - right;   // shift that puts the anchor at the syllable's right margin
            double hi = anchor - margin - left;    // ... at its left margin
            lo = std::min(lo, 0.0);
            hi = std::max(hi, 0.0);
            w.minShift = std::max(w.minShift, lo);
            w.maxShift = std::min(w.maxShift, hi);
        }
        if (w.minShift > w.maxShift) {
            w.minShift = w.maxShift = 0.0;
        }
    }

    // two words are neighbours only if the second starts on the note right after the first ends
    auto connected = [&words](size_t i) {
        return words[i].endTick == words[i + 1].startTick;
    };

    // the first word on the line is aligned with the other verses and stays there
    if (!words.empty()) {
        words.front().shift = firstShift;
        words.front().fixed = true;
    }

    for (int pass = 0; pass < 12 && maxShift > 0.0; ++pass) {
        bool changed = false;
        for (size_t i = 1; i + 1 < words.size(); ++i) {
            Word& w = words[i];
            if (w.fixed || !connected(i - 1) || !connected(i)) {
                continue;
            }
            const Word& prev = words[i - 1];
            const Word& next = words[i + 1];
            const double prevRight = prev.right + prev.shift;
            const double nextLeft = next.left + next.shift;
            double target = ((nextLeft + prevRight) - (w.left + w.right)) * 0.5;
            target = std::clamp(target, w.minShift, w.maxShift);
            if (std::abs(target - w.shift) > 0.01) {
                w.shift = target;
                changed = true;
            }
        }
        if (!changed) {
            break;
        }
    }

    for (const Word& w : words) {
        for (Lyrics* l : w.syllables) {
            Lyrics::LayoutData* ldata = l->mutldata();
            ldata->setPosX(ldata->pos().x() - l->justifyShift() + w.shift);
            l->setJustifyShift(w.shift);
        }
    }
}

void LyricsLayout::computeVerticalPositions(System* system, LayoutContext& ctx)
{
    staff_idx_t nStaves = system->score()->nstaves();

    std::vector<staff_idx_t> visibleStaves;
    visibleStaves.reserve(system->staves().size());

    for (staff_idx_t staffIdx = 0; staffIdx < nStaves; ++staffIdx) {
        if (system->staff(staffIdx)->show()) {
            computeVerticalPositions(staffIdx, system, ctx);
        }
    }
}

void LyricsLayout::computeVerticalPositions(staff_idx_t staffIdx, System* system, LayoutContext& ctx)
{
    LyricsVersesMap lyricsVersesAbove;
    LyricsVersesMap lyricsVersesBelow;

    collectLyricsVerses(staffIdx, system, lyricsVersesAbove, lyricsVersesBelow);

    setDefaultPositions(staffIdx, lyricsVersesAbove, lyricsVersesBelow, ctx);

    checkCollisionsWithStaffElements(system, staffIdx, ctx, lyricsVersesAbove, lyricsVersesBelow);

    addToSkyline(system, staffIdx, ctx, lyricsVersesAbove, lyricsVersesBelow);
}

void LyricsLayout::collectLyricsVerses(staff_idx_t staffIdx, System* system, LyricsVersesMap& lyricsVersesAbove,
                                       LyricsVersesMap& lyricsVersesBelow)
{
    track_idx_t startTrack = staffIdx * VOICES;
    track_idx_t endTrack = startTrack + VOICES;

    for (MeasureBase* mb : system->measures()) {
        if (!mb->isMeasure()) {
            continue;
        }
        for (Segment& segment : toMeasure(mb)->segments()) {
            if (!segment.isChordRestType()) {
                continue;
            }
            for (track_idx_t track = startTrack; track < endTrack; ++track) {
                EngravingItem* element = segment.element(track);
                if (!element) {
                    continue;
                }
                for (Lyrics* lyrics : toChordRest(element)->lyrics()) {
                    int verse = lyrics->verse();
                    if (lyrics->placeAbove()) {
                        lyricsVersesAbove[verse].addLyrics(lyrics);
                    } else {
                        lyricsVersesBelow[verse].addLyrics(lyrics);
                    }
                }
            }
        }
    }

    for (SpannerSegment* spannerSegment : system->spannerSegments()) {
        if (spannerSegment->staffIdx() == staffIdx && spannerSegment->isLyricsLineSegment()) {
            if (muse::RealIsNull(spannerSegment->pos2().x())) {
                continue;
            }
            LyricsLineSegment* lyricsLineSegment = toLyricsLineSegment(spannerSegment);
            int verse = lyricsLineSegment->verse();
            if (lyricsLineSegment->lyricsPlaceAbove()) {
                lyricsVersesAbove[verse].addLine(lyricsLineSegment);
            } else {
                lyricsVersesBelow[verse].addLine(lyricsLineSegment);
            }
        }
    }
}

void LyricsLayout::setDefaultPositions(staff_idx_t staffIdx, const LyricsVersesMap& lyricsVersesAbove,
                                       const LyricsVersesMap& lyricsVersesBelow,
                                       LayoutContext& ctx)
{
    double staffHeight = ctx.dom().staff(staffIdx)->staffHeight();
    double lyricsLineHeightFactor = ctx.conf().styleD(Sid::lyricsLineHeight);

    int maxVerseAbove = !lyricsVersesAbove.empty() ? lyricsVersesAbove.crbegin()->first : 0;
    for (auto& pair : lyricsVersesAbove) {
        int verse = pair.first;
        const LyricsVerse& lyricsVerse = pair.second;
        for (Lyrics* lyrics : lyricsVerse.lyrics()) {
            double y = -(maxVerseAbove - verse) * lyrics->lineSpacing() * lyricsLineHeightFactor;
            lyrics->setYRelativeToStaff(y);
        }
        for (LyricsLineSegment* lyricsLineSegment : lyricsVerse.lines()) {
            double y = -(maxVerseAbove - verse) * lyricsLineSegment->lineSpacing() * lyricsLineHeightFactor;
            lyricsLineSegment->move(PointF(0.0, y + lyricsLineSegment->baseLineShift()));
        }
    }

    for (auto& pair : lyricsVersesBelow) {
        int verse = pair.first;
        const LyricsVerse& lyricsVerse = pair.second;
        for (Lyrics* lyrics : lyricsVerse.lyrics()) {
            double y = staffHeight + verse * lyrics->lineSpacing() * lyricsLineHeightFactor;
            lyrics->setYRelativeToStaff(y);
        }
        for (LyricsLineSegment* lyricsLineSegment : lyricsVerse.lines()) {
            double y = staffHeight + verse * lyricsLineSegment->lineSpacing() * lyricsLineHeightFactor;
            lyricsLineSegment->move(PointF(0.0, y + lyricsLineSegment->baseLineShift()));
        }
    }
}

void LyricsLayout::checkCollisionsWithStaffElements(System* system, staff_idx_t staffIdx,  LayoutContext& ctx,
                                                    const LyricsVersesMap& lyricsVersesAbove,
                                                    const LyricsVersesMap& lyricsVersesBelow)
{
    SysStaff* systemStaff = system->staff(staffIdx);

    double lyricsMinDist = ctx.conf().styleMM(Sid::lyricsMinTopDistance);

    SkylineLine& staffSkylineNorth = systemStaff->skyline().north();
    SkylineLine& staffSkylineSouth = systemStaff->skyline().south();

    int maxVerseAbove = !lyricsVersesAbove.empty() ? lyricsVersesAbove.crbegin()->first : 0;
    int maxVerseBelow = !lyricsVersesBelow.empty() ? lyricsVersesBelow.crbegin()->first : 0;

    for (int verse = maxVerseAbove; verse >= 0; --verse) {
        if (lyricsVersesAbove.count(verse) == 0) {
            continue;
        }
        SkylineLine verseSkyline = createSkylineForVerse(verse, false, lyricsVersesAbove, system);
        double minDistance = -verseSkyline.minDistance(staffSkylineNorth);
        if (minDistance < lyricsMinDist) {
            double diff = lyricsMinDist - minDistance;
            moveThisVerseAndOuterOnes(verse, 0, true, -diff, lyricsVersesAbove);
        }
    }

    for (int verse = 0; verse <= maxVerseBelow; ++verse) {
        if (lyricsVersesBelow.count(verse) == 0) {
            continue;
        }
        SkylineLine verseSkyline = createSkylineForVerse(verse, true, lyricsVersesBelow, system);
        double minDistance = -staffSkylineSouth.minDistance(verseSkyline);
        if (minDistance < lyricsMinDist) {
            double diff = lyricsMinDist - minDistance;
            moveThisVerseAndOuterOnes(verse, maxVerseBelow, false, diff, lyricsVersesBelow);
        }
    }
}

SkylineLine LyricsLayout::createSkylineForVerse(int verse, bool north, const LyricsVersesMap& lyricsVerses, System* system)
{
    double systemX = system->pageX();

    SkylineLine lyricsSkyline(north);

    if (lyricsVerses.count(verse) > 0) {
        const LyricsVerse& lyricsVerse = lyricsVerses.at(verse);
        for (Lyrics* lyrics : lyricsVerse.lyrics()) {
            if (lyrics->addToSkyline()) {
                Shape lyricsShape = lyrics->highResShape().translated(PointF(lyrics->pageX() - systemX, lyrics->yRelativeToStaff()));
                lyricsSkyline.add(lyricsShape);
            }
        }
        for (LyricsLineSegment* lyricsLineSeg : lyricsVerse.lines()) {
            if (lyricsLineSeg->lyricsAddToSkyline()) {
                lyricsSkyline.add(lyricsLineSeg->shape().translate(lyricsLineSeg->pos()));
            }
        }
    }

    return lyricsSkyline;
}

void LyricsLayout::moveThisVerseAndOuterOnes(int verse, int lastVerse, bool above, double diff, const LyricsVersesMap& lyricsVerses)
{
    auto moveVerse = [&](int verse) {
        if (lyricsVerses.count(verse) > 0) {
            const LyricsVerse& lyricsVerse = lyricsVerses.at(verse);
            for (Lyrics* lyrics : lyricsVerse.lyrics()) {
                lyrics->move(PointF(0.0, diff));
            }
            for (LyricsLineSegment* lyricsLineSeg : lyricsVerse.lines()) {
                lyricsLineSeg->move(PointF(0.0, diff));
            }
        }
    };

    if (above) {
        for (int otherVerse = verse; otherVerse >= lastVerse; --otherVerse) {
            moveVerse(otherVerse);
        }
    } else {
        for (int otherVerse = verse; otherVerse <= lastVerse; ++otherVerse) {
            moveVerse(otherVerse);
        }
    }
}

void LyricsLayout::addToSkyline(System* system, staff_idx_t staffIdx, LayoutContext& ctx, const LyricsVersesMap& lyricsVersesAbove,
                                const LyricsVersesMap& lyricsVersesBelow)
{
    double systemX = system->pageX();
    // HACK: subtract minVerticalDistance here because it's added later during staff distance calculations. Needs a better solution.
    double lyricsVerticalPadding = ctx.conf().styleMM(Sid::lyricsMinBottomDistance) - ctx.conf().styleMM(Sid::minVerticalDistance);
    Skyline& skyline = system->staff(staffIdx)->skyline();
    for (auto& pair : lyricsVersesAbove) {
        const LyricsVerse& lyricsVerse = pair.second;
        for (Lyrics* lyrics : lyricsVerse.lyrics()) {
            if (lyrics->addToSkyline()) {
                Shape lyricsShape
                    = lyrics->highResShape().translated(PointF(lyrics->pageX() - systemX, lyrics->yRelativeToStaff()));
                skyline.north().add(lyricsShape.adjust(0.0, -lyricsVerticalPadding, 0.0, 0.0));
            }
        }
        for (LyricsLineSegment* lyricsLineSeg : lyricsVerse.lines()) {
            if (lyricsLineSeg->lyricsAddToSkyline()) {
                Shape lineShape = lyricsLineSeg->shape().translate(lyricsLineSeg->pos());
                skyline.north().add(lineShape.adjust(0.0, -lyricsVerticalPadding, 0.0, 0.0));
            }
        }
    }
    for (auto& pair : lyricsVersesBelow) {
        const LyricsVerse& lyricsVerse = pair.second;
        for (Lyrics* lyrics : lyricsVerse.lyrics()) {
            if (lyrics->addToSkyline()) {
                Shape lyricsShape
                    = lyrics->highResShape().translated(PointF(lyrics->pageX() - systemX, lyrics->yRelativeToStaff()));
                skyline.south().add(lyricsShape.adjust(0.0, 0.0, 0.0, lyricsVerticalPadding));
            }
        }
        for (LyricsLineSegment* lyricsLineSeg : lyricsVerse.lines()) {
            if (lyricsLineSeg->lyricsAddToSkyline()) {
                Shape lineShape = lyricsLineSeg->shape().translate(lyricsLineSeg->pos());
                skyline.south().add(lineShape.adjust(0.0, 0.0, 0.0, lyricsVerticalPadding));
            }
        }
    }
}

double LyricsLayout::lyricsLineStartX(const LyricsLineSegment* item)
{
    const System* system = item->system();
    const LyricsLine* lyricsLine = item->lyricsLine();
    const Lyrics* startLyrics = lyricsLine->lyrics();
    const MStyle& style = item->style();
    const bool melisma = lyricsLine->isEndMelisma();

    const LyricsDashSystemStart lyricsDashSystemStart = style.styleV(Sid::lyricsDashPosAtStartOfSystem).value<LyricsDashSystemStart>();
    const bool leading = melisma || (lyricsDashSystemStart != LyricsDashSystemStart::UNDER_FIRST_NOTE);

    // Full melisma or dashes at beginning of system
    if (!item->isSingleBeginType()) {
        return system->firstNoteRestSegmentX(leading);
    }

    // Partial melisma or dashes
    if (lyricsLine->isPartialLyricsLine()) {
        const Measure* measure = lyricsLine->findStartMeasure();
        return measure->firstNoteRestSegmentX(leading);
    }

    // Full melisma or dashes in middle of system
    const double pad = melisma ? style.styleMM(Sid::lyricsMelismaPad) : style.styleMM(Sid::lyricsDashPad);
    const double lyricsRightEdge = startLyrics->pageX() - system->pageX() + startLyrics->shape().right();
    return lyricsRightEdge + pad;
}

double LyricsLayout::lyricsLineEndX(const LyricsLineSegment* item, const Lyrics* endLyrics)
{
    const System* system = item->system();
    const LyricsLine* lyricsLine = item->lyricsLine();
    const ChordRest* endChordRest = toChordRest(lyricsLine->endElement());
    const double systemPageX = system->pageX();
    const MStyle& style = item->style();
    const bool melisma = lyricsLine->isEndMelisma();
    const bool hasFollowingJump = endChordRest->hasFollowingJumpItem();
    const bool hasPrecedingJump = endChordRest->hasPrecedingJumpItem();

    if (!melisma && !item->isPartialLyricsLineSegment() && !endLyrics && !hasFollowingJump) {
        return 0.0;
    }

    const bool dashesEndOfSystem = !melisma && lyricsLine->tick2() == system->endTick();

    // Full melisma or dashes at end of system
    if (!item->isSingleEndType() || dashesEndOfSystem || !lyricsLine->endElement()) {
        return system->endingXForOpenEndedLines();
    }

    // Partial dashes after a repeat
    if (!melisma && hasPrecedingJump && item->isPartialLyricsLineSegment()) {
        if (endLyrics) {
            const double lyricsLeftEdge = endLyrics->pageX() - systemPageX + endLyrics->ldata()->bbox().left();
            return lyricsLeftEdge - style.styleMM(Sid::lyricsDashPad);
        } else if (endChordRest->isChord()) {
            const Chord* endChord = toChord(endChordRest);
            const Note* note = endChord->up() ? endChord->downNote() : endChord->upNote();
            return note->pageX() - systemPageX + note->headWidth();
        }
    }

    // Full dashes or melisma before a repeat - possibly with a partial dash/repeat on the other side of the repeat
    if (endChordRest && hasFollowingJump && !lyricsLine->nextLyrics()) {
        Measure* endMeasure = lyricsLine->findEndMeasure();
        // check if there is a partial lyrics line in a following measure
        if (repeatHasPartialLyricLine(endMeasure) || endChordRest == lyricsLine->startElement()) {
            return endMeasure->endingXForOpenEndedLines();
        }
    }

    // Full or partial dashes in middle of system
    if (!melisma && endLyrics) {
        const double lyricsLeftEdge = endLyrics->pageX() - systemPageX + endLyrics->ldata()->bbox().left();
        return lyricsLeftEdge - style.styleMM(Sid::lyricsDashPad);
    }

    // Full or partial melisma in middle of system
    if (endChordRest->isChord()) {
        const Chord* endChord = toChord(endChordRest);
        const Note* note = endChord->up() ? endChord->downNote() : endChord->upNote();
        return note->pageX() - systemPageX + note->headWidth();
    }

    return endChordRest->pageX() - systemPageX + endChordRest->rightEdge();
}

void LyricsLayout::adjustLyricsLineYOffset(LyricsLineSegment* item, const Lyrics* endLyrics)
{
    const LyricsLine* lyricsLine = item->lyricsLine();
    ChordRest* endChordRest = lyricsLine->endElement()
                              && lyricsLine->endElement()->isChordRest() ? toChordRest(lyricsLine->endElement()) : nullptr;
    const Lyrics* startLyrics = lyricsLine->lyrics();
    const bool melisma = lyricsLine->isEndMelisma();

    LyricsLineSegment::LayoutData* ldata = item->mutldata();

    // Partial melisma or dashes
    if (lyricsLine->isPartialLyricsLine()) {
        Lyrics* nextLyrics = findNextLyrics(endChordRest, item->verse());
        if (nextLyrics) {
            ldata->setPosY(nextLyrics->offset().y());
        } else {
            PointF lyricsOffset = item->styleValue(Pid::OFFSET,
                                                   item->placeBelow() ? Sid::lyricsPosBelow : Sid::lyricsPosAbove).value<PointF>();
            ldata->setPosY(lyricsOffset.y());
        }
        return;
    }

    if (item->isSingleBeginType()) {
        ldata->setPosY(startLyrics->offset().y());
        return;
    }

    if (melisma || !endLyrics) {
        Lyrics* nextLyrics = findNextLyrics(endChordRest, item->verse());
        ldata->setPosY(nextLyrics ? nextLyrics->offset().y() : startLyrics->offset().y());
        return;
    }

    ldata->setPosY(endLyrics->offset().y());
}

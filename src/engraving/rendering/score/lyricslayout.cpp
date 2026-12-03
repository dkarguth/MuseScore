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

#include "draw/fontmetrics.h"

#include <map>
#include <set>

#include "tlayout.h"
#include "textlayout.h"
#include "autoplace.h"
#include "horizontalspacing.h"

using namespace mu;
using namespace mu::engraving;
using namespace mu::engraving::rendering::score;

void LyricsLayout::layout(Lyrics* item, LayoutContext& ctx, bool crowded)
{
    item->setCrowded(crowded); // (always laid out in its own font first: spacing doesn't depend on an earlier layout)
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
    item->clearVerseBraces();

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
//    Optional (Sid::lyricsJustifyWords): reflows the lyric words of each verse on a system
//    for readability. Notes are never moved, and were spaced without regard to the lyrics (only
//    the width of a measure as a whole takes them into account, see HorizontalSpacing);
//    whole words are shifted horizontally. Syllables of a word that would overlap are pushed
//    apart first.
//    For each verse line the shifts minimise
//      sum (shift / tolerance)^2                           words stay near their notes
//      + sum over gaps wider than the max word gap ...    wide gaps between words on
//                                                          consecutive notes are pulled in
//    subject to every gap between words being at least the min word gap (crammed words are
//    pushed apart, borrowing space from roomier parts of the line), and the line staying
//    inside the system. Words with a melisma line stay where they are if possible. The first lyric of
//    each verse on a system is left-aligned with the other verses. If the words at the start of
//    the system are too crowded, the verses start further left, below the clef and key signature.
//---------------------------------------------------------

//---------------------------------------------------------
//   applyCrowdedFont
//    A syllable closer to its neighbor in the verse than the least room between them
//    (plus Sid::lyricsCrowdedGap) is too crowded: both are laid out again in the crowded
//    lyrics font, if the style has one (e.g. a condensed font). Only those: not the line or
//    the verse. Judged on the lyrics in their own fonts, as laid out with the measures, so
//    the result doesn't depend on an earlier layout.
//---------------------------------------------------------

void LyricsLayout::applyCrowdedFont(System* system, LayoutContext& ctx)
{
    if (ctx.conf().styleSt(Sid::lyricsCrowdedFontFace).isEmpty()) {
        return;
    }
    const bool reflow = ctx.conf().styleB(Sid::lyricsJustifyWords);
    const double extra = ctx.conf().styleMM(Sid::lyricsCrowdedGap);
    const double minDistance = ctx.conf().styleMM(Sid::lyricsMinDistance);

    std::map<std::tuple<staff_idx_t, int, bool>, std::vector<Lyrics*> > verses;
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
                    if (lyrics->visible() && !lyrics->plainText().isEmpty()) {
                        verses[{ element->staffIdx(), lyrics->verse(), lyrics->placeAbove() }].push_back(lyrics);
                    }
                }
            }
        }
    }

    std::set<Lyrics*> crowded;
    for (const auto& [key, lyrics] : verses) {
        for (size_t i = 1; i < lyrics.size(); ++i) {
            const Lyrics* a = lyrics[i - 1];
            const Lyrics* b = lyrics[i];
            const double gap = (b->pageX() + b->ldata()->bbox().left()) - (a->pageX() + a->ldata()->bbox().right());
            double least = HorizontalSpacing::minReflowLyricsGap(a, b);
            const bool wordContinues = a->syllabic() == LyricsSyllabic::BEGIN || a->syllabic() == LyricsSyllabic::MIDDLE;
            if (!reflow && !wordContinues) {
                least = minDistance; // (between words, the notes are spaced for this much)
            }
            if (wordContinues) {
                // room for the hyphen, whether or not it is always shown
                least = std::max(least, ctx.conf().styleMM(Sid::lyricsDashMinLength).val() + 2 * ctx.conf().styleMM(Sid::lyricsDashPad).val());
            }
            // inside a word, only when there isn't room for its hyphen (the extra is for words)
            if (gap < least + (wordContinues ? 0.0 : extra)) {
                crowded.insert(lyrics[i - 1]);
                crowded.insert(lyrics[i]);
            }
        }
    }
    for (Lyrics* lyrics : crowded) {
        layout(lyrics, ctx, true);
    }
}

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

    double rightLimit = DBL_MAX;
    if (const Measure* last = system->lastMeasure()) {
        rightLimit = last->pageX() + last->width();
    }

    // not further left than the clefs
    const double leftLimit = system->pageX() + system->leftMargin() + ctx.conf().styleMM(Sid::clefLeftMargin);
    const Measure* firstMeasure = system->firstMeasure();
    const Segment* firstSegment = firstMeasure ? firstMeasure->first(SegmentType::ChordRest) : nullptr;

    std::map<LineKey, double> extraLeft;
    for (auto& [key, lyrics] : verses) {
        double firstLeft = leftEdge(lyrics.front());
        const LineKey lineKey { key.staff, key.above };
        const auto& [tick, left] = firstOnLine.at(lineKey);
        if (lyrics.front()->tick() != tick) {
            justifyWords(lyrics, ctx, firstLeft, rightLimit);
            continue;
        }
        firstLeft = std::max(left, leftLimit);
        const double needed = justifyWords(lyrics, ctx, firstLeft, rightLimit);
        if (lyrics.front()->segment() == firstSegment) {
            double& extra = extraLeft[lineKey];
            extra = std::max(extra, std::min(needed, firstLeft - leftLimit));
        }
    }

    // Words at the start of the system are too crowded: start all verses of the line further left
    for (auto& [key, lyrics] : verses) {
        const LineKey lineKey { key.staff, key.above };
        const auto& [tick, left] = firstOnLine.at(lineKey);
        auto it = extraLeft.find(lineKey);
        if (it != extraLeft.end() && it->second > 0.0 && lyrics.front()->tick() == tick) {
            justifyWords(lyrics, ctx, std::max(left, leftLimit) - it->second, rightLimit);
        }
    }
}

//---------------------------------------------------------
//   separateSyllables
//    Returns the smallest shifts (least squares) that leave room between the syllables of a
//    word. The notes aren't spaced for the lyrics, so wide syllables on short notes may overlap.
//---------------------------------------------------------

static std::vector<double> separateSyllables(const std::vector<Lyrics*>& syllables)
{
    // Subtracting the width before each syllable turns this into an isotonic regression, solved by
    // merging adjacent blocks that are out of order
    struct Block {
        double sum = 0.0;
        size_t count = 0;
        double mean() const { return sum / double(count); }
    };
    std::vector<Block> blocks;
    std::vector<double> lefts;
    std::vector<double> before;
    double width = 0.0;

    for (size_t i = 0; i < syllables.size(); ++i) {
        const Lyrics* l = syllables[i];
        const RectF bbox = l->ldata()->bbox();
        if (i > 0) {
            width += HorizontalSpacing::minReflowLyricsGap(syllables[i - 1], l);
        }
        lefts.push_back(l->pageX() - l->justifyShift() + bbox.left());
        before.push_back(width);
        width += bbox.width();

        blocks.push_back({ lefts.back() - before.back(), 1 });
        while (blocks.size() > 1 && blocks[blocks.size() - 2].mean() > blocks.back().mean()) {
            const Block last = blocks.back();
            blocks.pop_back();
            blocks.back().sum += last.sum;
            blocks.back().count += last.count;
        }
    }

    std::vector<double> offsets;
    for (const Block& block : blocks) {
        for (size_t i = 0; i < block.count; ++i) {
            const size_t idx = offsets.size();
            offsets.push_back(block.mean() + before[idx] - lefts[idx]);
        }
    }
    return offsets;
}

// Returns how much further left the line should start so that the words at its start don't have
// to be moved right by more than the tolerance (0 if it needn't)
double LyricsLayout::justifyWords(const std::vector<Lyrics*>& lyrics, LayoutContext& ctx, double firstLeft, double rightLimit)
{
    struct Word {
        std::vector<Lyrics*> syllables;
        std::vector<double> offsets;    // shift of each syllable within the word
        double left = 0.0;
        double right = 0.0;
        double shift = 0.0;
        Fraction startTick;
        Fraction endTick;     // end of the last note the word occupies (incl. melisma)
        bool fixed = false;
    };

    if (lyrics.empty()) {
        return 0.0;
    }

    // work in spatium units so the weights below are independent of the score size
    const double sp = ctx.conf().spatium();
    const double tolerance = std::max(double(ctx.conf().styleMM(Sid::lyricsJustifyMaxShift)) / sp, 0.05);
    const double maxWordGap = double(ctx.conf().styleMM(Sid::lyricsJustifyMaxWordGap)) / sp;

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
        w.startTick = w.syllables.front()->chordRest()->tick();
        w.endTick = w.startTick;
        w.offsets = separateSyllables(w.syllables);
        for (size_t i = 0; i < w.syllables.size(); ++i) {
            Lyrics* l = w.syllables[i];
            const RectF bbox = l->ldata()->bbox();
            const double x = l->pageX() - l->justifyShift() + w.offsets[i];   // position without an earlier justification
            w.left = std::min(w.left, (x + bbox.left()) / sp);
            w.right = std::max(w.right, (x + bbox.right()) / sp);
            w.endTick = std::max(w.endTick, l->chordRest()->endTick());
            if (l->ticks().isNotZero() || l->isMelisma()) {
                // melisma lines run to a fixed note; keep such words where they are
                w.fixed = true;
                w.endTick = std::max(w.endTick, l->endTick());
            }
        }
    }

    const size_t n = words.size();
    std::vector<double> shift(n, 0.0);
    std::vector<double> target(n, 0.0);
    std::vector<double> weight(n, 1.0 / (tolerance * tolerance));
    constexpr double FIXED_WEIGHT = 1e8;    // first word of the line
    constexpr double MELISMA_WEIGHT = 1e3;  // only moved if there is no other way to keep words apart
    constexpr double HARD_WEIGHT = 1e5;     // min gap / right edge (penalty form of a hard constraint)
    constexpr double WIDE_WEIGHT = 1.0;     // pull on gaps wider than the max word gap

    // the first word on the line is aligned with the other verses and stays there
    target.front() = firstLeft / sp - words.front().left;
    shift.front() = target.front();
    for (size_t i = 1; i < n; ++i) {
        if (words[i].fixed) {
            weight[i] = std::max(weight[i], MELISMA_WEIGHT);
        }
    }
    weight.front() = FIXED_WEIGHT;

    // room needed after each word
    std::vector<double> minGap(n, 0.0);
    std::vector<double> maxGap(n, 0.0);
    for (size_t k = 0; k + 1 < n; ++k) {
        minGap[k] = HorizontalSpacing::minReflowLyricsGap(words[k].syllables.back(), words[k + 1].syllables.front()) / sp;
        maxGap[k] = std::max(maxWordGap, minGap[k]);
    }

    // wide gaps are only pulled in between words on directly consecutive notes, not across rests
    std::vector<bool> connected(n, false);
    for (size_t k = 0; k + 1 < n; ++k) {
        connected[k] = words[k].endTick == words[k + 1].startTick;
    }
    const double limit = rightLimit == DBL_MAX ? DBL_MAX : rightLimit / sp;

    // The objective is piecewise quadratic: guess which gap terms are active, solve the
    // resulting tridiagonal system exactly, and repeat until the active set is stable.
    std::vector<int> state(n + 1, -1);
    std::vector<double> diag(n), off(n), rhs(n), cp(n), dp(n);
    for (int iter = 0; iter < 50; ++iter) {
        std::vector<int> newState(n + 1, 0);
        for (size_t k = 0; k + 1 < n; ++k) {
            const double gap = words[k + 1].left + shift[k + 1] - words[k].right - shift[k];
            if (gap < minGap[k] - 1e-6) {
                newState[k] = 1;
            } else if (connected[k] && gap > maxGap[k] + 1e-6) {
                newState[k] = 2;
            }
        }
        if (limit != DBL_MAX && words.back().right + shift.back() > limit + 1e-6) {
            newState[n] = 1;
        }
        if (newState == state) {
            break;
        }
        state = newState;

        for (size_t i = 0; i < n; ++i) {
            diag[i] = weight[i];
            off[i] = 0.0;
            rhs[i] = weight[i] * target[i];
        }
        for (size_t k = 0; k + 1 < n; ++k) {
            if (state[k] == 0) {
                continue;
            }
            const double c = state[k] == 1 ? HARD_WEIGHT : WIDE_WEIGHT;
            const double e = (state[k] == 1 ? minGap[k] : maxGap[k]) - (words[k + 1].left - words[k].right);
            // c * (shift[k+1] - shift[k] - e)^2
            diag[k] += c;
            diag[k + 1] += c;
            off[k] -= c;
            rhs[k] -= c * e;
            rhs[k + 1] += c * e;
        }
        if (state[n] == 1) {
            diag[n - 1] += HARD_WEIGHT;
            rhs[n - 1] += HARD_WEIGHT * (limit - words.back().right);
        }

        // Thomas algorithm (symmetric, diagonally dominant)
        cp[0] = off[0] / diag[0];
        dp[0] = rhs[0] / diag[0];
        for (size_t i = 1; i < n; ++i) {
            const double m = diag[i] - off[i - 1] * cp[i - 1];
            cp[i] = off[i] / m;
            dp[i] = (rhs[i] - off[i - 1] * dp[i - 1]) / m;
        }
        shift[n - 1] = dp[n - 1];
        for (size_t i = n - 1; i-- > 0;) {
            shift[i] = dp[i] - cp[i] * shift[i + 1];
        }
    }

    for (size_t i = 0; i < n; ++i) {
        for (size_t j = 0; j < words[i].syllables.size(); ++j) {
            Lyrics* l = words[i].syllables[j];
            const double s = shift[i] * sp + words[i].offsets[j];
            Lyrics::LayoutData* ldata = l->mutldata();
            ldata->setPosX(ldata->pos().x() - l->justifyShift() + s);
            l->setJustifyShift(s);
        }
    }

    // The words pushed along by the first one (no spare room between them)
    double needed = 0.0;
    double missing = 0.0;
    for (size_t k = 0; k + 1 < n; ++k) {
        const double gap = words[k + 1].left + shift[k + 1] - words[k].right - shift[k];
        if (gap > minGap[k] + 1e-2) {
            break;
        }
        missing += std::max(minGap[k] - gap, 0.0);
        needed = std::max({ needed, shift[k + 1] - tolerance, missing });
    }
    return needed > 1e-2 ? needed * sp : 0.0;
}

//---------------------------------------------------------
//   layoutVerseBraces
//    Optional (Sid::lyricsLinesPerVerse > 1): lyric lines are grouped per verse (lines
//    1-2 are verse 1, 3-4 verse 2, ...), e.g. a verse sung to the first and the second time
//    through a repeat. Where a group's lines split into separate lines of text, a brace
//    with the verse number is drawn in front of them, and where they join again (or the
//    music ends) a closing brace after them. A "split" is a note where some verse has
//    lyrics on two or more of its lines; notes with lyrics on at most one line of each verse
//    end it, notes without lyrics don't.
//---------------------------------------------------------

namespace {
enum class VerseSplitState {
    NONE,       // no lyrics
    JOINED,     // lyrics, but no verse with more than one line
    SPLIT,
};

void braceCollectLyrics(const Segment* segment, staff_idx_t staffIdx, std::vector<Lyrics*>& out)
{
    const track_idx_t strack = staffIdx * VOICES;
    for (track_idx_t track = strack; track < strack + VOICES; ++track) {
        const EngravingItem* e = segment->element(track);
        if (!e || !e->isChordRest()) {
            continue;
        }
        for (Lyrics* l : toChordRest(e)->lyrics()) {
            if (!l->placeAbove() && l->visible() && !l->plainText().isEmpty()) {
                out.push_back(l);
            }
        }
    }
}

VerseSplitState braceSplitState(const Segment* segment, staff_idx_t staffIdx, int linesPerVerse)
{
    std::vector<Lyrics*> lyrics;
    braceCollectLyrics(segment, staffIdx, lyrics);
    if (lyrics.empty()) {
        return VerseSplitState::NONE;
    }
    std::map<int, std::set<int> > lines;   // verse group -> lines with lyrics
    for (const Lyrics* l : lyrics) {
        std::set<int>& g = lines[l->verse() / linesPerVerse];
        g.insert(l->verse());
        if (g.size() > 1) {
            return VerseSplitState::SPLIT;
        }
    }
    return VerseSplitState::JOINED;
}

// the first state other than NONE before / after the given segment (limited look-around)
VerseSplitState braceNeighbourState(const Segment* segment, staff_idx_t staffIdx, int linesPerVerse, bool forward)
{
    int steps = 0;
    for (const Segment* s = forward ? segment->next1(SegmentType::ChordRest) : segment->prev1(SegmentType::ChordRest);
         s && steps < 500; s = forward ? s->next1(SegmentType::ChordRest) : s->prev1(SegmentType::ChordRest), ++steps) {
        const VerseSplitState state = braceSplitState(s, staffIdx, linesPerVerse);
        if (state != VerseSplitState::NONE) {
            return state;
        }
    }
    return VerseSplitState::NONE;
}

bool braceStartsWithVerseNumber(const Lyrics* l)
{
    const String text = l->plainText().trimmed();
    size_t i = 0;
    while (i < text.size() && text.at(i).isDigit()) {
        ++i;
    }
    return i > 0 && i < text.size() && text.at(i) == u'.';
}
}

void LyricsLayout::layoutVerseBraces(System* system, LayoutContext& ctx)
{
    std::vector<Segment*> segments;
    for (MeasureBase* mb : system->measures()) {
        if (!mb->isMeasure()) {
            continue;
        }
        for (Segment& segment : toMeasure(mb)->segments()) {
            if (segment.isChordRestType()) {
                segments.push_back(&segment);
                for (EngravingItem* e : segment.elist()) {
                    if (e && e->isChordRest()) {
                        for (Lyrics* l : toChordRest(e)->lyrics()) {
                            l->clearVerseBraces();
                        }
                    }
                }
            }
        }
    }

    const int linesPerVerse = ctx.conf().styleI(Sid::lyricsLinesPerVerse);
    if (linesPerVerse < 2 || segments.empty()) {
        return;
    }

    const double sp = ctx.conf().spatium();
    const double gap = 0.5 * sp;            // between the lyrics and a closing brace
    const double openGap = 0.8 * sp;        // between an opening brace and the lyrics (its arms point at them)
    const double numberGap = 0.35 * sp;     // between the verse number and the brace

    for (staff_idx_t staffIdx = 0; staffIdx < system->staves().size(); ++staffIdx) {
        if (!system->staff(staffIdx)->show()) {
            continue;
        }

        // split sections on this system: [first, last] segment indices, with whether they
        // start / end here (or continue from / onto another system)
        struct Section {
            size_t first = 0;
            size_t last = 0;
            bool opens = true;
            bool closes = true;
        };
        std::vector<Section> sections;
        bool inSection = braceNeighbourState(segments.front(), staffIdx, linesPerVerse, false) == VerseSplitState::SPLIT;
        if (inSection) {
            sections.push_back({ 0, 0, false, true });
        }
        bool sectionHasSplit = false;
        for (size_t i = 0; i < segments.size(); ++i) {
            const VerseSplitState state = braceSplitState(segments[i], staffIdx, linesPerVerse);
            if (state == VerseSplitState::SPLIT) {
                if (!inSection) {
                    sections.push_back({ i, i, true, true });
                    inSection = true;
                }
                sections.back().last = i;
                sectionHasSplit = true;
            } else if (state == VerseSplitState::JOINED && inSection) {
                if (!sectionHasSplit) {
                    // continued from the previous system, but joins before any split note here:
                    // the closing brace goes after the lyrics up to this point
                    sections.back().last = i > 0 ? i - 1 : 0;
                    if (i == 0) {
                        sections.pop_back();   // nothing on this system to close around
                    }
                }
                inSection = false;
                sectionHasSplit = false;
            }
        }
        if (inSection && braceNeighbourState(segments.back(), staffIdx, linesPerVerse, true) == VerseSplitState::SPLIT) {
            sections.back().closes = false;
        }

        for (const Section& section : sections) {
            // first and last lyric of every line within the section
            std::map<int, std::pair<Lyrics*, Lyrics*> > lines;
            for (size_t i = section.first; i <= section.last; ++i) {
                std::vector<Lyrics*> lyrics;
                braceCollectLyrics(segments[i], staffIdx, lyrics);
                for (Lyrics* l : lyrics) {
                    auto [it, inserted] = lines.insert({ l->verse(), { l, l } });
                    if (!inserted) {
                        it->second.second = l;
                    }
                }
            }

            std::map<int, std::vector<std::pair<Lyrics*, Lyrics*> > > groups;
            for (const auto& [verse, firstLast] : lines) {
                groups[verse / linesPerVerse].push_back(firstLast);
            }

            for (const auto& [group, groupLines] : groups) {
                if (groupLines.size() < 2) {
                    continue;
                }
                auto pageBox = [](const Lyrics* l) {
                    return l->ldata()->bbox().translated(l->pagePos());
                };

                if (section.opens) {
                    Lyrics* owner = groupLines.front().first;
                    double left = DBL_MAX;
                    double top = DBL_MAX;
                    double bottom = -DBL_MAX;
                    for (const auto& line : groupLines) {
                        const RectF r = pageBox(line.first);
                        left = std::min(left, r.left());
                        top = std::min(top, r.top());
                        bottom = std::max(bottom, r.bottom());
                    }
                    addBrace(owner, left - openGap, top, bottom, false, braceStartsWithVerseNumber(owner) ? -1 : group + 1, numberGap);
                }
                if (section.closes) {
                    Lyrics* owner = groupLines.front().second;
                    double right = -DBL_MAX;
                    double top = DBL_MAX;
                    double bottom = -DBL_MAX;
                    for (const auto& line : groupLines) {
                        const RectF r = pageBox(line.second);
                        if (r.right() > right) {
                            right = r.right();
                            owner = line.second;
                        }
                        top = std::min(top, r.top());
                        bottom = std::max(bottom, r.bottom());
                    }
                    addBrace(owner, right + gap, top, bottom, true, -1, numberGap);
                }
            }
        }
    }
}

// adds a brace spanning [top, bottom] (page coordinates) to the lyric, with its inner edge at x
void LyricsLayout::addBrace(Lyrics* owner, double x, double top, double bottom, bool closing, int number, double numberGap)
{
    const RectF glyph = owner->symBbox(SymId::brace);
    const double height = bottom - top;
    if (glyph.isEmpty() || height <= 0.0) {
        return;
    }
    const double width = std::max(glyph.width() * height / glyph.height(), 0.6 * owner->spatium());

    const PointF origin = owner->pagePos();
    Lyrics::VerseBrace brace;
    brace.closing = closing;
    brace.rect = RectF(closing ? x : x - width, top, width, height).translated(-origin);

    if (number > 0 && !owner->ldata()->blocks.empty() && !owner->ldata()->blocks.front().fragments().empty()) {
        TextFragment f(owner->ldata()->blocks.front().fragments().front());
        f.text = String::number(number) + u".";
        const muse::draw::FontMetrics fm(f.font(owner));
        const double w = fm.width(f.text);
        f.pos = PointF(brace.rect.left() - numberGap - w, brace.rect.center().y() + fm.capHeight() * 0.5);
        brace.number = f;
    }
    owner->addVerseBrace(brace);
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

    // Lyrics above a staff, with lyrics below the staff shown above it, are lined up with those
    // (Sid::lyricsAlignBetweenStaves): placed with that staff's, as if on its lines, and taken
    // into its skyline, so that the staves are kept apart enough for them all. Once the staves
    // are placed, placeBetweenStaves() puts them on those lines.
    const bool lineUp = ctx.conf().styleB(Sid::lyricsAlignBetweenStaves);
    if (lineUp && !lyricsVersesAbove.empty()) {
        const staff_idx_t prevIdx = system->prevVisibleStaff(staffIdx);
        if (prevIdx != muse::nidx) {
            LyricsVersesMap prevAbove;
            LyricsVersesMap prevBelow;
            collectLyricsVerses(prevIdx, system, prevAbove, prevBelow);
            if (!prevBelow.empty() && canLineUp(prevBelow, lyricsVersesAbove, ctx.conf().styleMM(Sid::lyricsMinDistance))) {
                lyricsVersesAbove.clear();
            }
        }
    }
    LyricsVersesMap nextAbove;
    if (lineUp && !lyricsVersesBelow.empty()) {
        const staff_idx_t nextIdx = system->nextVisibleStaff(staffIdx);
        if (nextIdx != muse::nidx) {
            LyricsVersesMap nextBelow;
            collectLyricsVerses(nextIdx, system, nextAbove, nextBelow);
            if (canLineUp(lyricsVersesBelow, nextAbove, ctx.conf().styleMM(Sid::lyricsMinDistance))) {
                // as usual first, so that the dashes and melisma lines are where they go with their lyrics
            setDefaultPositions(nextIdx, nextAbove, LyricsVersesMap(), ctx);
            } else {
                nextAbove.clear();
            }
        }
    }

    setDefaultPositions(staffIdx, lyricsVersesAbove, lyricsVersesBelow, ctx);

    checkCollisionsWithStaffElements(system, staffIdx, ctx, lyricsVersesAbove, lyricsVersesBelow);

    if (!nextAbove.empty()) {
        const double lineHeightFactor = ctx.conf().styleD(Sid::lyricsLineHeight);
        lineUpVerses(lyricsVersesBelow, nextAbove, 0.0, lineHeightFactor);

        // clear of this staff's contents too: this verse and the further ones moved down
        const double lyricsMinDist = ctx.conf().styleMM(Sid::lyricsMinTopDistance);
        const SkylineLine& staffSkylineSouth = system->staff(staffIdx)->skyline().south();
        const int maxBelow = lyricsVersesBelow.crbegin()->first;
        const int maxNext = nextAbove.crbegin()->first;
        for (const auto& pair : nextAbove) {
            SkylineLine verseSkyline = createSkylineForVerse(pair.first, true, nextAbove, system);
            const double minDistance = -staffSkylineSouth.minDistance(verseSkyline);
            if (minDistance < lyricsMinDist) {
                const double diff = lyricsMinDist - minDistance;
                moveThisVerseAndOuterOnes(pair.first, maxBelow, false, diff, lyricsVersesBelow);
                moveThisVerseAndOuterOnes(pair.first, maxNext, false, diff, nextAbove);
            }
        }
    }

    addToSkyline(system, staffIdx, ctx, lyricsVersesAbove, lyricsVersesBelow);
    if (!nextAbove.empty()) {
        addToSkyline(system, staffIdx, ctx, LyricsVersesMap(), nextAbove);
    }
}

// Each verse of others to the line of the same verse in verses (past their last one, a line further
// per verse), shifted by shift: others' y relative to their staff is that of verses' plus shift
void LyricsLayout::lineUpVerses(const LyricsVersesMap& verses, const LyricsVersesMap& others, double shift, double lineHeightFactor)
{
    auto baseline = [](const Lyrics* lyrics) {
        // where it would be without a moved offset (the default ones differ above and below)
        return lyrics->yRelativeToStaff() - lyrics->offset().y() + lyrics->propertyDefault(Pid::OFFSET).value<PointF>().y();
    };

    std::map<int, double> lines;
    for (const auto& pair : verses) {
        if (!pair.second.lyrics().empty()) {
            lines[pair.first] = baseline(pair.second.lyrics().front());
        }
    }
    if (lines.empty()) {
        return;
    }

    for (const auto& pair : others) {
        if (pair.second.lyrics().empty()) {
            continue;
        }
        const Lyrics* first = pair.second.lyrics().front();
        const int verse = pair.first;
        auto known = lines.lower_bound(verse);
        if (known == lines.end()) {
            known = std::prev(known);
        } else if (known->first != verse && known != lines.begin()
                   && verse - std::prev(known)->first < known->first - verse) {
            known = std::prev(known);
        }
        const double y = known->second + (verse - known->first) * first->lineSpacing() * lineHeightFactor + shift;
        const double diff = y - baseline(first);
        if (std::abs(diff) > 0.001) {
            LyricsVersesMap one;
            one.emplace(pair.first, pair.second);
            moveVerses(one, diff);
        }
    }
}

// Whether others can go on the lines of the same verses in verses: in each verse, nothing of the
// two (lyrics, dashes, melisma lines) side by side closer than minDistance, e.g. not where the
// lower staff echoes the upper one
bool LyricsLayout::canLineUp(const LyricsVersesMap& verses, const LyricsVersesMap& others, double minDistance)
{
    auto spans = [](const LyricsVerse& verse) {
        std::vector<std::pair<double, double> > out;
        for (const Lyrics* lyrics : verse.lyrics()) {
            const RectF r = lyrics->ldata()->bbox().translated(lyrics->pagePos());
            out.emplace_back(r.left(), r.right());
        }
        for (const LyricsLineSegment* line : verse.lines()) {
            const RectF r = line->ldata()->bbox().translated(line->pagePos());
            if (r.width() > 0.0) {
                out.emplace_back(r.left(), r.right());
            }
        }
        return out;
    };

    for (const auto& pair : others) {
        auto same = verses.find(pair.first);
        if (same == verses.end()) {
            continue;
        }
        const auto a = spans(same->second);
        const auto b = spans(pair.second);
        for (const auto& x : a) {
            for (const auto& y : b) {
                if (x.first < y.second + minDistance && y.first < x.second + minDistance) {
                    return false;
                }
            }
        }
    }
    return true;
}

void LyricsLayout::moveVerses(const LyricsVersesMap& verses, double diff)
{
    for (const auto& pair : verses) {
        for (Lyrics* lyrics : pair.second.lyrics()) {
            lyrics->mutldata()->moveY(diff);
        }
        for (LyricsLineSegment* line : pair.second.lines()) {
            line->move(PointF(0.0, diff));
        }
    }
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

// Lyrics between two staves shown one above the other, once the staves are placed:
// - lyrics above the lower staff on the lines of the same verses below the upper one
//   (Sid::lyricsAlignBetweenStaves), where both staves have some in the system;
// - with center, all of them centered in the room between the two staves' other contents, as far
//   as the lyrics' min. top and bottom distances allow. The staves stay where they are; only the
//   slack (e.g. a single line of lyrics where the staves are kept apart for longer verses, or by
//   the min. staff distance) is shared out above and below.
// Worked out from where things are, so doing it again changes nothing.
void LyricsLayout::placeBetweenStaves(System* system, bool center)
{
    auto isLyricsShape = [](const ShapeElement& el) {
        const EngravingItem* item = el.item();
        if (!item) {
            return false;
        }
        if (item->isLyrics() || item->isLyricsLineSegment()) {
            return true;
        }
        const EngravingItem* parent = item->explicitParent() ? item->parentItem() : nullptr;
        return parent && (parent->isLyrics() || parent->isLyricsLineSegment());
    };

    const MStyle& style = system->style();
    const bool lineUp = style.styleB(Sid::lyricsAlignBetweenStaves);
    if (!lineUp && !center) {
        return;
    }
    const double minTop = style.styleMM(Sid::lyricsMinTopDistance);
    const double minBottom = style.styleMM(Sid::lyricsMinBottomDistance);
    const double lineHeightFactor = style.styleD(Sid::lyricsLineHeight);
    const double systemX = system->pageX();

    for (staff_idx_t staffIdx = 0; staffIdx < system->staves().size(); ++staffIdx) {
        SysStaff* thisStaff = system->staff(staffIdx);
        if (!thisStaff->show()) {
            continue;
        }
        const staff_idx_t nextIdx = system->nextVisibleStaff(staffIdx);
        if (nextIdx == muse::nidx) {
            continue;
        }
        SysStaff* nextStaff = system->staff(nextIdx);
        const double nextDy = nextStaff->y() - thisStaff->y();

        LyricsVersesMap above;
        LyricsVersesMap below;
        collectLyricsVerses(staffIdx, system, above, below);
        if (below.empty()) {
            continue;
        }
        LyricsVersesMap nextAbove;
        LyricsVersesMap nextBelow;
        collectLyricsVerses(nextIdx, system, nextAbove, nextBelow);
        // lyrics above the next staff: on the lines of this staff's, or (where they would run into
        // them, e.g. echoing them) on lines of their own; either way centered with them
        const bool linedUp = !nextAbove.empty() && lineUp && canLineUp(below, nextAbove, style.styleMM(Sid::lyricsMinDistance));
        if (linedUp) {
            lineUpVerses(below, nextAbove, -nextDy, lineHeightFactor);
        }
        if (!center) {
            continue;
        }

        Shape lyricsShape;
        auto addShapes = [&](const LyricsVersesMap& verses, double dy) {
            for (const auto& pair : verses) {
                for (Lyrics* lyrics : pair.second.lyrics()) {
                    if (lyrics->addToSkyline()) {
                        lyricsShape.add(lyrics->highResShape().translated(PointF(lyrics->pageX() - systemX,
                                                                                 lyrics->yRelativeToStaff() + dy)));
                    }
                }
                for (LyricsLineSegment* line : pair.second.lines()) {
                    if (line->lyricsAddToSkyline()) {
                        lyricsShape.add(line->shape().translate(line->pos() + PointF(0.0, dy)));
                    }
                }
            }
        };
        addShapes(below, 0.0);
        addShapes(nextAbove, nextDy);
        if (lyricsShape.empty()) {
            continue;
        }

        SkylineLine& thisSouth = thisStaff->skyline().south();
        const SkylineLine upper = thisSouth.getFilteredCopy(isLyricsShape);
        SkylineLine lower = nextStaff->skyline().north().getFilteredCopy(isLyricsShape);
        lower.translateY(nextDy);

        const double spaceAbove = upper.verticalClaranceBelow(lyricsShape);
        const double spaceBelow = lower.verticalClearanceAbove(lyricsShape);
        if (spaceAbove >= 1e6 || spaceBelow >= 1e6) {
            continue;
        }
        // The letters (from the cap height of the first line to the baseline of the last) in the
        // middle between the staves' lines, as far as the notes and stems on either side leave
        // the min. distances to them
        double top = DBL_MAX;
        double bottom = -DBL_MAX;
        auto addLetters = [&](const LyricsVersesMap& verses, double dy) {
            for (const auto& pair : verses) {
                for (const Lyrics* lyrics : pair.second.lyrics()) {
                    if (!lyrics->addToSkyline() || lyrics->ldata()->blocks.empty()
                        || lyrics->ldata()->blocks.front().fragments().empty()) {
                        continue;
                    }
                    const TextFragment& f = lyrics->ldata()->blocks.front().fragments().front();
                    const muse::draw::FontMetrics fm(f.font(lyrics));
                    const double baseline = lyrics->yRelativeToStaff() + dy;
                    top = std::min(top, baseline - fm.capHeight());
                    bottom = std::max(bottom, baseline);
                }
            }
        };
        addLetters(below, 0.0);
        addLetters(nextAbove, nextDy);
        if (top > bottom) {
            continue;
        }
        const double staffBottom = system->score()->staff(staffIdx)->staffHeight(system->firstMeasure() ? system->firstMeasure()->tick() : Fraction(0, 1));
        const double middle = 0.5 * (staffBottom + nextDy);
        double yMove = middle - 0.5 * (top + bottom);
        // never closer than now to the notes above or below, if already closer than the min.
        yMove = std::min(yMove, std::max(0.0, spaceBelow - minBottom));
        yMove = std::max(yMove, std::min(0.0, minTop - spaceAbove));
        if (std::abs(yMove) < 0.01 * system->spatium()) {
            continue;
        }

        moveVerses(below, yMove);
        moveVerses(nextAbove, yMove);
        // in this staff's skyline (those above the next staff too, when lined up)
        for (ShapeElement& el : thisSouth.elements()) {
            if (isLyricsShape(el)) {
                el.translate(0.0, yMove);
            }
        }
        // otherwise in the next staff's
        if (!linedUp) {
            for (ShapeElement& el : nextStaff->skyline().north().elements()) {
                if (isLyricsShape(el)) {
                    el.translate(0.0, yMove);
                }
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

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

#include "splitjoinmeasure.h"

#include "dom/chordrest.h"
#include "dom/factory.h"
#include "dom/layoutbreak.h"
#include "dom/masterscore.h"
#include "dom/measure.h"
#include "dom/range.h"
#include "dom/score.h"
#include "dom/segment.h"
#include "dom/spanner.h"
#include "dom/staff.h"
#include "dom/stafftypechange.h"
#include "dom/timesig.h"
#include "dom/tuplet.h"

#include "addremoveelement.h"
#include "editspanner.h"

using namespace mu::engraving;

//---------------------------------------------------------
//   tickSplitsTuplet
//    true if any tuplet in the measure starts before and ends after tick
//---------------------------------------------------------

static bool tickSplitsTuplet(const Measure* measure, const Fraction& tick)
{
    const track_idx_t ntracks = measure->score()->ntracks();
    for (const Segment* s = measure->first(SegmentType::ChordRest); s; s = s->next(SegmentType::ChordRest)) {
        for (track_idx_t track = 0; track < ntracks; ++track) {
            EngravingItem* e = s->element(track);
            if (!e || !e->isChordRest()) {
                continue;
            }
            const Tuplet* t = toChordRest(e)->topTuplet();
            if (t && t->tick() < tick && t->tick() + t->actualTicks() > tick) {
                return true;
            }
        }
    }
    return false;
}

static bool hasLayoutBreak(const Measure* m, LayoutBreakType type)
{
    for (const EngravingItem* e : m->el()) {
        if (e->isLayoutBreak() && toLayoutBreak(e)->layoutBreakType() == type) {
            return true;
        }
    }
    return false;
}

//---------------------------------------------------------
//   splitLength
//    length of a part of a split measure, avoiding reduction
//    'beyond' the original measure's denominator
//---------------------------------------------------------

static Fraction splitLength(Fraction ticks, const Measure* measure)
{
    ticks.reduce();
    const int origDenominator = measure->ticks().denominator();
    if (ticks.denominator() < origDenominator && origDenominator % measure->timesig().denominator() == 0
        && origDenominator % ticks.denominator() == 0) {
        const int mult = origDenominator / ticks.denominator();
        // *= operator automatically reduces via GCD, so rather do literal multiplication:
        ticks.setDenominator(ticks.denominator() * mult);
        ticks.setNumerator(ticks.numerator() * mult);
    }
    return ticks;
}

//---------------------------------------------------------
//   splitMeasure
//---------------------------------------------------------

void SplitJoinMeasure::splitMeasure(MasterScore* masterScore, const Fraction& tick, const SplitOptions& options)
{
    Measure* measure = masterScore->tick2measure(tick);
    if (!measure) {
        return;
    }
    if (measure->isMMRest()) {
        measure = measure->mmRestFirst();
    }

    if (tick <= measure->tick()) {
        MScore::setError(MsError::CANNOT_SPLIT_MEASURE_FIRST_BEAT);
        return;
    }
    if (tick >= measure->endTick()) {
        MScore::setError(MsError::CANNOT_SPLIT_MEASURE_TOO_SHORT);
        return;
    }
    if (tickSplitsTuplet(measure, tick)) {
        MScore::setError(MsError::CANNOT_SPLIT_MEASURE_TUPLET);
        return;
    }

    for (size_t staffIdx = 0; staffIdx < masterScore->nstaves(); ++staffIdx) {
        if (measure->isMeasureRepeatGroup(static_cast<int>(staffIdx))) {
            MScore::setError(MsError::CANNOT_SPLIT_MEASURE_REPEAT);
            return;
        }
    }

    // Validate the resulting lengths before touching the score
    const Fraction ticks1 = splitLength(tick - measure->tick(), measure);
    const Fraction ticks2 = splitLength(measure->endTick() - tick, measure);
    if (ticks1.denominator() > 128 || ticks2.denominator() > 128) {
        MScore::setError(MsError::CANNOT_SPLIT_MEASURE_TOO_SHORT);
        return;
    }

    // Remember measure-level properties and layout breaks (per score, since
    // system/page breaks are not linked between the score and its parts)
    struct MeasureBackup {
        Score* score = nullptr;
        std::vector<LayoutBreak*> breaks;
        double userStretch = 1.0;
        bool irregular = false;
        bool breakMMRest = false;
        MeasureNumberMode numberMode = MeasureNumberMode::AUTO;
        int noOffset = 0;
    };
    std::vector<MeasureBackup> backups;
    for (Score* s : masterScore->scoreList()) {
        Measure* sm = s->tick2measure(measure->tick());
        if (!sm) {
            continue;
        }
        MeasureBackup b;
        b.score = s;
        for (EngravingItem* e : sm->el()) {
            if (e->isLayoutBreak()) {
                b.breaks.push_back(toLayoutBreak(e)->clone());
            }
        }
        b.userStretch = sm->userStretch();
        b.irregular = sm->irregular();
        b.breakMMRest = sm->breakMultiMeasureRest();
        b.numberMode = sm->measureNumberMode();
        b.noOffset = sm->noOffset();
        backups.push_back(b);
    }

    ScoreRange range;
    range.read(measure->first(), measure->last());

    Fraction stick = measure->tick();
    Fraction etick = measure->endTick();

    std::vector<std::tuple<Spanner*, Fraction, Fraction> > spanners;
    for (auto i : masterScore->spanner()) {
        Spanner* s = i.second;
        EngravingItem* start = s->startElement();
        EngravingItem* end = s->endElement();
        if (s->tick() >= stick && s->tick() < etick) {
            start = nullptr;
        }
        if (s->tick2() >= stick && s->tick2() < etick) {
            end = nullptr;
        }
        if (start != s->startElement() || end != s->endElement()) {
            spanners.push_back(std::make_tuple(s, s->tick(), s->ticks()));
            masterScore->undo(new ChangeStartEndSpanner(s, start, end));
        }
        if (s->tick() < stick && s->tick2() > stick) {
            spanners.push_back(std::make_tuple(s, s->tick(), s->ticks()));
        }
    }

    MeasureBase* nm = measure->next();

    // create empty measures:
    Score::InsertMeasureOptions insertOptions;
    insertOptions.createEmptyMeasures = true;
    insertOptions.moveSignaturesClef = false;
    insertOptions.moveStaffTypeChanges = false;
    insertOptions.ignoreBarLines = true;

    masterScore->insertMeasure(nm, insertOptions);
    Measure* m2 = toMeasure(nm ? nm->prev() : masterScore->lastMeasure());
    masterScore->insertMeasure(m2, insertOptions);
    Measure* m1 = toMeasure(m2->prev());

    for (Score* s : masterScore->scoreList()) {
        Measure* m = s->tick2measure(tick);
        s->undoRemoveMeasures(m, m, true, false);
    }
    masterScore->undoInsertTime(measure->tick(), -measure->ticks());

    m1->setTick(measure->tick());
    m2->setTick(tick);

    m1->setTimesig(measure->timesig());
    m2->setTimesig(measure->timesig());

    m1->adjustToLen(ticks1, false);
    m2->adjustToLen(ticks2, false);

    // set correct barline types if needed
    for (Score* linkedScore : masterScore->scoreList()) {
        Measure* sM1 = linkedScore->tick2measure(m1->tick());
        Measure* sM2 = linkedScore->tick2measure(m2->tick());
        // TODO: handle other end barline types; they may differ per staff
        if (measure->endBarLineType() == BarLineType::END_REPEAT) {
            sM2->undoChangeProperty(Pid::REPEAT_END, true);
        }
        if (measure->getProperty(Pid::REPEAT_START).toBool()) {
            sM1->undoChangeProperty(Pid::REPEAT_START, true);
        }
    }

    range.write(masterScore, m1->tick());

    for (const auto& [s, t, ticks] : spanners) {
        if (s->tick() != t) {
            s->undoChangeProperty(Pid::SPANNER_TICK, t);
        }
        if (s->ticks() != ticks) {
            s->undoChangeProperty(Pid::SPANNER_TICKS, ticks);
        }
    }

    for (size_t staffIdx = 0; staffIdx < masterScore->nstaves(); ++staffIdx) {
        Staff* staff = masterScore->staves().at(staffIdx);
        if (staff->isStaffTypeStartFrom(stick)) {
            StaffTypeChange* stc = Factory::createStaffTypeChange(m1);
            stc->setParent(m1);
            stc->setTrack(staffIdx * VOICES);
            masterScore->addElement(stc);
        }
    }

    // Restore measure properties and layout breaks
    for (MeasureBackup& b : backups) {
        Score* s = b.score;
        Measure* sM1 = s->tick2measure(stick);
        Measure* sM2 = s->tick2measure(tick);
        if (!sM1 || !sM2) {
            for (LayoutBreak* lb : b.breaks) {
                delete lb;
            }
            continue;
        }

        for (Measure* sm : { sM1, sM2 }) {
            if (b.userStretch != 1.0) {
                sm->undoChangeProperty(Pid::USER_STRETCH, b.userStretch);
            }
        }
        if (b.irregular) {
            sM1->undoChangeProperty(Pid::IRREGULAR, true);
        }
        if (b.breakMMRest) {
            sM1->undoChangeProperty(Pid::BREAK_MMR, true);
        }
        if (b.numberMode != MeasureNumberMode::AUTO) {
            sM1->undoChangeProperty(Pid::MEASURE_NUMBER_MODE, static_cast<int>(b.numberMode));
        }
        if (b.noOffset != 0) {
            sM1->undoChangeProperty(Pid::NO_OFFSET, b.noOffset);
        }
        if (options.excludeSecondFromCount) {
            sM2->undoChangeProperty(Pid::IRREGULAR, true);
        }

        // ScoreRange::write() already restores system/page breaks in the master
        // score; add whatever is still missing (section breaks, "keep measures
        // on the same system", and all breaks in part scores)
        for (LayoutBreak* lb : b.breaks) {
            const bool skip = (options.lineBreakBetween && lb->layoutBreakType() == LayoutBreakType::LINE)
                              || hasLayoutBreak(sM2, lb->layoutBreakType());
            if (skip) {
                delete lb;
                continue;
            }
            lb->setParent(sM2);
            lb->setTrack(0);
            s->doUndoAddElement(lb);
        }
        if (options.lineBreakBetween) {
            if (sM2->lineBreak()) {
                sM2->undoSetBreak(false, LayoutBreakType::LINE);
            }
            if (!sM1->lineBreak()) {
                LayoutBreak* lb = Factory::createLayoutBreak(sM1);
                lb->setLayoutBreakType(LayoutBreakType::LINE);
                lb->setTrack(0);
                lb->setParent(sM1);
                s->doUndoAddElement(lb);
            }
        }
    }
}

//---------------------------------------------------------
//   splitMeasures
//---------------------------------------------------------

int SplitJoinMeasure::splitMeasures(MasterScore* masterScore, const Fraction& startTick, const Fraction& endTick,
                                    const Fraction& offset, bool fromEnd, const SplitOptions& options)
{
    if (offset <= Fraction(0, 1)) {
        MScore::setError(MsError::CANNOT_SPLIT_MEASURE_FIRST_BEAT);
        return 0;
    }

    // Collect split points first, then split from the last measure backwards
    std::vector<Fraction> splitTicks;
    for (Measure* m = masterScore->tick2measure(startTick); m && m->tick() < endTick; m = m->nextMeasure()) {
        const Fraction splitTick = fromEnd ? m->endTick() - offset : m->tick() + offset;
        if (splitTick > m->tick() && splitTick < m->endTick()) {
            splitTicks.push_back(splitTick);
        }
    }

    if (splitTicks.empty()) {
        MScore::setError(MsError::CANNOT_SPLIT_MEASURE_TOO_SHORT);
        return 0;
    }

    int count = 0;
    MsError firstError = MsError::MS_NO_ERROR;
    for (auto it = splitTicks.rbegin(); it != splitTicks.rend(); ++it) {
        MScore::setError(MsError::MS_NO_ERROR);
        splitMeasure(masterScore, *it, options);
        if (MScore::_error == MsError::MS_NO_ERROR) {
            ++count;
        } else if (firstError == MsError::MS_NO_ERROR) {
            firstError = MScore::_error;
        }
    }

    // Report a problem only when nothing could be split
    MScore::setError(count == 0 ? firstError : MsError::MS_NO_ERROR);
    return count;
}

//---------------------------------------------------------
//   joinMeasure
//---------------------------------------------------------

void SplitJoinMeasure::joinMeasures(MasterScore* masterScore, const Fraction& tick1, const Fraction& tick2)
{
    Measure* m1 = masterScore->tick2measure(tick1);
    Measure* m2 = masterScore->tick2measure(tick2);

    if (!m1 || !m2) {
        return;
    }

    for (size_t staffIdx = 0; staffIdx < masterScore->nstaves(); ++staffIdx) {
        if (m1->isMeasureRepeatGroupWithPrevM(static_cast<int>(staffIdx))
            || m2->isMeasureRepeatGroupWithNextM(static_cast<int>(staffIdx))) {
            MScore::setError(MsError::CANNOT_SPLIT_MEASURE_REPEAT);
            return;
        }
        if (masterScore->staves().at(staffIdx)->staffTypeRange(tick2).first > tick1.ticks()) {
            MScore::setError(MsError::CANNOT_JOIN_MEASURE_STAFFTYPE_CHANGE);
            return;
        }
    }

    if (m1->isMMRest()) {
        m1 = m1->mmRestFirst();
    }
    if (m2->isMMRest()) {
        m2 = m2->mmRestLast();
    }

    masterScore->deselectAll();

    ScoreRange range;
    range.read(m1->first(), m2->last());

    Fraction startTick = m1->tick();
    Fraction endTick = m2->endTick();

    auto spanners = masterScore->spannerMap().findContained(startTick.ticks(), endTick.ticks());
    for (auto i : spanners) {
        masterScore->doUndoRemoveElement(i.value);
    }

    std::map<Spanner*, Fraction> spannersEndingInRange;
    std::multimap<int, Spanner*> spannerMap = masterScore->spanner();
    for (std::pair<int, Spanner*> i : spannerMap) {
        Spanner* s = i.second;
        if (s->tick() >= startTick && s->tick() < endTick) {
            s->setStartElement(0);
        }
        if (s->tick2() >= startTick && s->tick2() < endTick) {
            s->setEndElement(0);
        }
        // Maintain length of spanners starting outside and ending within join range
        if (s->tick() < startTick && s->tick2() < endTick) {
            spannersEndingInRange.emplace(s, s->tick2());
        }
        // Remove spanners starting within join range and ending outside
        // These will be replaced on range.write
        if (s->tick() > startTick && s->tick() < endTick && s->tick2() > endTick) {
            masterScore->doUndoRemoveElement(s);
        }
    }

    MeasureBase* next = m2->next();
    masterScore->deleteMeasures(m1, m2, true);

    Score::InsertMeasureOptions options;
    options.createEmptyMeasures = true;
    options.moveSignaturesClef = false;
    options.moveStaffTypeChanges = false;
    options.ignoreBarLines = true;
    Measure* joinedMeasure = toMeasure(masterScore->insertMeasure(next, options));

    for (auto spannerToFixup : spannersEndingInRange) {
        Spanner* sp = spannerToFixup.first;
        Fraction spEndTick = spannerToFixup.second;

        sp->setTick2(spEndTick);
    }

    for (size_t staffIdx = 0; staffIdx < masterScore->nstaves(); ++staffIdx) {
        Staff* staff = masterScore->staves().at(staffIdx);
        if (staff->isStaffTypeStartFrom(tick1)) {
            StaffTypeChange* stc = engraving::Factory::createStaffTypeChange(joinedMeasure);
            stc->setParent(joinedMeasure);
            stc->setTrack(staffIdx * VOICES);
            masterScore->addElement(stc);
        }
    }

    const Fraction newTimesig = m1->timesig();
    Fraction newLen;
    for (Measure* mm = m1; mm; mm = mm->nextMeasure()) {
        newLen += mm->ticks();
        if (mm == m2) {
            break;
        }
    }

    // The loop since measures are not currently linked in MuseScore
    // change nominal time sig, as inserted measure took it from next measure
    for (Score* linkedScore : masterScore->scoreList()) {
        Measure* ins = linkedScore->tick2measure(startTick);
        ins->undoChangeProperty(Pid::TIMESIG_NOMINAL, newTimesig);
        // set correct barline types if needed
        // TODO: handle other end barline types; they may differ per staff
        if (m2->endBarLineType() == BarLineType::END_REPEAT) {
            ins->undoChangeProperty(Pid::REPEAT_END, true);
        }
        if (m1->getProperty(Pid::REPEAT_START).toBool()) {
            ins->undoChangeProperty(Pid::REPEAT_START, true);
        }
    }
    Measure* inserted = (next ? next->prevMeasure() : masterScore->lastMeasure());
    inserted->adjustToLen(newLen, /* appendRests... */ false);

    range.write(masterScore, m1->tick());

    // if there are some Time Signatures in joined measures, move last one to the next measure (if there is not one already)
    Segment* ts = inserted->last()->prev(SegmentType::TimeSig);
    if (ts && ts->rtick().isNotZero()) {
        for (Segment* insMSeg = inserted->last()->prev(SegmentType::TimeSig); insMSeg && insMSeg->rtick().isNotZero();
             insMSeg = insMSeg->prev(SegmentType::TimeSig)) {
            for (staff_idx_t staffIdx = 0; staffIdx < masterScore->nstaves(); ++staffIdx) {
                if (TimeSig* insTimeSig = toTimeSig(insMSeg->element(staffIdx * VOICES))) {
                    TimeSig* lts = nullptr;
                    for (EngravingObject* l : insTimeSig->linkList()) {
                        Score* linkedScore = l->score();
                        TimeSig* timeSig = toTimeSig(l);
                        Segment* tSeg = timeSig->segment();
                        track_idx_t track = timeSig->track();
                        Measure* sNext = next ? linkedScore->tick2measure(next->tick()) : nullptr;
                        Segment* nextTSeg = sNext ? sNext->undoGetSegmentR(SegmentType::TimeSig, Fraction(0, 1)) : nullptr;
                        if (sNext && !nextTSeg->element(track)) {
                            TimeSig* nsig = Factory::copyTimeSig(*timeSig);
                            nsig->setScore(linkedScore);
                            nsig->setTrack(track);
                            nsig->setParent(nextTSeg);

                            linkedScore->doUndoAddElement(nsig);

                            if (!lts) {
                                lts = nsig;
                            } else {
                                linkedScore->undo(new Link(lts, nsig));
                            }
                        }
                        linkedScore->doUndoRemoveElement(timeSig);
                        if (tSeg->empty()) {
                            linkedScore->doUndoRemoveElement(tSeg);
                        }
                    }
                }
            }
        }
    }
}

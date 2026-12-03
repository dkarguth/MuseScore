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

//! Editing commands on measures, systems, beams, stems, visibility and titles for
//! noqt::Document, as MuseScore's NotationInteraction and NotationActionController,
//! whose code this follows.

#include "documentimpl.h"

#include <map>

#include "engraving/dom/chord.h"
#include "engraving/dom/chordrest.h"
#include "engraving/dom/input.h"
#include "engraving/dom/measure.h"
#include "engraving/dom/note.h"
#include "engraving/dom/page.h"
#include "engraving/dom/rest.h"
#include "engraving/dom/select.h"
#include "engraving/dom/staff.h"
#include "engraving/dom/stafflines.h"
#include "engraving/editing/hymnaltools.h"
#include "engraving/editing/splitjoinmeasure.h"
#include "engraving/editing/undo.h"
#include "global/types/translatablestring.h"

using namespace muse;
using namespace mu::engraving;

namespace {
//! The messages of MuseScore's errors that these commands can give
std::string errorText(MsError error)
{
    switch (error) {
    case MsError::MS_NO_ERROR: return std::string();
    case MsError::NO_NOTE_SELECTED: return "Select a note first";
    case MsError::NO_CHORD_REST_SELECTED:
    case MsError::NO_NOTE_REST_SELECTED: return "Select a note or rest first";
    case MsError::NO_FLIPPABLE_SELECTED: return "Select something that can be flipped first";
    case MsError::NO_MEASURE_SELECTED: return "Select a measure first";
    case MsError::NO_STAFF_SELECTED: return "Select one or more staves first";
    case MsError::CANNOT_SPLIT_TUPLET:
    case MsError::CANNOT_SPLIT_MEASURE_TUPLET: return "A tuplet can't be split";
    case MsError::CANNOT_SPLIT_MEASURE_FIRST_BEAT: return "Can't split a measure at its first beat";
    case MsError::CANNOT_SPLIT_MEASURE_REPEAT: return "A measure repeat can't be split";
    case MsError::CANNOT_SPLIT_MEASURE_TOO_SHORT: return "The measure is too short to split there";
    case MsError::CANNOT_REMOVE_TIME_TUPLET: return "Can't delete part of a tuplet";
    case MsError::CANNOT_REMOVE_TIME_MEASURE_REPEAT: return "Can't delete part of a measure repeat";
    case MsError::CANNOT_JOIN_MEASURE_STAFFTYPE_CHANGE: return "Can't join measures with a staff type change between them";
    case MsError::CANNOT_EXPLODE_IMPLODE_LOCAL_TIMESIG: return "Can't implode across a local time signature";
    case MsError::DEST_TUPLET: return "Can't paste into a tuplet";
    case MsError::TUPLET_CROSSES_BAR: return "A tuplet can't cross a barline";
    case MsError::NO_DEST:
    case MsError::DEST_NO_CR: return "Select where to paste first";
    default: break;
    }
    return "That isn't possible here";
}

//! Measure of a single selection, else the last of the range (NotationInteraction::selectedMeasure)
Measure* selectedMeasure(const MasterScore* score)
{
    if (score->selection().isRange()) {
        Measure* first = nullptr;
        Measure* last = nullptr;
        score->selection().measureRange(&first, &last);
        return last;
    }
    EngravingItem* e = score->selection().element();
    return e ? e->findMeasure() : nullptr;
}

ChordRest* selectedNoteOrRest(const MasterScore* score)
{
    EngravingItem* e = score->selection().element();
    if (!e) {
        return nullptr;
    }
    if (e->isNote()) {
        return toNote(e)->chord();
    }
    return e->isRest() ? toChordRest(e) : nullptr;
}

//! NotationActionController::elementsFilterOptions and NotationElements::filterElements
void selectSimilar(MasterScore* score, bool sameStaff)
{
    EngravingItem* like = score->selection().element();
    ElementPattern pattern;
    pattern.type = static_cast<int>(like->type());
    if (like->isNote()) {
        pattern.subtype = toNote(like)->chord()->isGrace() ? -1 : like->subtype();
    } else if (like->isHairpinSegment()) {
        pattern.subtype = like->subtype();
        pattern.subtypeValid = true;
    }
    pattern.staffStart = sameStaff ? like->staffIdx() : muse::nidx;
    pattern.staffEnd = sameStaff ? like->staffIdx() + 1 : muse::nidx;
    pattern.voice = muse::nidx;
    score->scanElements([&pattern](EngravingItem* item) { Score::collectMatch(&pattern, item); });
    if (pattern.el.empty()) {
        return;
    }
    score->deselectAll();
    score->select(pattern.el, SelectType::ADD);
}
}

bool noqt::Document::Impl::canExecuteEditing(Command command) const
{
    const Selection& sel = score->selection();
    const bool any = !sel.elements().empty();
    switch (command) {
    case Command::SystemBreak:
    case Command::PageBreak:
    case Command::DoubleStem:
    case Command::ToggleVisible:
    case Command::MarkChorusStart:
        return any;
    case Command::SplitMeasure:
    case Command::SplitMeasureSystemBreak:
        return selectedNoteOrRest(score) != nullptr;
    case Command::JoinMeasures:
    case Command::Implode:
        return sel.isRange();
    case Command::TimeDelete:
        return any;
    case Command::BreakBeams:
        return any || score->inputState().noteEntryMode();
    case Command::AutoBeams:
        return any;
    case Command::SelectSimilar:
    case Command::SelectSimilarStaff:
        return sel.element() != nullptr;
    case Command::FillTitleFrame:
        return true;
    default:
        break;
    }
    return false;
}

bool noqt::Document::Impl::isEditingCommand(Command command)
{
    return command >= Command::SystemBreak && command <= Command::FillTitleFrame;
}

bool noqt::Document::Impl::executeEditing(Command command)
{
    MScore::setError(MsError::MS_NO_ERROR);
    auto undoable = [this](const char* name, const std::function<bool()>& edit) {
        score->startCmd(TranslatableString("undoableAction", name));
        const bool ok = edit();
        score->endCmd(!ok);
        return ok;
    };
    auto always = [&undoable](const char* name, const std::function<void()>& edit) {
        return undoable(name, [&edit]() { edit(); return true; });
    };

    bool ok = true;
    switch (command) {
    case Command::SystemBreak:
    case Command::PageBreak:
        always("Toggle layout break", [&]() {
            score->cmdToggleLayoutBreak(command == Command::SystemBreak ? LayoutBreakType::LINE : LayoutBreakType::PAGE);
        });
        break;
    case Command::SplitMeasure:
    case Command::SplitMeasureSystemBreak: {
        const Fraction tick = selectedNoteOrRest(score)->tick();
        SplitJoinMeasure::SplitOptions options;
        options.lineBreakBetween = command == Command::SplitMeasureSystemBreak;
        always("Split measure", [&]() { SplitJoinMeasure::splitMeasure(score, tick, options); });
        break;
    }
    case Command::JoinMeasures: {
        Measure* first = nullptr;
        Measure* last = nullptr;
        if (!score->selection().measureRange(&first, &last) || !first || !last) {
            ok = false;
            break;
        }
        always("Join measures", [&]() { SplitJoinMeasure::joinMeasures(score, first->tick(), last->tick()); });
        break;
    }
    case Command::DoubleStem:
        always("Double stem", [&]() { score->cmdDoubleStem(); });
        break;
    case Command::ToggleVisible:
        always("Toggle visible", [&]() { score->cmdToggleVisible(); });
        break;
    case Command::BreakBeams:
        if (score->inputState().noteEntryMode()) {
            // NotationNoteInput::toggleBreakBeams: for the notes entered next
            InputState& is = score->inputState();
            is.setBeamMode(is.beamMode() == BeamMode::NONE ? BeamMode::AUTO : BeamMode::NONE);
        } else {
            always("Break beams", [&]() { score->cmdSetBeamMode(BeamMode::NONE); });
        }
        break;
    case Command::AutoBeams:
        always("Automatic beams", [&]() { score->cmdSetBeamMode(BeamMode::AUTO); });
        break;
    case Command::MarkChorusStart: {
        // NotationInteraction::setChorusTagAtSelection
        ChordRest* cr = score->selection().isRange() ? score->selection().firstChordRest() : selectedNoteOrRest(score);
        if (!cr) {
            MScore::setError(MsError::NO_NOTE_REST_SELECTED);
            ok = false;
            break;
        }
        always("Mark chorus start", [&]() { hymnal::setChorusTag(score, cr); });
        break;
    }
    case Command::Implode:
        ok = undoable("Implode", [&]() { return score->cmdImplode(); });
        break;
    case Command::TimeDelete:
        always("Delete range", [&]() { score->cmdTimeDelete(); });
        break;
    case Command::SelectSimilar:
    case Command::SelectSimilarStaff:
        selectSimilar(score, command == Command::SelectSimilarStaff);
        break;
    case Command::FillTitleFrame:
        ok = undoable("Fill title frame from project properties", [&]() { return hymnal::fillTitleFrameFromProperties(score); });
        break;
    default:
        return false;
    }
    message = errorText(MScore::_error);
    MScore::setError(MsError::MS_NO_ERROR);
    return ok;
}

std::string noqt::Document::takeMessage()
{
    std::string text;
    text.swap(m->message);
    return text;
}

bool noqt::Document::canSplitMeasures() const
{
    return selectedMeasure(m->score) != nullptr;
}

int noqt::Document::selectedMeasureBeatUnit() const
{
    const Measure* measure = selectedMeasure(m->score);
    return measure ? measure->timesig().denominator() : 4;
}

bool noqt::Document::splitMeasures(const SplitMeasuresOptions& o)
{
    // NotationInteraction::splitSelectedMeasuresAt
    m->endEditText();
    MasterScore* score = m->score;
    Measure* first = nullptr;
    Measure* last = nullptr;
    if (score->selection().isRange()) {
        score->selection().measureRange(&first, &last);
    } else {
        first = last = selectedMeasure(score);
    }
    if (!first || !last) {
        m->message = errorText(MsError::NO_MEASURE_SELECTED);
        return false;
    }
    MScore::setError(MsError::MS_NO_ERROR);
    const Fraction startTick = first->tick();
    const Fraction endTick = last->endTick();
    const Fraction lastTick = last->tick();
    // the staves selected, to select the first halves on them afterwards (as a layout break leaves its measure selected)
    staff_idx_t staffStart = 0;
    staff_idx_t staffEnd = score->nstaves();
    if (score->selection().isRange()) {
        staffStart = score->selection().staffStart();
        staffEnd = score->selection().staffEnd();
    } else if (const EngravingItem* e = score->selection().element()) {
        staffStart = e->staffIdx();
        staffEnd = staffStart + 1;
    }
    SplitJoinMeasure::SplitOptions options;
    options.lineBreakBetween = o.systemBreak;
    options.excludeSecondFromCount = o.excludeSecondFromCount;
    score->startCmd(TranslatableString("undoableAction", "Split measures"));
    score->deselectAll();
    const int count = SplitJoinMeasure::splitMeasures(score, startTick, endTick, Fraction(o.amount, o.unit), o.fromEnd, options);
    score->endCmd(count == 0);
    m->message = errorText(MScore::_error);
    MScore::setError(MsError::MS_NO_ERROR);
    if (count == 0) {
        return false;
    }
    // the first half selected: from the first measure to the last one's first half
    Measure* firstHalf = score->tick2measure(startTick);
    Measure* lastHalf = score->tick2measure(lastTick);
    if (firstHalf && lastHalf && staffStart < staffEnd && staffEnd <= score->nstaves()) {
        score->select(firstHalf, SelectType::SINGLE, staffStart);
        score->select(lastHalf, SelectType::RANGE, staffEnd - 1);
    }
    m->repaint();
    return true;
}

// --- Clicks on measures, ranges ----------------------------------------------------

EngravingItem* noqt::Document::Impl::measureAt(size_t pageIdx, double x, double y, staff_idx_t& staff) const
{
    // NotationInteraction::hitMeasure, in page coordinates
    const Page* page = score->pages().at(pageIdx);
    const PointF pos(page->pos().x() + x, page->pos().y() + y);
    Segment* segment = nullptr;
    PointF offset;
    staff = muse::nidx;
    Measure* measure = score->pos2measure(pos, &staff, nullptr, &segment, &offset);
    if (!measure || staff == muse::nidx || staff >= score->nstaves()) {
        return nullptr;
    }
    return measure->staffLines(staff)->canvasHitShape().contains(pos) ? measure : nullptr;
}

bool noqt::Document::selectElement(const std::string& type, size_t n)
{
    m->endEditText();
    EngravingItem* found = nullptr;
    m->score->scanElements([&](EngravingItem* item) {
        if (type == item->typeName() && n-- == 0) {
            found = item;
        }
    });
    if (found) {
        m->score->select(found, SelectType::SINGLE, found->staffIdx());
        m->score->update();
    }
    return found != nullptr;
}

void noqt::Document::setShown(bool invisible, bool formatting, bool frames)
{
    m->score->setShowInvisible(invisible);
    m->score->setShowUnprintable(formatting);
    m->score->setShowFrames(frames);
    m->score->update();
    m->repaint();
}

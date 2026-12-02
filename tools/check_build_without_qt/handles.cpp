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

//! Handles for noqt::Document: shaping the selected slur or tie, a stem's length,
//! a beam's height, as NotationInteraction's grip editing (MuseScore's edit mode)

#include "documentimpl.h"

#include <cmath>

#include "engraving/dom/beam.h"
#include "engraving/dom/chord.h"
#include "engraving/dom/mscore.h"
#include "engraving/dom/page.h"
#include "engraving/dom/slur.h"
#include "engraving/dom/slurtie.h"
#include "engraving/dom/stem.h"
#include "engraving/editing/mscoreview.h"
#include "engraving/editing/undo.h"
#include "global/types/translatablestring.h"

using namespace muse;
using namespace mu::engraving;
using noqt::detail::pageIndex;
using noqt::detail::pageOf;

//! The engine calls back a view while a handle moves: a slur's end dragged onto
//! another note is attached there, and may then have another segment to edit
struct noqt::Document::Impl::HandleState : public MuseScoreView {
    Impl* impl = nullptr;
    EditData ed;
    EngravingItem* element = nullptr; // whose edit started in ed
    bool dragging = false;
    PointF start;   // canvas coordinates
    PointF last;

    explicit HandleState(Impl* i)
        : impl(i), ed(this)
    {
        setScore(i->score);
    }

    void dataChanged(const RectF&) override {}
    void updateAll() override {}
    void drawBackground(muse::draw::Painter*, const RectF&) const override {}
    double selectionProximity() const override { return impl->score->style().spatium() * 0.5; }

    void changeEditElement(EngravingItem* e) override
    {
        element = e;
        if (!ed.getData(e)) {
            e->startEdit(ed);
        }
        if (dragging) {
            e->startDragGrip(ed);
        }
        impl->score->select(e, SelectType::SINGLE);
    }

    //! The handles' squares, in canvas coordinates, as NotationInteraction's drawing sets them
    void updateGrips()
    {
        const Page* page = pageOf(element);
        const PointF offset = page ? page->pos() : PointF();
        const std::vector<PointF> positions = element->gripsPositions(ed);
        ed.grips = static_cast<int>(positions.size());
        ed.grip.resize(positions.size());
        for (size_t i = 0; i < positions.size(); ++i) {
            ed.grip[i] = RectF(-1.0, -1.0, 2.0, 2.0).translated(positions[i] + offset);
        }
    }

    //! Where the engine looks for a note to attach a dragged end to. A tie's end
    //! is moved without undo, so ties don't look (they stay on their notes); a slur
    //! only takes notes of its own voice (one to another voice or staff isn't drawn
    //! or saved as such).
    PointF lookAt(const PointF& canvas) const
    {
        const PointF nowhere(-1.0e7, -1.0e7);
        if (element->isTieSegment()) {
            return nowhere;
        }
        if (element->isSlurSegment()) {
            const EngravingItem* e = elementNear(canvas);
            const Slur* slur = toSlurSegment(element)->slur();
            const track_idx_t track = ed.curGrip == Grip::START ? slur->track() : slur->track2();
            if (e && e->isNote() && e->track() != track) {
                return nowhere;
            }
        }
        return canvas;
    }
};

namespace {
bool hasHandles(const EngravingItem* e)
{
    if (e->isSlurSegment() || e->isTieSegment()) {
        return true;
    }
    if (e->isStem()) {
        const Chord* chord = toStem(e)->chord();
        return chord && !chord->beam(); // the beam sets its length
    }
    if (e->isBeam()) {
        return !toBeam(e)->beamFragments().empty() && !toBeam(e)->elements().empty();
    }
    return false;
}

//! What dragging the element itself moves
Grip bodyGrip(const EngravingItem* e)
{
    if (e->isSlurTieSegment()) {
        return Grip::DRAG;
    }
    if (e->isBeam()) {
        return Grip::MIDDLE;
    }
    return Grip::START; // a stem's end
}
}

EngravingItem* noqt::Document::Impl::handleElement() const
{
    if (!handleState) {
        handleState = std::make_shared<HandleState>(const_cast<Impl*>(this));
    }
    HandleState& st = *handleState;
    if (st.dragging) {
        return st.element;
    }
    EngravingItem* e = score->selection().element();
    if (!e || !hasHandles(e) || !pageOf(e) || score->inputState().noteEntryMode() || editedText()) {
        st.element = nullptr;
        return nullptr;
    }
    if (st.element != e) {
        st.ed.clear();
        st.element = e;
        st.ed.grips = e->gripsCount();
        st.ed.grip.resize(static_cast<size_t>(st.ed.grips));
        st.ed.curGrip = e->defaultGrip();
        e->startEdit(st.ed);
    }
    st.updateGrips();
    if (st.ed.grips == 0) {
        return nullptr;
    }
    if (int(st.ed.curGrip) < 0 || int(st.ed.curGrip) >= st.ed.grips) {
        st.ed.curGrip = Grip(0);
    }
    return e;
}

std::vector<noqt::Document::Handle> noqt::Document::handles() const
{
    std::vector<Handle> result;
    EngravingItem* e = m->handleElement();
    if (!e) {
        return result;
    }
    const EditData& ed = m->handleState->ed;
    const size_t page = pageIndex(m->score, pageOf(e));
    const PointF offset = pageOf(e)->pos();
    for (int i = 0; i < ed.grips; ++i) {
        Handle h;
        h.page = page;
        h.x = ed.grip[i].center().x() - offset.x();
        h.y = ed.grip[i].center().y() - offset.y();
        h.current = Grip(i) == ed.curGrip;
        result.push_back(h);
    }
    return result;
}

int noqt::Document::handleAt(size_t page, double x, double y, double tolerance) const
{
    const std::vector<Handle> list = handles();
    int best = -1;
    double bestDistance = tolerance;
    for (size_t i = 0; i < list.size(); ++i) {
        const double d = std::max(std::abs(list[i].x - x), std::abs(list[i].y - y));
        if (list[i].page == page && d <= bestDistance) {
            best = static_cast<int>(i);
            bestDistance = d;
        }
    }
    return best;
}

bool noqt::Document::startHandleDrag(size_t pageIdx, double x, double y, int handle)
{
    EngravingItem* e = m->handleElement();
    if (!e || m->handleState->dragging || pageIdx >= m->score->pages().size()) {
        return false;
    }
    Impl::HandleState& st = *m->handleState;
    if (handle >= st.ed.grips) {
        return false;
    }
    st.ed.curGrip = handle < 0 ? bodyGrip(e) : Grip(handle);
    const PointF canvas = m->score->pages().at(pageIdx)->pos() + PointF(x, y);
    st.start = st.last = canvas;
    st.ed.modifiers = {};
    st.ed.pos = st.lookAt(canvas);
    st.ed.delta = st.ed.evtDelta = st.ed.moveDelta = PointF();
    m->score->startCmd(TranslatableString("undoableAction", "Drag handle"));
    e->startDragGrip(st.ed);
    st.dragging = true;
    return true;
}

void noqt::Document::dragHandle(size_t pageIdx, double x, double y)
{
    if (!m->handleState || !m->handleState->dragging || pageIdx >= m->score->pages().size()) {
        return;
    }
    Impl::HandleState& st = *m->handleState;
    const PointF canvas = m->score->pages().at(pageIdx)->pos() + PointF(x, y);
    const PointF delta = canvas - st.last;
    if (delta.isNull()) {
        return;
    }
    st.ed.lastPos = st.lookAt(st.last);
    st.ed.delta = st.ed.evtDelta = delta;
    st.ed.moveDelta = canvas - st.start;
    st.ed.pos = st.lookAt(canvas);
    st.last = canvas;
    st.element->dragGrip(st.ed); // (may change st.element: changeEditElement)
    m->score->update();
    m->repaint();
}

void noqt::Document::endHandleDrag()
{
    if (!m->handleState || !m->handleState->dragging) {
        return;
    }
    Impl::HandleState& st = *m->handleState;
    st.element->endDragGrip(st.ed);
    st.element->endEdit(st.ed);
    st.dragging = false;
    m->score->setLayoutAll(); // (a slur moved to other notes can change the systems: as when reopened)
    m->score->endCmd();
    m->repaint();
}

bool noqt::Document::isDraggingHandle() const
{
    return m->handleState && m->handleState->dragging;
}

bool noqt::Document::handleKey(HandleKey key, bool shift, bool ctrl, bool alt)
{
    EngravingItem* e = m->handleElement();
    if (!e || m->handleState->dragging) {
        return false;
    }
    Impl::HandleState& st = *m->handleState;
    MasterScore* score = m->score;
    EditData& ed = st.ed;
    ed.modifiers = {};

    switch (key) {
    case HandleKey::NextHandle:
        e->nextGrip(ed);
        return true;
    case HandleKey::PrevHandle:
        e->prevGrip(ed);
        return true;
    case HandleKey::Home: {
        // the current handle where the layout puts it
        score->startCmd(TranslatableString("undoableAction", "Reset handle"));
        if (e->isSlurTieSegment() && ed.curGrip == Grip::DRAG) {
            e->undoResetProperty(Pid::OFFSET); // (the middle moves it all)
        } else if (e->isSlurTieSegment()) {
            ed.key = Key_Home;
            e->edit(ed);
        } else if (e->isStem()) {
            e->undoChangeProperty(Pid::USER_LEN, Spatium(0.0));
        } else if (e->isBeam() && toBeam(e)->userModified()) {
            Beam* beam = toBeam(e);
            beam->undoChangeProperty(Pid::BEAM_POS, PropertyValue::fromValue(beam->beamPos()));
            beam->undoChangeProperty(Pid::USER_MODIFIED, false);
        }
        score->endCmd();
        m->repaint();
        return true;
    }
    default:
        break;
    }

    if (shift) {
        // a slur's end to the next or previous note: SlurSegment::edit (not to
        // another voice, Up and Down: see lookAt())
        if (!e->isSlurSegment() || key == HandleKey::Up || key == HandleKey::Down) {
            return false;
        }
        static const int keys[] = { Key_Left, Key_Right, Key_Up, Key_Down };
        ed.key = keys[static_cast<int>(key)];
        ed.modifiers = ShiftModifier;
        if (ctrl) {
            ed.modifiers |= ControlModifier;
        }
        if (!e->isEditAllowed(ed)) {
            ed.modifiers = {};
            return false;
        }
        Slur* slur = toSlurSegment(e)->slur();
        score->startCmd(TranslatableString("undoableAction", "Move slur end"));
        // (not onto or past the note where it ends: a slur of no length, or backwards;
        // ends in two voices can pass each other)
        const bool ok = e->edit(ed) && slur->startCR() && slur->endCR() && slur->startCR()->tick() < slur->endCR()->tick();
        score->setLayoutAll();
        score->endCmd(!ok);
        ed.modifiers = {};
        if (!ok) {
            // back to the segment that was selected (the edit may have selected another)
            score->deselectAll();
            m->keepSelected(e);
        }
        m->repaint();
        return ok;
    }

    // as NotationInteraction::handleKeyPress: the current handle a step
    const double step = e->spatium() * (ctrl ? MScore::nudgeStep10 : alt ? MScore::nudgeStep50 : MScore::nudgeStep);
    PointF delta;
    switch (key) {
    case HandleKey::Left: delta = PointF(-step, 0.0);
        break;
    case HandleKey::Right: delta = PointF(step, 0.0);
        break;
    case HandleKey::Up: delta = PointF(0.0, -step);
        break;
    case HandleKey::Down: delta = PointF(0.0, step);
        break;
    default:
        return false;
    }
    ed.delta = ed.evtDelta = ed.moveDelta = delta;
    ed.pos = st.lookAt(ed.grip[int(ed.curGrip)].center() + delta);
    score->startCmd(TranslatableString("undoableAction", "Keystroke edit"));
    st.dragging = true; // (a slur's end can move to another segment, as when dragged)
    st.element->startDragGrip(ed);
    st.element->dragGrip(ed);
    st.element->endDragGrip(ed);
    st.dragging = false;
    score->setLayoutAll();
    score->endCmd();
    m->repaint();
    return true;
}

bool noqt::Document::canResetShapes() const
{
    return !m->score->selection().isNone() && !m->editedText() && !isDraggingHandle();
}

bool noqt::Document::resetShapes()
{
    if (!canResetShapes()) {
        return false;
    }
    // as NotationInteraction::resetShapesAndPosition
    auto resetItem = [](EngravingItem* item) {
        item->reset();
        if (item->isSpanner()) {
            for (SpannerSegment* segment : toSpanner(item)->spannerSegments()) {
                segment->reset();
            }
        }
    };
    MasterScore* score = m->score;
    const auto before = score->undoStack()->currentIndex();
    score->startCmd(TranslatableString("undoableAction", "Reset shapes and positions"));
    if (EngravingItem* e = score->selection().element()) {
        resetItem(e);
    } else {
        for (EngravingItem* e : score->selection().elements()) {
            resetItem(e);
        }
    }
    score->endCmd();
    if (score->undoStack()->currentIndex() == before) {
        return false;
    }
    m->repaint();
    return true;
}

void noqt::Document::Impl::keepSelected(EngravingItem* e)
{
    if (!e || !score->selection().isNone()) {
        return;
    }
    bool found = false;
    score->scanElements([&](EngravingItem* item) {
        found = found || item == e;
    });
    if (found && hasHandles(e)) {
        score->select(e, SelectType::SINGLE);
    }
}

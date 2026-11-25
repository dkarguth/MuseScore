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

#include "measurelayoutclipboard.h"

#include "global/io/buffer.h"

#include "dom/masterscore.h"
#include "dom/measure.h"
#include "dom/mscore.h"
#include "dom/score.h"
#include "dom/segment.h"
#include "dom/select.h"

#include "rw/xmlreader.h"
#include "rw/xmlwriter.h"

#include "log.h"

using namespace mu::engraving;
using muse::ByteArray;

static constexpr int LAYOUT_FORMAT_VERSION = 1;

MeasureLayoutClipboard::Layout MeasureLayoutClipboard::read(const Selection& selection)
{
    Layout layout;
    if (!selection.isRange()) {
        return layout;
    }

    const Score* score = selection.score();
    const Fraction tickStart = selection.tickStart();
    const Fraction tickEnd = selection.tickEnd();

    Measure* m = score->tick2measure(tickStart);
    if (!m || m->tick() != tickStart) {
        return layout;
    }

    Fraction lastEnd;
    for (; m && m->tick() < tickEnd; m = m->nextMeasure()) {
        MeasureInfo info;
        info.ticks = m->ticks();
        info.irregular = m->irregular();
        info.userStretch = m->userStretch();
        info.lineBreak = m->lineBreak();
        info.pageBreak = m->pageBreak();
        info.sectionBreak = m->sectionBreak();
        info.noBreak = m->noBreak();
        layout.push_back(info);
        lastEnd = m->endTick();
    }

    if (lastEnd != tickEnd) {
        // selection ends in the middle of a measure
        layout.clear();
    }

    return layout;
}

ByteArray MeasureLayoutClipboard::toMimeData(const Layout& layout)
{
    muse::io::Buffer buffer;
    buffer.open(muse::io::IODevice::WriteOnly);
    XmlWriter xml(&buffer);
    xml.startDocument();
    xml.startElement("MeasureLayout", { { "version", LAYOUT_FORMAT_VERSION } });
    for (const MeasureInfo& info : layout) {
        XmlWriter::Attributes attrs = { { "len", info.ticks.toString() } };
        if (info.irregular) {
            attrs.push_back({ "irregular", 1 });
        }
        if (info.userStretch != 1.0) {
            attrs.push_back({ "stretch", info.userStretch });
        }
        if (info.lineBreak) {
            attrs.push_back({ "lineBreak", 1 });
        }
        if (info.pageBreak) {
            attrs.push_back({ "pageBreak", 1 });
        }
        if (info.sectionBreak) {
            attrs.push_back({ "sectionBreak", 1 });
        }
        if (info.noBreak) {
            attrs.push_back({ "noBreak", 1 });
        }
        xml.tag("Measure", attrs);
    }
    xml.endElement();
    xml.flush();
    return buffer.data();
}

MeasureLayoutClipboard::Layout MeasureLayoutClipboard::fromMimeData(const ByteArray& data)
{
    Layout layout;
    XmlReader e(data);
    while (e.readNextStartElement()) {
        if (e.name() != "MeasureLayout" || e.intAttribute("version", 0) != LAYOUT_FORMAT_VERSION) {
            e.skipCurrentElement();
            continue;
        }
        while (e.readNextStartElement()) {
            if (e.name() != "Measure") {
                e.skipCurrentElement();
                continue;
            }
            MeasureInfo info;
            info.ticks = Fraction::fromString(e.attribute("len"));
            info.irregular = e.intAttribute("irregular", 0);
            info.userStretch = e.doubleAttribute("stretch", 1.0);
            info.lineBreak = e.intAttribute("lineBreak", 0);
            info.pageBreak = e.intAttribute("pageBreak", 0);
            info.sectionBreak = e.intAttribute("sectionBreak", 0);
            info.noBreak = e.intAttribute("noBreak", 0);
            e.skipCurrentElement();
            if (!info.ticks.isValid() || info.ticks <= Fraction(0, 1)) {
                return {};
            }
            layout.push_back(info);
        }
    }
    return layout;
}

bool MeasureLayoutClipboard::paste(Score* score, const ByteArray& staffListData, const Layout& layout)
{
    if (layout.empty() || staffListData.empty()) {
        MScore::setError(MsError::NO_MEASURE_LAYOUT_IN_CLIPBOARD);
        return false;
    }

    // Resolve the destination before modifying anything (the selection may
    // reference elements that get removed when measures are resized)
    const Selection& sel = score->selection();
    Fraction dstTick;
    staff_idx_t dstStaff = 0;
    if (sel.isRange()) {
        dstTick = sel.tickStart();
        dstStaff = sel.staffStart();
    } else if (sel.isSingle()) {
        EngravingItem* e = sel.element();
        if (!e->findMeasure()) {
            MScore::setError(MsError::DEST_NOT_MEASURE_START);
            return false;
        }
        dstTick = e->isMeasure() ? toMeasure(e)->tick() : e->tick();
        dstStaff = e->staffIdx();
    } else {
        MScore::setError(MsError::NO_DEST);
        return false;
    }

    Measure* dstMeasure = score->tick2measure(dstTick);
    if (!dstMeasure || dstMeasure->tick() != dstTick) {
        MScore::setError(MsError::DEST_NOT_MEASURE_START);
        return false;
    }

    score->deselectAll();

    // Make sure there are enough destination measures
    {
        size_t available = 0;
        for (Measure* m = dstMeasure; m && available < layout.size(); m = m->nextMeasure()) {
            ++available;
        }
        if (available < layout.size()) {
            score->masterScore()->appendMeasures(static_cast<int>(layout.size() - available));
        }
    }

    // Resize destination measures to match the source
    Fraction tick = dstTick;
    for (const MeasureInfo& info : layout) {
        Measure* m = score->tick2measure(tick);
        IF_ASSERT_FAILED(m && m->tick() == tick) {
            return false;
        }
        if (m->ticks() != info.ticks) {
            m->adjustToLen(info.ticks);
        }
        tick += info.ticks;
    }

    // Paste the music itself
    Segment* dstSegment = score->tick2segment(dstTick, true, SegmentType::ChordRest);
    if (!dstSegment) {
        MScore::setError(MsError::NO_DEST);
        return false;
    }
    XmlReader xml(staffListData);
    if (!score->pasteStaff(xml, dstSegment, dstStaff)) {
        return false;
    }

    // Apply breaks and other layout properties
    tick = dstTick;
    for (const MeasureInfo& info : layout) {
        Measure* m = score->tick2measure(tick);
        if (!m) {
            break;
        }
        tick += m->ticks();

        if (m->irregular() != info.irregular) {
            m->undoChangeProperty(Pid::IRREGULAR, info.irregular);
        }
        if (m->userStretch() != info.userStretch) {
            m->undoChangeProperty(Pid::USER_STRETCH, info.userStretch);
        }

        // Remove breaks the source didn't have, then add those it did
        if (!info.lineBreak) {
            m->undoSetBreak(false, LayoutBreakType::LINE);
        }
        if (!info.pageBreak) {
            m->undoSetBreak(false, LayoutBreakType::PAGE);
        }
        if (!info.sectionBreak) {
            m->undoSetBreak(false, LayoutBreakType::SECTION);
        }
        if (!info.noBreak) {
            m->undoSetBreak(false, LayoutBreakType::NOBREAK);
        }
        if (info.lineBreak) {
            m->undoSetBreak(true, LayoutBreakType::LINE);
        }
        if (info.pageBreak) {
            m->undoSetBreak(true, LayoutBreakType::PAGE);
        }
        if (info.sectionBreak) {
            m->undoSetBreak(true, LayoutBreakType::SECTION);
        }
        if (info.noBreak) {
            m->undoSetBreak(true, LayoutBreakType::NOBREAK);
        }
    }

    return true;
}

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
#pragma once

//! The engine side of noqt::Document, shared by the files implementing it
//! (noqtengine.cpp, textediting.cpp). Not for the UI, which only sees noqtengine.h.

#include <functional>
#include <map>
#include <memory>
#include <set>
#include <vector>

#include "draw/painter.h"
#include "draw/types/drawdata.h"
#include "engraving/dom/lyrics.h"
#include "engraving/dom/masterscore.h"
#include "engraving/dom/textbase.h"
#include "engraving/editing/editdata.h"

#include "noqtengine.h"
#include "raster.h"

struct noqt::Document::Impl {
    mu::engraving::MasterScore* score = nullptr;
    std::vector<std::shared_ptr<muse::draw::DrawData> > pages; // recorded drawing, one per page
    mutable std::unique_ptr<PageRasterizer> rasterizer;
    size_t savedUndoIndex = 0; // undo stack position when opened or last saved
    size_t revision = 0;       // counts repaint()s
    std::string message;       // why the last command failed, for the user

    //! The text being edited (lyrics), as NotationInteraction's m_editData
    mu::engraving::EditData editData;
    //! handles.cpp: the selected slur, tie, stem or beam being shaped, as
    //! NotationInteraction's grip editing (with a view for the engine to call back)
    struct HandleState;
    mutable std::shared_ptr<HandleState> handleState;
    //! The selected element with handles (its edit started), or null
    mu::engraving::EngravingItem* handleElement() const;
    //! After undo or redo: the slur, tie, stem or beam being shaped stays selected (undo
    //! doesn't keep such a selection), if it is still in the score
    void keepSelected(mu::engraving::EngravingItem* e);

    bool autoVerseNumbers = true;
    bool followSoprano = false; // see Document::setFollowSoprano
    muse::String verseNumber;  // put in the edited lyric when its edit started, if any ("2. ")

    ~Impl() { delete score; }

    //! Paints each page as on screen into recorded draw commands, replayed by renders.
    //! The selection isn't drawn: the UI shows it over the page.
    void repaint();

    //! The text being edited, if any
    mu::engraving::TextBase* editedText() const;
    //! The number a new lyric starts with: on the song's first note, if there are several verses
    muse::String newVerseNumber(const mu::engraving::Lyrics* lyrics) const;
    //! Starts editing a text (selected, cursor at the end), ending any other edit
    void startEditText(mu::engraving::TextBase* text);
    //! Ends editing (an empty text is removed, as in MuseScore)
    void endEditText();
    //! textediting.cpp: Document::startLyrics(); dsWords: startDSWords() (in italics, with a segno)
    bool startLyricsIn(bool dsWords);

    void relayoutAfterUndo();

    //! properties.cpp: measures' actual lengths (nominal: as their time signature says)
    bool setMeasureLengths(const std::vector<mu::engraving::EngravingItem*>& measures, mu::engraving::Fraction length, bool nominal = false);

    //! addnotation.cpp: applies an element to the selection, as a click in a palette does
    bool applyElement(mu::engraving::EngravingItem* element);

    //! textformat.cpp: a change to the edited text, or the selected ones
    bool formatTexts(const std::function<void(mu::engraving::TextBase*)>& change);

    //! styles.cpp: lays out and paints again; ends the command if it is this change's own
    void styleChanged(bool endCommand);

    // scoreediting.cpp: the commands from SystemBreak to FillTitleFrame
    static bool isEditingCommand(Command command);
    bool canExecuteEditing(Command command) const;
    bool executeEditing(Command command);
    //! The measure (and staff) whose staff lines are at a page position
    mu::engraving::EngravingItem* measureAt(size_t page, double x, double y, mu::engraving::staff_idx_t& staff) const;

    //! Draws one page: as on screen (with the formatting marks), or as printed
    //! `extra`: draws more on the page, over the score (e.g. a presentation's headers)
    std::shared_ptr<muse::draw::DrawData> paintPage(size_t page, bool printing,
                                                    const std::function<void(muse::draw::Painter&)>& extra = nullptr) const;
};

namespace noqt::detail {
const mu::engraving::Page* pageOf(const mu::engraving::EngravingItem* e);
size_t pageIndex(const mu::engraving::MasterScore* score, const mu::engraving::Page* page);
//! styles.cpp: forgets what the style dialog kept about a score (when it is closed)
void forgetStyleState(const mu::engraving::MasterScore* score);
}

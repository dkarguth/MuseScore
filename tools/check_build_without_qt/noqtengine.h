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

//! The engraving engine without Qt, behind a plain C++ interface.
//!
//! This header deliberately includes nothing from MuseScore, so UI toolkits
//! (wxWidgets, Win32, ...) can use it without their headers meeting the
//! engine's (macros like wx's `_()` would clash).

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "renderstats.h"

namespace noqt {
struct FontSubstitute {
    std::string missing;   // family a score asks for
    std::string installed; // installed family to use instead
};

struct EngineOptions {
    std::vector<FontSubstitute> substitutes;
    //! Folder laid out like the source tree, holding the engine's resources
    //! (src/engraving/engraving.qrc, data/, fonts...). Empty: the source tree
    //! this was built from.
    std::string resourceRoot;
};

struct EngineInfo {
    size_t systemFontFamilies = 0;
};

//! Registers the engine's services; call once per process before opening documents
bool initEngine(const EngineOptions& options, std::string& error, EngineInfo* info = nullptr);

//! Engraving units per inch (page sizes are in these units)
constexpr double UNITS_PER_INCH = 1200.0;

struct PageInfo {
    double width = 0.0;  // engraving units
    double height = 0.0;
    size_t systems = 0;
    size_t measures = 0;
};

//! A rectangle on a page, in engraving units, page coordinates
struct PageRect {
    size_t page = 0;
    double x = 0.0;
    double y = 0.0;
    double width = 0.0;
    double height = 0.0;
};

//! Editing commands, as in MuseScore (the UI decides which keys run them)
enum class Command {
    // Selection
    NextChord, PrevChord, NextMeasure, PrevMeasure,   // move the selection (and note input position)
    UpInChord, DownInChord,                           // note above/below in the chord
    NextStaff, PrevStaff,
    ExtendNextChord, ExtendPrevChord, ExtendNextMeasure, ExtendPrevMeasure, // range selection
    Escape,                                           // leave note input, else clear the selection

    // Changing the selection (also in note input: the note just entered)
    PitchUp, PitchDown, OctaveUp, OctaveDown,         // chromatic
    Delete,                                           // notes become rests
    Sharp, Flat, Natural,                             // toggles; in note input, for the next note
    Tie, Dot,
    Voice1, Voice2, Voice3, Voice4,                   // move the selection / note input to a voice

    // Durations: the selection, or the next note in note input
    Duration64, Duration32, Duration16, Duration8, Duration4, Duration2, Duration1, DurationBreve,

    // Note input
    ToggleNoteInput,
    NoteC, NoteD, NoteE, NoteF, NoteG, NoteA, NoteB,  // enter a note (starts note input if needed)
    ChordC, ChordD, ChordE, ChordF, ChordG, ChordA, ChordB, // add the note to the current chord
    Rest,                                             // enter a rest (outside note input: selection to rests)
};

//! Where the next note goes in note input, drawn by the UI
struct InputCursor {
    bool visible = false;
    PageRect rect;
    int voice = 0;   // 0-3
};

//! A loaded, laid-out score
class Document
{
public:
    static std::unique_ptr<Document> open(const std::string& path, std::string& error);
    ~Document();

    std::string title() const;
    size_t staffCount() const;
    size_t measureCount() const;
    size_t pageCount() const;
    PageInfo page(size_t index) const;

    // --- Editing (the proof of concept: selection, pitch, undo/redo) ---

    //! Selects the topmost selectable element at (x, y) on a page (engraving units,
    //! page coordinates). Returns false, with nothing selected, if there is none.
    bool selectAt(size_t page, double x, double y);
    void clearSelection();
    bool hasSelection() const;
    std::vector<PageRect> selectionRects() const;
    std::string selectionDescription() const;

    //! Runs a command; false if it doesn't apply now (e.g. nothing selected), so the
    //! UI can use the key for something else (like scrolling)
    bool execute(Command command);
    bool canExecute(Command command) const;

    bool isNoteInputMode() const;
    InputCursor inputCursor() const;
    //! e.g. "Quarter, voice 1, sharp"
    std::string inputStateDescription() const;

    //! Changes whenever the score changed and the pages were painted again
    size_t revision() const;
    bool canUndo() const;
    bool canRedo() const;
    bool undo();
    bool redo();

    //! Changed since it was opened or last saved
    bool isModified() const;

    //! Saves the score as .mscz (score and style; no thumbnail)
    bool save(const std::string& path, std::string& error);

    bool writeSvg(size_t page, const std::string& path, RenderStats& stats) const;

    //! Renders a page (or the part of it starting at originX/Y, in engraving units)
    //! into a 24-bit RGB buffer. scale: pixels per engraving unit.
    void renderRgb(size_t page, double scale, double originX, double originY,
                   uint8_t* rgb, int width, int height, int stride, RenderStats& stats) const;

private:
    Document();
    struct Impl;
    std::unique_ptr<Impl> m;
};
}

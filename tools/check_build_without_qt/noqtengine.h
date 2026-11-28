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

    // Measures
    AppendMeasure,                                    // one measure at the end of the score
    InsertMeasure,                                    // one measure before the selection
    DeleteMeasures,                                   // the measures of the selection
};

//! A new score (File > New): a template score emptied and given these settings, as
//! MuseScore's New Score wizard does. The template keeps its staves, style and title
//! frame, with its formatting; the title, composer and lyricist given replace the
//! frame's texts, and empty ones keep the template's.
struct NewScoreOptions {
    std::string templatePath;   // a .mscz or .mscx; empty: MuseScore's SATB closed score template
    std::string title;
    std::string composer;
    std::string lyricist;
    int keyFifths = 0;          // -7 (7 flats) to 7 (7 sharps)
    int timeNumerator = 4;
    int timeDenominator = 4;
    int measures = 16;
    enum class Paper {
        Template,               // the template's page size
        Letter,
        A4,
    };
    Paper paper = Paper::Template;
};

//! A template's key and time signature (from its first measure), as defaults for a new score
bool readTemplateDefaults(const std::string& templatePath, NewScoreOptions& options, std::string& error);

//! What a note input toolbar shows pressed, as MuseScore's: in note input, the
//! input state; otherwise what the selection has in common
struct InputStatus {
    bool noteInput = false;
    Command duration = Command::Duration4;
    bool hasDuration = false;   // false: none in common (or nothing selected)
    int dots = 0;
    enum class Accidental {
        None, Sharp, Flat, Natural,
    };
    Accidental accidental = Accidental::None;
    bool rest = false;          // only rests selected (in note input: rest mode)
    bool tie = false;           // the selected notes are all tied to the next
    int voice = -1;             // 0-3; -1: none in common
};

//! A file among the engine's resources, by its path in the source tree
//! (e.g. "src/framework/ui/data/MusescoreIcon.ttf")
std::string resourcePath(const std::string& relative);

//! Renders one glyph of a font file as 8-bit coverage (0 = transparent), its ink
//! centred in a box x box square, at pixelSize (scaled down to fit if needed).
//! For toolbar icons from MuseScore's icon font.
bool renderGlyph(const std::string& fontPath, uint32_t codepoint, int pixelSize, int box, std::vector<uint8_t>& coverage);

//! Where the next note goes in note input, drawn by the UI
struct InputCursor {
    bool visible = false;
    PageRect rect;
    int voice = 0;   // 0-3
};

//! A note to sound: times in seconds from where playback starts; tied notes are one
struct PlayNote {
    double start = 0.0;
    double duration = 0.0;
    int pitch = 60;     // MIDI pitch, as played (60 = middle C)
    int staff = 0;
    int voice = 0;
};

//! Where the music is at a time: a line through the system at a chord's position,
//! for a playback cursor
struct PlayPosition {
    double time = 0.0;
    PageRect cursor;    // width 0: a vertical line
};

//! The score as it sounds: repeats played out, the tempo marks applied
struct Playback {
    std::vector<PlayNote> notes;
    std::vector<PlayPosition> positions; // in time order
    double length = 0.0;
};

//! A loaded, laid-out score
class Document
{
public:
    static std::unique_ptr<Document> open(const std::string& path, std::string& error);
    //! A new, unsaved score
    static std::unique_ptr<Document> create(const NewScoreOptions& options, std::string& error);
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

    //! Adds measures at the end of the score, or before the selection; false if
    //! nothing changed (e.g. nothing selected to insert before)
    bool addMeasures(int count, bool beforeSelection);
    bool deleteSelectedMeasures();

    bool isNoteInputMode() const;
    InputCursor inputCursor() const;
    //! e.g. "Quarter, voice 1, sharp"
    std::string inputStateDescription() const;
    InputStatus inputStatus() const;

    // --- Playback ---

    //! The score from the selection (or the start, if nothing is selected / fromStart)
    Playback playback(bool fromStart) const;
    //! The pitches of the selected notes' chords, to sound them while editing
    //! (empty for a range or rests)
    std::vector<int> selectedPitches() const;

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

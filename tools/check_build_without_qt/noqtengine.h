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

enum class EditCommand {
    PitchUp,   // chromatic, like the Up arrow in MuseScore
    PitchDown,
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

    //! Applies an edit to the selection as one undoable step; false if nothing changed
    bool apply(EditCommand command);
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

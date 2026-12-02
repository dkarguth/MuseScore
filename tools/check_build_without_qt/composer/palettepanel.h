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

#include <functional>
#include <map>
#include <set>
#include <string>
#include <vector>

#include <wx/scrolwin.h>
#include <wx/srchctrl.h>
#include <wx/wx.h>

class PaletteCells;

//! MuseScore's palettes: sections of cells; a click adds what is in a cell to the
//! selection, and a cell can be dragged onto the score
class PalettePanel : public wxPanel
{
public:
    PalettePanel(wxWindow* parent);

    std::function<void(const std::string& id)> onApply;
    //! Dropped at a screen position
    std::function<void(const std::string& id, const wxPoint& screen)> onDrop;
    //! Whether it can be dropped at a screen position
    std::function<bool(const wxPoint& screen)> canDrop;
    std::function<wxString(const std::string& id)> toolTip;
    //! The keyboard goes back to the score
    std::function<void()> onDone;

    //! The sections that are open, one per line, to remember them
    wxString openSections() const;
    void setOpenSections(const wxString& sections);

    //! For a mouse wheel turned over the panel (Windows sends it to the focused window)
    void scrollBy(int steps);
    void focusSearch() { m_search->SetFocus(); }

private:
    void OnSearch(wxCommandEvent&);
    void OnCancelSearch(wxCommandEvent&);
    void OnSearchKey(wxKeyEvent& event);

    wxSearchCtrl* m_search = NULL;
    PaletteCells* m_cells = NULL;
};

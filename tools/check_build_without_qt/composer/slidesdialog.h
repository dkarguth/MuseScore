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

#include <wx/wx.h>

#include "../noqtengine.h"

#include <wx/spinctrl.h>

//! Format > Convert to Slides, as MuseScore's dialog
class SlidesDialog : public wxDialog
{
public:
    enum Size { Wide, Standard, Custom };   // 16:9, 4:3

    SlidesDialog(wxWindow* parent, const noqt::SlidesInfo& info, const noqt::SlidesOptions& last, int size);
    //! The options chosen; false if a number can't be read (and says so)
    bool read(noqt::SlidesOptions& options);
    int size() const;

private:
    void updateVerses();
    void updateSize();
    void OnLines(wxSpinEvent&);
    void OnSize(wxCommandEvent&);
    void OnOk(wxCommandEvent&);

    const noqt::SlidesInfo m_info;
    noqt::SlidesOptions m_options;
    wxSpinCtrl* m_verses = NULL;
    wxSpinCtrl* m_lines = NULL;
    wxStaticText* m_detected = NULL;
    wxChoice* m_size = NULL;
    wxTextCtrl* m_width = NULL;
    wxTextCtrl* m_height = NULL;
    wxCheckBox* m_expand = NULL;
    wxCheckBox* m_breaks = NULL;
    wxCheckBox* m_frames = NULL;
    wxCheckBox* m_perVerse = NULL;
    wxCheckBox* m_chorus = NULL;
    wxSpinCtrl* m_measures = NULL;
    wxCheckBox* m_manual = NULL;
    wxCheckBox* m_numbers = NULL;
    wxCheckBox* m_spacing = NULL;
    wxTextCtrl* m_staffSpace = NULL;
    wxTextCtrl* m_lyricsSize = NULL;
    wxCheckBox* m_bold = NULL;
    wxCheckBox* m_evenOut = NULL;

    DECLARE_EVENT_TABLE()
};

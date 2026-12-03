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

class wxSpinCtrl;

//! File > Export Presentation: which files to make from a slides score, and where
class PresentationDialog : public wxDialog
{
public:
    PresentationDialog(wxWindow* parent, const noqt::PresentationOptions& options, const wxString& folder, const wxString& title);
    noqt::PresentationOptions options() const;
    wxString folder() const;

private:
    void OnBrowse(wxCommandEvent&);
    void OnUpdate(wxUpdateUIEvent&);

    wxCheckBox* m_pptx = NULL;
    wxCheckBox* m_ppt = NULL;
    wxCheckBox* m_pdf = NULL;
    wxCheckBox* m_png = NULL;
    wxCheckBox* m_chorusOnce = NULL;
    wxSpinCtrl* m_dpi = NULL;
    wxComboBox* m_font = NULL;
    wxSpinCtrl* m_headerSize = NULL;
    wxSpinCtrl* m_creditsSize = NULL;
    wxTextCtrl* m_folder = NULL;

    DECLARE_EVENT_TABLE()
};

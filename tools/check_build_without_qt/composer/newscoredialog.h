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
#include <wx/spinctrl.h>

#include "../noqtengine.h"

//! File > New: the template to start from, title, composer, lyricist, key, time
//! signature, number of measures and paper size. Key and time signature default
//! to the template's.
class NewScoreDialog : public wxDialog
{
public:
    //! templatePath: the template offered first (empty: MuseScore's built-in SATB template)
    NewScoreDialog(wxWindow* parent, const wxString& templatePath, const wxString& browseDir);
    noqt::NewScoreOptions options() const;

private:
    void setTemplate(const wxString& path);
    void OnBrowse(wxCommandEvent&);
    void OnBuiltIn(wxCommandEvent&);
    void OnOk(wxCommandEvent&);
    void OnUpdatePickup(wxUpdateUIEvent&);

    wxString m_templatePath;
    wxString m_browseDir;
    wxStaticText* m_templateLabel = nullptr;
    wxTextCtrl* m_title = nullptr;
    wxTextCtrl* m_composer = nullptr;
    wxTextCtrl* m_lyricist = nullptr;
    wxChoice* m_key = nullptr;
    wxSpinCtrl* m_timeNumerator = nullptr;
    wxChoice* m_timeDenominator = nullptr;
    wxSpinCtrl* m_measures = nullptr;
    wxCheckBox* m_pickup = nullptr;
    wxSpinCtrl* m_pickupNumerator = nullptr;
    wxChoice* m_pickupDenominator = nullptr;
    wxChoice* m_paper = nullptr;

    DECLARE_EVENT_TABLE()
};

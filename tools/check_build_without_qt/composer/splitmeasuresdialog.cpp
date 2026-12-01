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
#include "splitmeasuresdialog.h"

#include <wx/spinctrl.h>

namespace {
const int UNITS[] = { 1, 2, 4, 8, 16, 32 };
const wxChar* const UNIT_NAMES[] = { wxT("whole note(s)"), wxT("half note(s)"), wxT("quarter note(s)"), wxT("eighth note(s)"),
                                     wxT("16th note(s)"), wxT("32nd note(s)") };
}

SplitMeasuresDialog::SplitMeasuresDialog(wxWindow* parent, const noqt::SplitMeasuresOptions& o)
    : wxDialog(parent, wxID_ANY, wxString(wxT("Split Measures")))
{
    wxBoxSizer* main = new wxBoxSizer(wxVERTICAL);
    main->Add(new wxStaticText(this, wxID_ANY, wxT("Split each selected measure into two. Notes and lyrics are kept;\n")
                               wxT("notes that cross the split point are tied.")), 0, wxALL, 10);

    wxBoxSizer* row = new wxBoxSizer(wxHORIZONTAL);
    row->Add(new wxStaticText(this, wxID_ANY, wxT("Split &at:")), 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 6);
    m_amount = new wxSpinCtrl(this, wxID_ANY, wxEmptyString, wxDefaultPosition, wxSize(60, -1), wxSP_ARROW_KEYS, 1, 64, o.amount);
    row->Add(m_amount, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 6);
    m_unit = new wxChoice(this, wxID_ANY);
    for (size_t i = 0; i < WXSIZEOF(UNITS); ++i) {
        m_unit->Append(UNIT_NAMES[i]);
        if (UNITS[i] == o.unit) {
            m_unit->SetSelection(static_cast<int>(i));
        }
    }
    if (m_unit->GetSelection() == wxNOT_FOUND) {
        m_unit->SetSelection(2);
    }
    row->Add(m_unit, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 6);
    m_from = new wxChoice(this, wxID_ANY);
    m_from->Append(wxT("from the end of the measure"));
    m_from->Append(wxT("from the start of the measure"));
    m_from->SetSelection(o.fromEnd ? 0 : 1);
    row->Add(m_from, 0, wxALIGN_CENTER_VERTICAL);
    main->Add(row, 0, wxLEFT | wxRIGHT | wxBOTTOM, 10);

    m_break = new wxCheckBox(this, wxID_ANY, wxT("Put a &system break between the two parts (moves an existing one)"));
    m_break->SetValue(o.systemBreak);
    main->Add(m_break, 0, wxLEFT | wxRIGHT | wxBOTTOM, 10);
    m_exclude = new wxCheckBox(this, wxID_ANY, wxT("&Exclude the second part from the measure count"));
    m_exclude->SetValue(o.excludeSecondFromCount);
    main->Add(m_exclude, 0, wxLEFT | wxRIGHT | wxBOTTOM, 10);

    main->Add(CreateButtonSizer(wxOK | wxCANCEL), 0, wxALIGN_RIGHT | wxALL, 10);
    SetSizerAndFit(main);
    CentreOnParent();
}

noqt::SplitMeasuresOptions SplitMeasuresDialog::options() const
{
    noqt::SplitMeasuresOptions o;
    o.amount = m_amount->GetValue();
    o.unit = UNITS[m_unit->GetSelection()];
    o.fromEnd = m_from->GetSelection() == 0;
    o.systemBreak = m_break->GetValue();
    o.excludeSecondFromCount = m_exclude->GetValue();
    return o;
}

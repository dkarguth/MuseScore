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
#include "scorepropertiesdialog.h"

ScorePropertiesDialog::ScorePropertiesDialog(wxWindow* parent, const std::vector<noqt::Property>& properties)
    : wxDialog(parent, wxID_ANY, wxString(wxT("Score Properties"))), m_properties(properties)
{
    wxFlexGridSizer* grid = new wxFlexGridSizer(0, 2, 6, 8);
    grid->AddGrowableCol(1);
    for (const noqt::Property& p : m_properties) {
        grid->Add(new wxStaticText(this, wxID_ANY, wxString(p.label.c_str(), wxConvUTF8) + wxT(":")), 0, wxALIGN_CENTER_VERTICAL);
        wxTextCtrl* text = new wxTextCtrl(this, wxID_ANY, wxString(p.text.c_str(), wxConvUTF8), wxDefaultPosition, wxSize(320, -1));
        grid->Add(text, 1, wxEXPAND);
        m_texts.push_back(text);
    }
    wxBoxSizer* main = new wxBoxSizer(wxVERTICAL);
    main->Add(grid, 1, wxEXPAND | wxALL, 10);
    m_fill = new wxCheckBox(this, wxID_ANY, wxT("&Update the title frame (title, subtitle, composer, lyricist)"));
    main->Add(m_fill, 0, wxLEFT | wxRIGHT | wxBOTTOM, 10);
    main->Add(CreateButtonSizer(wxOK | wxCANCEL), 0, wxALIGN_RIGHT | wxLEFT | wxRIGHT | wxBOTTOM, 10);
    SetSizerAndFit(main);
    CentreOnParent();
}

std::vector<noqt::Property> ScorePropertiesDialog::properties() const
{
    std::vector<noqt::Property> result = m_properties;
    for (size_t i = 0; i < result.size(); ++i) {
        result[i].text = std::string(m_texts[i]->GetValue().mb_str(wxConvUTF8));
    }
    return result;
}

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
#include "exportdialog.h"

#include <algorithm>

#include <wx/spinctrl.h>

BEGIN_EVENT_TABLE(ExportDialog, wxDialog)
EVT_UPDATE_UI(wxID_OK, ExportDialog::OnUpdate)
END_EVENT_TABLE()

ExportDialog::ExportDialog(wxWindow* parent, const ExportSettings& s, int pageCount)
    : wxDialog(parent, wxID_ANY, wxString(wxT("Export")))
{
    wxBoxSizer* format = new wxBoxSizer(wxHORIZONTAL);
    format->Add(new wxStaticText(this, wxID_ANY, wxT("&Format:")), 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 6);
    m_format = new wxChoice(this, wxID_ANY);
    m_format->Append(wxT("PDF document"));
    m_format->Append(wxT("PNG pictures"));
    m_format->Append(wxT("SVG pictures"));
    m_format->SetSelection(s.format);
    format->Add(m_format, 0, wxALIGN_CENTER_VERTICAL);

    wxStaticBoxSizer* pages = new wxStaticBoxSizer(wxHORIZONTAL, this, wxString::Format(wxT("Pages (the score has %d)"), pageCount));
    m_all = new wxRadioButton(this, wxID_ANY, wxT("&All"), wxDefaultPosition, wxDefaultSize, wxRB_GROUP);
    m_some = new wxRadioButton(this, wxID_ANY, wxT("&From"));
    m_first = new wxSpinCtrl(this, wxID_ANY, wxEmptyString, wxDefaultPosition, wxSize(60, -1), wxSP_ARROW_KEYS, 1, pageCount,
                             std::min(s.firstPage, pageCount));
    m_last = new wxSpinCtrl(this, wxID_ANY, wxEmptyString, wxDefaultPosition, wxSize(60, -1), wxSP_ARROW_KEYS, 1, pageCount,
                            s.allPages ? pageCount : std::min(s.lastPage, pageCount));
    m_all->SetValue(s.allPages);
    m_some->SetValue(!s.allPages);
    pages->Add(m_all, 0, wxALIGN_CENTER_VERTICAL | wxALL, 6);
    pages->Add(m_some, 0, wxALIGN_CENTER_VERTICAL | wxALL, 6);
    pages->Add(m_first, 0, wxALIGN_CENTER_VERTICAL);
    pages->Add(new wxStaticText(this, wxID_ANY, wxT("to")), 0, wxALIGN_CENTER_VERTICAL | wxALL, 6);
    pages->Add(m_last, 0, wxALIGN_CENTER_VERTICAL);

    wxStaticBoxSizer* pictures = new wxStaticBoxSizer(wxVERTICAL, this, wxT("PNG pictures"));
    wxBoxSizer* row = new wxBoxSizer(wxHORIZONTAL);
    row->Add(new wxStaticText(this, wxID_ANY, wxT("&Resolution:")), 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 6);
    m_dpi = new wxSpinCtrl(this, wxID_ANY, wxEmptyString, wxDefaultPosition, wxSize(70, -1), wxSP_ARROW_KEYS, 32, 1200,
                           static_cast<int>(s.picture.dpi));
    row->Add(m_dpi, 0, wxALIGN_CENTER_VERTICAL);
    row->Add(new wxStaticText(this, wxID_ANY, wxT("dots per inch")), 0, wxALIGN_CENTER_VERTICAL | wxLEFT, 6);
    pictures->Add(row, 0, wxALL, 6);
    m_transparent = new wxCheckBox(this, wxID_ANY, wxT("&Transparent background"));
    m_transparent->SetValue(s.picture.transparent);
    pictures->Add(m_transparent, 0, wxALL, 6);
    m_grayscale = new wxCheckBox(this, wxID_ANY, wxT("&Grayscale"));
    m_grayscale->SetValue(s.picture.grayscale);
    pictures->Add(m_grayscale, 0, wxALL, 6);
    wxBoxSizer* trim = new wxBoxSizer(wxHORIZONTAL);
    m_trim = new wxCheckBox(this, wxID_ANY, wxT("Trim empty &margins, leaving"));
    m_trim->SetValue(s.picture.trim);
    m_margin = new wxSpinCtrl(this, wxID_ANY, wxEmptyString, wxDefaultPosition, wxSize(60, -1), wxSP_ARROW_KEYS, 0, 1000,
                              s.picture.trimMargin);
    trim->Add(m_trim, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 6);
    trim->Add(m_margin, 0, wxALIGN_CENTER_VERTICAL);
    trim->Add(new wxStaticText(this, wxID_ANY, wxT("pixels")), 0, wxALIGN_CENTER_VERTICAL | wxLEFT, 6);
    pictures->Add(trim, 0, wxALL, 6);

    wxBoxSizer* main = new wxBoxSizer(wxVERTICAL);
    main->Add(format, 0, wxEXPAND | wxALL, 10);
    main->Add(pages, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 10);
    main->Add(pictures, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 10);
    main->Add(CreateButtonSizer(wxOK | wxCANCEL), 0, wxALIGN_RIGHT | wxLEFT | wxRIGHT | wxBOTTOM, 10);
    SetSizerAndFit(main);
    CentreOnParent();
}

void ExportDialog::OnUpdate(wxUpdateUIEvent& event)
{
    const bool png = m_format->GetSelection() == ExportSettings::Png;
    m_first->Enable(m_some->GetValue());
    m_last->Enable(m_some->GetValue());
    m_dpi->Enable(png);
    m_transparent->Enable(png);
    m_grayscale->Enable(png);
    m_trim->Enable(png);
    m_margin->Enable(png && m_trim->GetValue());
    event.Enable(m_all->GetValue() || m_first->GetValue() <= m_last->GetValue());
}

ExportSettings ExportDialog::settings() const
{
    ExportSettings s;
    s.format = m_format->GetSelection();
    s.allPages = m_all->GetValue();
    s.firstPage = m_first->GetValue();
    s.lastPage = m_last->GetValue();
    s.picture.dpi = m_dpi->GetValue();
    s.picture.transparent = m_transparent->GetValue();
    s.picture.grayscale = m_grayscale->GetValue();
    s.picture.trim = m_trim->GetValue();
    s.picture.trimMargin = m_margin->GetValue();
    return s;
}

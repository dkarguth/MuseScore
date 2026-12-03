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
#include "presentationdialog.h"

#include <cmath>

#include <wx/spinctrl.h>

namespace {
enum { ID_BROWSE = wxID_HIGHEST + 1 };

wxString fromUtf8(const std::string& s)
{
    return wxString(s.c_str(), wxConvUTF8);
}

std::string toUtf8(const wxString& s)
{
    return std::string(s.mb_str(wxConvUTF8));
}

wxSizer* withUnit(wxWindow* parent, wxWindow* field, const wxString& unit)
{
    wxBoxSizer* row = new wxBoxSizer(wxHORIZONTAL);
    row->Add(field, 0, wxALIGN_CENTER_VERTICAL);
    row->Add(new wxStaticText(parent, wxID_ANY, unit), 0, wxALIGN_CENTER_VERTICAL | wxLEFT, 6);
    return row;
}

wxCheckBox* check(wxWindow* parent, wxSizer* sizer, const wxString& label, bool on)
{
    wxCheckBox* box = new wxCheckBox(parent, wxID_ANY, label);
    box->SetValue(on);
    sizer->Add(box, 0, wxALL, 4);
    return box;
}
}

BEGIN_EVENT_TABLE(PresentationDialog, wxDialog)
EVT_BUTTON(ID_BROWSE, PresentationDialog::OnBrowse)
EVT_UPDATE_UI(wxID_OK, PresentationDialog::OnUpdate)
END_EVENT_TABLE()

PresentationDialog::PresentationDialog(wxWindow* parent, const noqt::PresentationOptions& o, const wxString& folder,
                                       const wxString& title)
    : wxDialog(parent, wxID_ANY, wxString(wxT("Export Presentation")))
{
    wxBoxSizer* main = new wxBoxSizer(wxVERTICAL);
    wxStaticText* intro = new wxStaticText(this, wxID_ANY,
                                           wxT("Makes a presentation of these slides. Each slide gets a header: \"1-2 - ") + title
                                           + wxT("\" is verse 1, its second slide, and \"C-1\" the chorus. The chorus comes after every verse, ")
                                           + wxT("and the first slide shows the lyricist and composer. The files are named after the song and ")
                                           + wxT("the slide shape, e.g. \"") + title + wxT(" (16x9).pptx\"."));
    intro->Wrap(460);
    main->Add(intro, 0, wxALL, 10);

    wxStaticBoxSizer* formats = new wxStaticBoxSizer(wxVERTICAL, this, wxT("Files"));
    m_pptx = check(this, formats, wxT("PowerPoint presentation (.&pptx), for PowerPoint 2007 and later"), o.pptx);
    m_ppt = check(this, formats, wxT("PowerPoint &97-2003 presentation (.ppt)"), o.ppt);
    m_pdf = check(this, formats, wxT("P&DF document, a page per slide"), o.pdf);
    m_png = check(this, formats, wxT("P&NG pictures, one per slide"), o.png);
    main->Add(formats, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 10);

    wxStaticBoxSizer* look = new wxStaticBoxSizer(wxVERTICAL, this, wxT("Slides"));
    m_chorusOnce = check(this, look, wxT("Show the c&horus once, at the end (not after every verse)"), o.chorusOnce);
    wxFlexGridSizer* grid = new wxFlexGridSizer(0, 2, 6, 6);
    grid->Add(new wxStaticText(this, wxID_ANY, wxT("&Resolution:")), 0, wxALIGN_CENTER_VERTICAL);
    m_dpi = new wxSpinCtrl(this, wxID_ANY, wxEmptyString, wxDefaultPosition, wxSize(70, -1), wxSP_ARROW_KEYS, 50, 1200,
                           static_cast<int>(std::lround(o.dpi)));
    grid->Add(withUnit(this, m_dpi, wxT("dots per inch (of the music)")), 0, wxALIGN_CENTER_VERTICAL);
    grid->Add(new wxStaticText(this, wxID_ANY, wxT("Header &font:")), 0, wxALIGN_CENTER_VERTICAL);
    wxArrayString fonts;
    fonts.Add(wxT("Times New Roman"));
    fonts.Add(wxT("Arial"));
    for (const std::string& family : noqt::fontFamilies()) {
        if (fonts.Index(fromUtf8(family)) == wxNOT_FOUND) {
            fonts.Add(fromUtf8(family));
        }
    }
    m_font = new wxComboBox(this, wxID_ANY, fromUtf8(o.font), wxDefaultPosition, wxSize(180, -1), fonts, wxCB_DROPDOWN);
    grid->Add(m_font, 0, wxALIGN_CENTER_VERTICAL);
    grid->Add(new wxStaticText(this, wxID_ANY, wxT("&Header size:")), 0, wxALIGN_CENTER_VERTICAL);
    m_headerSize = new wxSpinCtrl(this, wxID_ANY, wxEmptyString, wxDefaultPosition, wxSize(70, -1), wxSP_ARROW_KEYS, 4, 72,
                                  static_cast<int>(std::lround(o.headerSize)));
    grid->Add(withUnit(this, m_headerSize, wxT("points")), 0, wxALIGN_CENTER_VERTICAL);
    grid->Add(new wxStaticText(this, wxID_ANY, wxT("&Credits size:")), 0, wxALIGN_CENTER_VERTICAL);
    m_creditsSize = new wxSpinCtrl(this, wxID_ANY, wxEmptyString, wxDefaultPosition, wxSize(70, -1), wxSP_ARROW_KEYS, 4, 72,
                                   static_cast<int>(std::lround(o.creditsSize)));
    grid->Add(withUnit(this, m_creditsSize, wxT("points")), 0, wxALIGN_CENTER_VERTICAL);
    look->Add(grid, 0, wxALL, 4);
    main->Add(look, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 10);

    wxBoxSizer* where = new wxBoxSizer(wxHORIZONTAL);
    where->Add(new wxStaticText(this, wxID_ANY, wxT("F&older:")), 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 6);
    m_folder = new wxTextCtrl(this, wxID_ANY, folder, wxDefaultPosition, wxSize(320, -1));
    where->Add(m_folder, 1, wxALIGN_CENTER_VERTICAL);
    where->Add(new wxButton(this, ID_BROWSE, wxT("&Browse...")), 0, wxALIGN_CENTER_VERTICAL | wxLEFT, 6);
    main->Add(where, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 10);

    main->Add(CreateButtonSizer(wxOK | wxCANCEL), 0, wxALIGN_RIGHT | wxLEFT | wxRIGHT | wxBOTTOM, 10);
    SetSizerAndFit(main);
    CentreOnParent();
}

void PresentationDialog::OnBrowse(wxCommandEvent&)
{
    wxDirDialog dlg(this, wxT("Choose the folder for the presentation"), m_folder->GetValue());
    if (dlg.ShowModal() == wxID_OK) {
        m_folder->SetValue(dlg.GetPath());
    }
}

void PresentationDialog::OnUpdate(wxUpdateUIEvent& event)
{
    event.Enable((m_pptx->GetValue() || m_ppt->GetValue() || m_pdf->GetValue() || m_png->GetValue())
                 && !m_folder->GetValue().Trim().empty() && !m_font->GetValue().Trim().empty());
}

noqt::PresentationOptions PresentationDialog::options() const
{
    noqt::PresentationOptions o;
    o.pptx = m_pptx->GetValue();
    o.ppt = m_ppt->GetValue();
    o.pdf = m_pdf->GetValue();
    o.png = m_png->GetValue();
    o.chorusOnce = m_chorusOnce->GetValue();
    o.dpi = m_dpi->GetValue();
    wxString font = m_font->GetValue();
    o.font = toUtf8(font.Trim().Trim(false));
    o.headerSize = m_headerSize->GetValue();
    o.creditsSize = m_creditsSize->GetValue();
    return o;
}

wxString PresentationDialog::folder() const
{
    wxString folder = m_folder->GetValue();
    return folder.Trim().Trim(false);
}

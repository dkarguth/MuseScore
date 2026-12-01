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
#include "styledialog.h"

#include "propertiespanel.h"

namespace {
const size_t MAX_FOUND = 40;
const int ID_SEARCH = wxID_HIGHEST + 1;
const int ID_PAGES = wxID_HIGHEST + 2;
}

BEGIN_EVENT_TABLE(StyleDialog, wxDialog)
EVT_LISTBOX(ID_PAGES, StyleDialog::OnPage)
EVT_TEXT(ID_SEARCH, StyleDialog::OnSearch)
END_EVENT_TABLE()

StyleDialog::StyleDialog(wxWindow* parent, noqt::Document& doc, const wxString& page, std::function<void()> onChanged)
    : wxDialog(parent, wxID_ANY, wxString(wxT("Style")), wxDefaultPosition, wxDefaultSize, wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER),
    m_doc(doc), m_onChanged(std::move(onChanged))
{
    m_pages = new wxListBox(this, ID_PAGES, wxDefaultPosition, wxSize(195, -1));
    for (const std::string& name : noqt::stylePages()) {
        m_pages->Append(wxString(name.c_str(), wxConvUTF8));
    }
    if (page.empty() || !m_pages->SetStringSelection(page)) {
        m_pages->SetSelection(0);
    }
    m_search = new wxTextCtrl(this, ID_SEARCH);
    m_panel = new PropertiesPanel(this, 190, 150);
    m_panel->SetMinSize(wxSize(430, 400));

    PropertiesPanel::Source source;
    source.signature = [this]() { return m_doc.revision() * 1000003u + m_view; };
    source.properties = [this]() { return properties(); };
    source.set = [this](const noqt::Property& p) { m_doc.setStyleProperty(p); };
    source.reset = [this](const std::string& id) { m_doc.resetStyleProperty(id); };
    source.empty = wxT("Nothing found");
    m_panel->setSource(source);
    m_panel->onChanged = [this]() { m_onChanged(); };

    wxBoxSizer* search = new wxBoxSizer(wxHORIZONTAL);
    search->Add(new wxStaticText(this, wxID_ANY, wxT("&Search:")), 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 6);
    search->Add(m_search, 1);
    wxBoxSizer* right = new wxBoxSizer(wxVERTICAL);
    right->Add(search, 0, wxEXPAND | wxBOTTOM, 6);
    right->Add(m_panel, 1, wxEXPAND);
    wxBoxSizer* top = new wxBoxSizer(wxHORIZONTAL);
    top->Add(m_pages, 0, wxEXPAND | wxRIGHT, 8);
    top->Add(right, 1, wxEXPAND);
    wxBoxSizer* main = new wxBoxSizer(wxVERTICAL);
    main->Add(top, 1, wxEXPAND | wxALL, 10);
    main->Add(CreateButtonSizer(wxOK | wxCANCEL), 0, wxALIGN_RIGHT | wxLEFT | wxRIGHT | wxBOTTOM, 10);
    SetSizerAndFit(main);
    // low enough for small screens, and to one side: the score shows the changes
    SetSize(690, 520);
    CentreOnParent();
    m_doc.beginStyleEdit();
}

StyleDialog::~StyleDialog()
{
    m_panel->onChanged = nullptr;
    m_panel->setSource(PropertiesPanel::Source());
}

wxString StyleDialog::page() const
{
    return m_pages->GetStringSelection();
}

std::vector<noqt::Property> StyleDialog::properties() const
{
    const wxString words = m_search->GetValue();
    if (!words.empty()) {
        return m_doc.searchStyles(std::string(words.mb_str(wxConvUTF8)), MAX_FOUND);
    }
    return m_doc.styleProperties(std::string(page().mb_str(wxConvUTF8)));
}

void StyleDialog::showPage()
{
    ++m_view;
    m_panel->refresh();
}

void StyleDialog::OnPage(wxCommandEvent&)
{
    if (!m_search->IsEmpty()) {
        m_search->ChangeValue(wxEmptyString);
    }
    showPage();
}

void StyleDialog::OnSearch(wxCommandEvent&)
{
    if (m_panel) {
        showPage();
    }
}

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

#include <functional>

#include "../noqtengine.h"

class PropertiesPanel;

//! Format > Style and Page Settings: the score's settings in pages, and a search over
//! all of them. Changes show in the score at once; Cancel takes them back.
class StyleDialog : public wxDialog
{
public:
    //! onChanged: the score was laid out again
    StyleDialog(wxWindow* parent, noqt::Document& doc, const wxString& page, std::function<void()> onChanged);
    ~StyleDialog();

    //! The page shown last
    wxString page() const;

private:
    void showPage();
    std::vector<noqt::Property> properties() const;

    void OnPage(wxCommandEvent&);
    void OnSearch(wxCommandEvent&);

    noqt::Document& m_doc;
    std::function<void()> m_onChanged;
    wxListBox* m_pages = NULL;
    wxTextCtrl* m_search = NULL;
    PropertiesPanel* m_panel = NULL;
    size_t m_view = 1;      // counts pages shown and searches

    DECLARE_EVENT_TABLE()
};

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
#include <wx/clrpicker.h>
#include <wx/spinbutt.h>

#include <functional>
#include <set>
#include <string>
#include <vector>

#include "../noqtengine.h"

//! Rows of controls for properties: those of the selected elements, as MuseScore's
//! Properties panel (setDocument), or others (setSource; the style dialog).
//! Values the elements don't share show empty (or as a third state), changed ones
//! have a button that resets them. A click on a section's title folds it.
class PropertiesPanel : public wxScrolledWindow
{
public:
    //! Where the properties come from
    struct Source {
        std::function<size_t()> signature;  // changes when they have to be shown again
        std::function<std::vector<noqt::Property>()> properties;
        std::function<void(const noqt::Property&)> set;
        std::function<void(const std::string&)> reset;
        wxString empty;                     // shown if there are none
    };

    explicit PropertiesPanel(wxWindow* parent, int labelWidth = 110, int controlWidth = 140);

    void setSource(const Source& source);
    //! The folded sections, one per line
    wxString foldedSections() const;
    void setFoldedSections(const wxString& sections);

    //! After a score was opened or closed (NULL)
    void setDocument(noqt::Document* doc);
    //! Shows the current selection, if it changed
    void refresh();

    std::function<void()> onChanged;    // a property was changed
    std::function<void()> onDone;       // Enter or Escape: the keys should go to the score

private:
    struct Row {
        noqt::Property property;
        wxControl* control = NULL;      // check box, choice, text or combo box, colour
        wxSpinButton* spin = NULL;      // numbers
        wxTextCtrl* denominator = NULL; // fractions: control is the numerator
        wxSpinButton* spin2 = NULL;     // the denominator's
        wxButton* reset = NULL;
    };

    void rebuild(const std::vector<noqt::Property>& properties);
    void show(Row& row);
    void addRow(wxSizer* sizer, const noqt::Property& property);
    void apply(size_t index);
    void commitText(size_t index);
    size_t rowOf(wxObject* control) const;
    bool sameRows(const std::vector<noqt::Property>& properties) const;

    void OnIdle(wxIdleEvent&);
    void OnClickBackground(wxMouseEvent&);
    void OnSetFocus(wxFocusEvent&);
    void OnCheck(wxCommandEvent&);
    void OnChoice(wxCommandEvent&);
    void OnTextEnter(wxCommandEvent&);
    void OnKillFocus(wxFocusEvent&);
    void OnKey(wxKeyEvent&);
    void OnColour(wxColourPickerEvent&);
    void OnReset(wxCommandEvent&);
    void OnSpinUp(wxSpinEvent&);
    void OnSpinDown(wxSpinEvent&);
    void step(wxObject* control, int direction);

    void OnFold(wxCommandEvent&);

    Source m_source;
    const int m_labelWidth;
    const int m_controlWidth;
    std::set<std::string> m_folded;
    std::vector<std::pair<wxButton*, std::string> > m_titles;
    std::vector<noqt::Property> m_properties;
    std::vector<Row> m_rows;
    wxArrayString m_fonts;
    size_t m_signature = 0;
    bool m_valid = false;
    bool m_updating = false;    // setting controls: their events aren't the user's

    DECLARE_EVENT_TABLE()
};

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
#include "newscoredialog.h"

#include <wx/filename.h>

namespace {
// Keys from 7 flats to 7 sharps (fifths -7..7). Spelled out: the dialog font on
// older Windows may not have the sharp and flat signs.
const wxChar* const KEYS[] = {
    wxT("C-flat major / A-flat minor  (7 flats)"),
    wxT("G-flat major / E-flat minor  (6 flats)"),
    wxT("D-flat major / B-flat minor  (5 flats)"),
    wxT("A-flat major / F minor  (4 flats)"),
    wxT("E-flat major / C minor  (3 flats)"),
    wxT("B-flat major / G minor  (2 flats)"),
    wxT("F major / D minor  (1 flat)"),
    wxT("C major / A minor  (no sharps or flats)"),
    wxT("G major / E minor  (1 sharp)"),
    wxT("D major / B minor  (2 sharps)"),
    wxT("A major / F-sharp minor  (3 sharps)"),
    wxT("E major / C-sharp minor  (4 sharps)"),
    wxT("B major / G-sharp minor  (5 sharps)"),
    wxT("F-sharp major / D-sharp minor  (6 sharps)"),
    wxT("C-sharp major / A-sharp minor  (7 sharps)"),
};
const int KEY_COUNT = sizeof(KEYS) / sizeof(KEYS[0]);
const int C_MAJOR = 7;

const int DENOMINATORS[] = { 1, 2, 4, 8, 16, 32 };
const int DENOMINATOR_COUNT = sizeof(DENOMINATORS) / sizeof(DENOMINATORS[0]);

enum {
    ID_BROWSE = wxID_HIGHEST + 1,
    ID_PICKUP_LENGTH,           // (both of its fields: enabled with the check box)
    ID_BUILT_IN,
};

std::string toUtf8(const wxString& s)
{
    const wxCharBuffer b = s.mb_str(wxConvUTF8);
    return b.data() ? std::string(b.data()) : std::string();
}

wxString fromUtf8(const std::string& s)
{
    return wxString(s.c_str(), wxConvUTF8);
}
}

BEGIN_EVENT_TABLE(NewScoreDialog, wxDialog)
    EVT_BUTTON(ID_BROWSE, NewScoreDialog::OnBrowse)
    EVT_BUTTON(ID_BUILT_IN, NewScoreDialog::OnBuiltIn)
    EVT_BUTTON(wxID_OK, NewScoreDialog::OnOk)
    EVT_UPDATE_UI(ID_PICKUP_LENGTH, NewScoreDialog::OnUpdatePickup)
END_EVENT_TABLE()

NewScoreDialog::NewScoreDialog(wxWindow* parent, const wxString& templatePath, const wxString& browseDir)
    : wxDialog(parent, wxID_ANY, wxString(wxT("New Score")), wxDefaultPosition, wxDefaultSize, wxDEFAULT_DIALOG_STYLE),
    m_browseDir(browseDir)
{
    wxBoxSizer* top = new wxBoxSizer(wxVERTICAL);

    wxStaticBoxSizer* tpl = new wxStaticBoxSizer(wxHORIZONTAL, this, wxT("Start from"));
    m_templateLabel = new wxStaticText(this, wxID_ANY, wxEmptyString, wxDefaultPosition, wxSize(300, -1),
                                       wxST_NO_AUTORESIZE);
    tpl->Add(m_templateLabel, 1, wxALIGN_CENTER_VERTICAL | wxRIGHT, 8);
    tpl->Add(new wxButton(this, ID_BROWSE, wxT("&Browse...")), 0, wxRIGHT, 4);
    tpl->Add(new wxButton(this, ID_BUILT_IN, wxT("B&uilt-in SATB")), 0);
    top->Add(tpl, 0, wxEXPAND | wxALL, 10);

    wxFlexGridSizer* grid = new wxFlexGridSizer(2, 8, 8);
    grid->AddGrowableCol(1);
    auto label = [this, grid](const wxChar* text) {
        grid->Add(new wxStaticText(this, wxID_ANY, text), 0, wxALIGN_CENTER_VERTICAL);
    };

    label(wxT("&Title:"));
    m_title = new wxTextCtrl(this, wxID_ANY, wxEmptyString, wxDefaultPosition, wxSize(320, -1));
    grid->Add(m_title, 1, wxEXPAND);

    label(wxT("&Composer:"));
    m_composer = new wxTextCtrl(this, wxID_ANY);
    grid->Add(m_composer, 1, wxEXPAND);

    label(wxT("&Lyricist:"));
    m_lyricist = new wxTextCtrl(this, wxID_ANY);
    grid->Add(m_lyricist, 1, wxEXPAND);

    label(wxT("&Key:"));
    m_key = new wxChoice(this, wxID_ANY);
    for (int i = 0; i < KEY_COUNT; ++i) {
        m_key->Append(KEYS[i]);
    }
    m_key->SetSelection(C_MAJOR);
    grid->Add(m_key, 1, wxEXPAND);

    label(wxT("Time &signature:"));
    wxBoxSizer* time = new wxBoxSizer(wxHORIZONTAL);
    m_timeNumerator = new wxSpinCtrl(this, wxID_ANY, wxT("4"), wxDefaultPosition, wxSize(60, -1), wxSP_ARROW_KEYS, 1, 32, 4);
    time->Add(m_timeNumerator, 0, wxALIGN_CENTER_VERTICAL);
    time->Add(new wxStaticText(this, wxID_ANY, wxT(" / ")), 0, wxALIGN_CENTER_VERTICAL);
    m_timeDenominator = new wxChoice(this, wxID_ANY);
    for (int d : DENOMINATORS) {
        m_timeDenominator->Append(wxString::Format(wxT("%d"), d));
    }
    m_timeDenominator->SetSelection(2); // 4
    time->Add(m_timeDenominator, 0, wxALIGN_CENTER_VERTICAL);
    grid->Add(time, 0);

    label(wxT("&Measures:"));
    m_measures = new wxSpinCtrl(this, wxID_ANY, wxT("16"), wxDefaultPosition, wxSize(80, -1), wxSP_ARROW_KEYS, 1, 999, 16);
    grid->Add(m_measures, 0);

    // a pickup (anacrusis): a short first measure, not counted; the last measure is shortened to match
    m_pickup = new wxCheckBox(this, wxID_ANY, wxT("P&ickup measure:"));
    m_pickup->SetToolTip(wxT("A short first measure (not counted). The last measure is shortened by as much, so together they make a whole measure."));
    grid->Add(m_pickup, 0, wxALIGN_CENTER_VERTICAL);
    wxBoxSizer* pickup = new wxBoxSizer(wxHORIZONTAL);
    m_pickupNumerator = new wxSpinCtrl(this, ID_PICKUP_LENGTH, wxT("1"), wxDefaultPosition, wxSize(60, -1), wxSP_ARROW_KEYS, 1, 32, 1);
    pickup->Add(m_pickupNumerator, 0, wxALIGN_CENTER_VERTICAL);
    pickup->Add(new wxStaticText(this, wxID_ANY, wxT(" / ")), 0, wxALIGN_CENTER_VERTICAL);
    m_pickupDenominator = new wxChoice(this, ID_PICKUP_LENGTH);
    for (int d : DENOMINATORS) {
        m_pickupDenominator->Append(wxString::Format(wxT("%d"), d));
    }
    m_pickupDenominator->SetSelection(2); // 4: a quarter note
    pickup->Add(m_pickupDenominator, 0, wxALIGN_CENTER_VERTICAL);
    grid->Add(pickup, 0);

    label(wxT("&Paper:"));
    const wxString papers[] = { wxT("As in the template"), wxT("Letter (8.5 x 11 in)"), wxT("A4 (210 x 297 mm)") };
    m_paper = new wxChoice(this, wxID_ANY, wxDefaultPosition, wxDefaultSize, 3, papers);
    m_paper->SetSelection(0);
    grid->Add(m_paper, 0);

    top->Add(grid, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 10);

    wxBoxSizer* buttons = new wxBoxSizer(wxHORIZONTAL);
    buttons->AddStretchSpacer();
    wxButton* ok = new wxButton(this, wxID_OK, wxT("OK"));
    ok->SetDefault();
    buttons->Add(ok, 0, wxRIGHT, 4);
    buttons->Add(new wxButton(this, wxID_CANCEL, wxT("Cancel")), 0);
    top->Add(buttons, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 10);

    SetSizerAndFit(top);
    setTemplate(templatePath);
    m_title->SetFocus();
}

void NewScoreDialog::setTemplate(const wxString& path)
{
    m_templatePath = path;
    m_templateLabel->SetLabel(path.empty() ? wxString(wxT("MuseScore's SATB template (S/A and T/B staves)"))
                              : wxFileName(path).GetFullName());
    m_templateLabel->SetToolTip(path);

    // The template's key and time signature become the defaults
    noqt::NewScoreOptions defaults;
    std::string error;
    if (!noqt::readTemplateDefaults(toUtf8(path), defaults, error)) {
        wxMessageBox(wxT("Can't use this template:\n\n") + fromUtf8(error), wxT("New Score"), wxOK | wxICON_ERROR, this);
        if (!path.empty()) {
            setTemplate(wxEmptyString);
        }
        return;
    }
    const int key = defaults.keyFifths + C_MAJOR;
    m_key->SetSelection(key >= 0 && key < KEY_COUNT ? key : C_MAJOR);
    m_timeNumerator->SetValue(defaults.timeNumerator);
    for (int i = 0; i < DENOMINATOR_COUNT; ++i) {
        if (DENOMINATORS[i] == defaults.timeDenominator) {
            m_timeDenominator->SetSelection(i);
        }
    }
}

void NewScoreDialog::OnBrowse(wxCommandEvent&)
{
    wxFileDialog dlg(this, wxT("Choose a Template"), m_templatePath.empty() ? m_browseDir : wxFileName(m_templatePath).GetPath(),
                     wxEmptyString, wxT("MuseScore files (*.mscz;*.mscx)|*.mscz;*.mscx"), wxFD_OPEN | wxFD_FILE_MUST_EXIST);
    if (dlg.ShowModal() == wxID_OK) {
        setTemplate(dlg.GetPath());
    }
}

void NewScoreDialog::OnBuiltIn(wxCommandEvent&)
{
    setTemplate(wxEmptyString);
}

void NewScoreDialog::OnUpdatePickup(wxUpdateUIEvent& event)
{
    event.Enable(m_pickup->GetValue());
}

void NewScoreDialog::OnOk(wxCommandEvent& event)
{
    const noqt::NewScoreOptions o = options();
    // n/d < N/D, without fractions
    if (o.pickupNumerator > 0 && o.pickupNumerator * o.timeDenominator >= o.timeNumerator * o.pickupDenominator) {
        wxMessageBox(wxString::Format(wxT("The pickup has to be shorter than a whole measure of %d/%d."), o.timeNumerator,
                                      o.timeDenominator), wxT("New Score"), wxOK | wxICON_WARNING, this);
        m_pickupNumerator->SetFocus();
        return;
    }
    event.Skip();
}

noqt::NewScoreOptions NewScoreDialog::options() const
{
    noqt::NewScoreOptions o;
    o.templatePath = toUtf8(m_templatePath);
    o.title = toUtf8(m_title->GetValue().Strip(wxString::both));
    o.composer = toUtf8(m_composer->GetValue().Strip(wxString::both));
    o.lyricist = toUtf8(m_lyricist->GetValue().Strip(wxString::both));
    o.keyFifths = m_key->GetSelection() - C_MAJOR;
    o.timeNumerator = m_timeNumerator->GetValue();
    const int d = m_timeDenominator->GetSelection();
    o.timeDenominator = d >= 0 && d < DENOMINATOR_COUNT ? DENOMINATORS[d] : 4;
    o.measures = m_measures->GetValue();
    if (m_pickup->GetValue()) {
        const int pd = m_pickupDenominator->GetSelection();
        o.pickupNumerator = m_pickupNumerator->GetValue();
        o.pickupDenominator = pd >= 0 && pd < DENOMINATOR_COUNT ? DENOMINATORS[pd] : 4;
    }
    switch (m_paper->GetSelection()) {
    case 1: o.paper = noqt::NewScoreOptions::Paper::Letter;
        break;
    case 2: o.paper = noqt::NewScoreOptions::Paper::A4;
        break;
    default: o.paper = noqt::NewScoreOptions::Paper::Template;
        break;
    }
    return o;
}

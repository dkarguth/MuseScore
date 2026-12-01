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
#include "slidesdialog.h"

#include <algorithm>

#include <wx/spinctrl.h>

namespace {
const int ID_LINES = wxID_HIGHEST + 1;
const int ID_SIZE = wxID_HIGHEST + 2;

wxString number(double v)
{
    wxString s = wxString::Format(wxT("%.3f"), v);
    while (s.Last() == wxT('0')) {
        s.RemoveLast();
    }
    if (s.Last() == wxT('.')) {
        s.RemoveLast();
    }
    return s;
}

bool readNumber(wxTextCtrl* text, double min, double max, double& value)
{
    wxString s = text->GetValue();
    s.Replace(wxT(","), wxT("."));
    double v = 0.0;
    if (!s.ToDouble(&v) || v < min || v > max) {
        wxMessageBox(wxString::Format(wxT("\"%s\" isn't a number from %s to %s."), text->GetValue().c_str(), number(min).c_str(),
                                      number(max).c_str()), wxT("Convert to Slides"), wxOK | wxICON_WARNING, text->GetParent());
        text->SetFocus();
        return false;
    }
    value = v;
    return true;
}
}

BEGIN_EVENT_TABLE(SlidesDialog, wxDialog)
EVT_SPINCTRL(ID_LINES, SlidesDialog::OnLines)
EVT_CHOICE(ID_SIZE, SlidesDialog::OnSize)
EVT_BUTTON(wxID_OK, SlidesDialog::OnOk)
END_EVENT_TABLE()

SlidesDialog::SlidesDialog(wxWindow* parent, const noqt::SlidesInfo& info, const noqt::SlidesOptions& last, int size)
    : wxDialog(parent, wxID_ANY, wxString(wxT("Convert to Slides"))), m_info(info), m_options(last)
{
    wxBoxSizer* main = new wxBoxSizer(wxVERTICAL);
    main->Add(new wxStaticText(this, wxID_ANY, wxT("Creates a new score sized for slides, with the music written out once per verse.\n")
                               wxT("Your score is not changed.")), 0, wxALL, 10);

    auto label = [this](wxSizer* row, const wxChar* text) {
        row->Add(new wxStaticText(this, wxID_ANY, text), 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 6);
    };
    auto check = [this](wxSizer* box, const wxString& text, bool on) {
        wxCheckBox* c = new wxCheckBox(this, wxID_ANY, text);
        c->SetValue(on);
        box->Add(c, 0, wxALL, 3);
        return c;
    };
    auto spin = [this](wxWindowID id, int min, int max, int value) {
        return new wxSpinCtrl(this, id, wxEmptyString, wxDefaultPosition, wxSize(60, -1), wxSP_ARROW_KEYS, min, max, value);
    };
    wxBoxSizer* columns = new wxBoxSizer(wxHORIZONTAL);
    wxBoxSizer* left = new wxBoxSizer(wxVERTICAL);
    wxBoxSizer* right = new wxBoxSizer(wxVERTICAL);

    wxStaticBoxSizer* song = new wxStaticBoxSizer(wxVERTICAL, this, wxT("Song"));
    wxBoxSizer* row = new wxBoxSizer(wxHORIZONTAL);
    label(row, wxT("Number of &verses:"));
    m_verses = spin(wxID_ANY, 1, 20, 1);
    row->Add(m_verses, 0, wxALIGN_CENTER_VERTICAL);
    m_detected = new wxStaticText(this, wxID_ANY, wxT("(99 detected from 99 lines)"));
    row->Add(m_detected, 0, wxALIGN_CENTER_VERTICAL | wxLEFT, 6);
    song->Add(row, 0, wxALL, 3);
    row = new wxBoxSizer(wxHORIZONTAL);
    label(row, wxT("Lyric &lines per verse:"));
    m_lines = spin(ID_LINES, 1, 4, m_info.linesPerVerse);
    m_lines->SetToolTip(wxT("2 if each verse has one line for the first time through a repeat and one for the second"));
    row->Add(m_lines, 0, wxALIGN_CENTER_VERTICAL);
    song->Add(row, 0, wxALL, 3);
    wxStaticText* chorus = new wxStaticText(this, wxID_ANY, m_info.chorusMeasure > 0
                                            ? wxString::Format(wxT("The chorus starts in measure %d. It comes once,\nafter the last verse."), m_info.chorusMeasure)
                                            : wxString(wxT("No chorus is marked, so the whole song is a verse.\nTo mark it: select its first note, then Format >\nMark Chorus Start.")));
    song->Add(chorus, 0, wxALL, 3);
    m_expand = check(song, m_info.hasRepeats ? wxT("Write out &repeats, endings, D.S. and D.C.") : wxT("Write out repeats (none found)"),
                     m_info.hasRepeats && m_options.expandRepeats);
    m_expand->Enable(m_info.hasRepeats);
    left->Add(song, 0, wxEXPAND | wxBOTTOM, 8);

    wxStaticBoxSizer* sizeBox = new wxStaticBoxSizer(wxVERTICAL, this, wxT("Slide size"));
    m_size = new wxChoice(this, ID_SIZE);
    m_size->Append(wxT("16:9 (7.11 x 4 in)"));
    m_size->Append(wxT("4:3 (5.333 x 4 in)"));
    m_size->Append(wxT("Custom"));
    m_size->SetSelection(size);
    sizeBox->Add(m_size, 0, wxALL, 3);
    row = new wxBoxSizer(wxHORIZONTAL);
    m_width = new wxTextCtrl(this, wxID_ANY, number(m_options.width), wxDefaultPosition, wxSize(60, -1));
    m_height = new wxTextCtrl(this, wxID_ANY, number(m_options.height), wxDefaultPosition, wxSize(60, -1));
    row->Add(m_width, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 6);
    label(row, wxT("x"));
    row->Add(m_height, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 6);
    label(row, wxT("inches"));
    sizeBox->Add(row, 0, wxALL, 3);
    left->Add(sizeBox, 0, wxEXPAND);

    wxStaticBoxSizer* layout = new wxStaticBoxSizer(wxVERTICAL, this, wxT("Layout"));
    m_breaks = check(layout, wxT("Remove line, page and section &breaks"), m_options.removeBreaks);
    m_frames = check(layout, wxT("Remove title and text &frames"), m_options.removeFrames);
    m_perVerse = check(layout, wxT("Start &each verse on a new slide"), m_options.newSlidePerVerse);
    m_chorus = check(layout, wxT("Start the &chorus on a new slide"), m_info.chorusMeasure > 0 && m_options.chorusOnNewSlide);
    m_chorus->Enable(m_info.chorusMeasure > 0);
    row = new wxBoxSizer(wxHORIZONTAL);
    label(row, wxT("&Measures per system (0: automatic):"));
    m_measures = spin(wxID_ANY, 0, 16, m_options.measuresPerSystem);
    row->Add(m_measures, 0, wxALIGN_CENTER_VERTICAL);
    layout->Add(row, 0, wxALL, 3);
    m_manual = check(layout, wxT("No a&utomatic system breaks"), m_options.onlyManualSystemBreaks);
    m_numbers = check(layout, wxT("&Hide page numbers, headers and footers"), m_options.hidePageNumbers);
    right->Add(layout, 0, wxEXPAND | wxBOTTOM, 8);

    wxStaticBoxSizer* look = new wxStaticBoxSizer(wxVERTICAL, this, wxT("Appearance"));
    m_spacing = check(look, wxT("&Wider space between staves and systems"), m_options.slideSpacing);
    row = new wxBoxSizer(wxHORIZONTAL);
    label(row, wxT("&Staff space:"));
    m_staffSpace = new wxTextCtrl(this, wxID_ANY, number(m_options.staffSpace), wxDefaultPosition, wxSize(60, -1));
    row->Add(m_staffSpace, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 6);
    label(row, wxT("inches (0: as now)"));
    look->Add(row, 0, wxALL, 3);
    row = new wxBoxSizer(wxHORIZONTAL);
    label(row, wxT("L&yrics:"));
    m_lyricsSize = new wxTextCtrl(this, wxID_ANY, number(m_options.lyricsSize), wxDefaultPosition, wxSize(50, -1));
    row->Add(m_lyricsSize, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, 6);
    label(row, wxT("points (0: as now)"));
    m_bold = new wxCheckBox(this, wxID_ANY, wxT("B&old"));
    m_bold->SetValue(m_options.lyricsBold);
    row->Add(m_bold, 0, wxALIGN_CENTER_VERTICAL);
    look->Add(row, 0, wxALL, 3);
    m_evenOut = check(look, wxT("Even out s&pace between lyric words"), m_options.evenOutLyrics);
    right->Add(look, 0, wxEXPAND);

    columns->Add(left, 1, wxEXPAND | wxRIGHT, 10);
    columns->Add(right, 1, wxEXPAND);
    main->Add(columns, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 10);
    main->Add(CreateButtonSizer(wxOK | wxCANCEL), 0, wxALIGN_RIGHT | wxLEFT | wxRIGHT | wxBOTTOM, 10);
    if (wxWindow* ok = FindWindow(wxID_OK)) {
        ok->SetLabel(wxT("Create..."));
    }
    SetSizerAndFit(main);
    updateVerses();
    updateSize();
    if (size == Custom) {
        m_staffSpace->ChangeValue(number(m_options.staffSpace));
    }
    CentreOnParent();
}

int SlidesDialog::size() const
{
    return m_size->GetSelection();
}

void SlidesDialog::updateVerses()
{
    const int lines = m_lines->GetValue();
    const int verses = std::max(1, (m_info.lyricLines + lines - 1) / lines);
    m_verses->SetValue(verses);
    m_detected->SetLabel(lines == 1 ? wxString::Format(wxT("(%d detected)"), verses)
                         : wxString::Format(wxT("(%d detected from %d lines)"), verses, m_info.lyricLines));
}

void SlidesDialog::updateSize()
{
    const int choice = size();
    if (choice != Custom) {
        m_width->ChangeValue(choice == Wide ? wxT("7.11") : wxT("5.333"));
        m_height->ChangeValue(wxT("4"));
        m_staffSpace->ChangeValue(choice == Wide ? wxT("0.064") : wxT("0.06"));
    }
    m_width->Enable(choice == Custom);
    m_height->Enable(choice == Custom);
}

void SlidesDialog::OnLines(wxSpinEvent&)
{
    updateVerses();
}

void SlidesDialog::OnSize(wxCommandEvent&)
{
    updateSize();
}

void SlidesDialog::OnOk(wxCommandEvent& event)
{
    noqt::SlidesOptions o;
    if (read(o)) {
        event.Skip();
    }
}

bool SlidesDialog::read(noqt::SlidesOptions& o)
{
    o = m_options;
    o.verses = m_verses->GetValue();
    o.linesPerVerse = m_lines->GetValue();
    if (!readNumber(m_width, 1, 40, o.width) || !readNumber(m_height, 1, 40, o.height) || !readNumber(m_staffSpace, 0, 0.25, o.staffSpace)
        || !readNumber(m_lyricsSize, 0, 72, o.lyricsSize)) {
        return false;
    }
    if (size() == Standard) {
        o.width = 16.0 / 3.0; // exactly 4:3
    }
    const bool wide = size() == Wide;
    o.marginLeftRight = wide ? 0.45 : 0.25;
    o.marginTop = wide ? 0.3 : 0.25;
    o.marginBottom = wide ? 0.15 : 0.25;
    o.removeBreaks = m_breaks->GetValue();
    o.removeFrames = m_frames->GetValue();
    o.expandRepeats = m_info.hasRepeats ? m_expand->GetValue() : m_options.expandRepeats;
    o.newSlidePerVerse = m_perVerse->GetValue();
    o.chorusOnNewSlide = m_info.chorusMeasure > 0 ? m_chorus->GetValue() : m_options.chorusOnNewSlide;
    o.measuresPerSystem = m_measures->GetValue();
    o.onlyManualSystemBreaks = m_manual->GetValue();
    o.hidePageNumbers = m_numbers->GetValue();
    o.slideSpacing = m_spacing->GetValue();
    o.lyricsBold = m_bold->GetValue();
    o.evenOutLyrics = m_evenOut->GetValue();
    return true;
}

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
#include "propertiespanel.h"

#include <cmath>

namespace {
wxString fromUtf8(const std::string& s)
{
    return wxString(s.c_str(), wxConvUTF8);
}

std::string toUtf8(const wxString& s)
{
    return std::string(s.mb_str(wxConvUTF8));
}

//! At most the property's decimals, without trailing zeros
wxString formatNumber(double number, int decimals)
{
    wxString s = wxString::Format(wxT("%.*f"), decimals, number);
    if (s.Find(wxT('.')) != wxNOT_FOUND) {
        while (s.Last() == wxT('0')) {
            s.RemoveLast();
        }
        if (s.Last() == wxT('.')) {
            s.RemoveLast();
        }
    }
    return s == wxT("-0") ? wxString(wxT("0")) : s;
}

bool isText(noqt::Property::Kind kind)
{
    return kind == noqt::Property::Kind::Number || kind == noqt::Property::Kind::Text || kind == noqt::Property::Kind::Font;
}

wxString textOf(wxControl* control)
{
    if (wxComboBox* combo = wxDynamicCast(control, wxComboBox)) {
        return combo->GetValue();
    }
    return wxStaticCast(control, wxTextCtrl)->GetValue();
}

void setText(wxControl* control, const wxString& text)
{
    if (textOf(control) == text) {
        return;
    }
    if (wxComboBox* combo = wxDynamicCast(control, wxComboBox)) {
        combo->SetValue(text);
    } else {
        wxStaticCast(control, wxTextCtrl)->ChangeValue(text);
    }
}

//! "3/4" as 3 and 4; false if it isn't a fraction
bool parseFraction(const std::string& text, long& numerator, long& denominator)
{
    const wxString s = fromUtf8(text);
    return s.BeforeFirst(wxT('/')).Trim().Trim(false).ToLong(&numerator)
           && s.AfterFirst(wxT('/')).Trim().Trim(false).ToLong(&denominator);
}

wxString shownText(const noqt::Property& p)
{
    if (p.mixed) {
        return wxEmptyString;
    }
    return p.kind == noqt::Property::Kind::Number ? formatNumber(p.number, p.decimals) : fromUtf8(p.text);
}
}

BEGIN_EVENT_TABLE(PropertiesPanel, wxScrolledWindow)
EVT_IDLE(PropertiesPanel::OnIdle)
EVT_LEFT_DOWN(PropertiesPanel::OnClickBackground)
EVT_SET_FOCUS(PropertiesPanel::OnSetFocus)
END_EVENT_TABLE()

PropertiesPanel::PropertiesPanel(wxWindow* parent, int labelWidth, int controlWidth)
    : wxScrolledWindow(parent, wxID_ANY, wxDefaultPosition, wxSize(290, -1), wxVSCROLL | wxTAB_TRAVERSAL),
    m_labelWidth(labelWidth), m_controlWidth(controlWidth)
{
    SetScrollRate(0, 12);
    for (const std::string& family : noqt::fontFamilies()) {
        m_fonts.Add(fromUtf8(family));
    }
    rebuild(std::vector<noqt::Property>());
}

void PropertiesPanel::setDocument(noqt::Document* doc)
{
    Source source;
    if (doc) {
        source.signature = [doc]() { return doc->selectionSignature(); };
        source.properties = [doc]() { return doc->selectionProperties(); };
        source.set = [doc](const noqt::Property& p) { doc->setSelectionProperty(p); };
        source.reset = [doc](const std::string& id) { doc->resetSelectionProperty(id); };
        source.empty = wxT("Nothing selected");
    }
    setSource(source);
}

void PropertiesPanel::setSource(const Source& source)
{
    m_source = source;
    m_valid = false;
    refresh();
}

wxString PropertiesPanel::foldedSections() const
{
    wxString s;
    for (const std::string& section : m_folded) {
        s += fromUtf8(section) + wxT("\n");
    }
    return s;
}

void PropertiesPanel::setFoldedSections(const wxString& sections)
{
    m_folded.clear();
    wxString rest = sections;
    while (!rest.empty()) {
        const wxString section = rest.BeforeFirst(wxT('\n'));
        rest = rest.AfterFirst(wxT('\n'));
        if (!section.empty()) {
            m_folded.insert(toUtf8(section));
        }
    }
}

void PropertiesPanel::OnFold(wxCommandEvent& event)
{
    for (const auto& title : m_titles) {
        if (title.first == event.GetEventObject()) {
            if (!m_folded.erase(title.second)) {
                m_folded.insert(title.second);
            }
            m_valid = false; // rebuilt when idle, not under the button's event
            m_rows.clear();
            return;
        }
    }
}

//! A click on the panel, or a label in it: the focus comes here, from the score (as a click
//! on any other window takes it), so the keys stop going to the score
void PropertiesPanel::OnClickBackground(wxMouseEvent& event)
{
    wxWindow::SetFocus(); // (wxPanel::SetFocus would give it to the first field, scrolling to it)
    event.Skip();
}

void PropertiesPanel::OnSetFocus(wxFocusEvent&)
{
    // kept here: not passed on to the first field, as a wxPanel would
}

void PropertiesPanel::OnIdle(wxIdleEvent& event)
{
    if (IsShownOnScreen()) {
        refresh();
    }
    event.Skip();
}

void PropertiesPanel::refresh()
{
    const size_t signature = m_source.signature ? m_source.signature() : 0;
    if (m_valid && signature == m_signature) {
        return;
    }
    m_valid = true;
    m_signature = signature;
    const std::vector<noqt::Property> properties = m_source.properties ? m_source.properties() : std::vector<noqt::Property>();
    if (m_rows.empty() || !sameRows(properties)) {
        m_properties = properties;
        rebuild(properties);
        return;
    }
    m_properties = properties;
    m_updating = true;
    size_t row = 0;
    for (const noqt::Property& p : properties) {
        if (!m_folded.count(p.section)) {
            m_rows[row].property = p;
            show(m_rows[row]);
            ++row;
        }
    }
    m_updating = false;
}

bool PropertiesPanel::sameRows(const std::vector<noqt::Property>& properties) const
{
    if (properties.size() != m_properties.size()) {
        return false;
    }
    for (size_t i = 0; i < properties.size(); ++i) {
        const noqt::Property& a = properties[i];
        const noqt::Property& b = m_properties[i];
        if (a.id != b.id || a.unit != b.unit || a.kind != b.kind || a.section != b.section) {
            return false;
        }
    }
    return true;
}

void PropertiesPanel::rebuild(const std::vector<noqt::Property>& properties)
{
    // not under the event handler of a control that goes away
    Freeze();
    m_updating = true;
    m_rows.clear();
    m_titles.clear();
    m_rows.reserve(properties.size()); // (rows are found by their controls)
    SetSizer(NULL);
    DestroyChildren();

    wxBoxSizer* main = new wxBoxSizer(wxVERTICAL);
    if (properties.empty()) {
        wxStaticText* empty = new wxStaticText(this, wxID_ANY, m_source.empty);
        empty->Connect(wxEVT_LEFT_DOWN, wxMouseEventHandler(PropertiesPanel::OnClickBackground), NULL, this);
        main->Add(empty, 0, wxALL, 10);
    }
    std::string section;
    wxFlexGridSizer* grid = NULL;
    for (const noqt::Property& p : properties) {
        if (!grid || p.section != section) {
            section = p.section;
            if (!section.empty()) {
                const bool folded = m_folded.count(section) != 0;
                wxButton* title = new wxButton(this, wxID_ANY, (folded ? wxT("+  ") : wxT("-  ")) + fromUtf8(section), wxDefaultPosition,
                                               wxDefaultSize, wxBU_LEFT | wxNO_BORDER);
                wxFont font = title->GetFont();
                font.SetWeight(wxFONTWEIGHT_BOLD);
                title->SetFont(font);
                title->SetToolTip(folded ? wxT("Show these") : wxT("Hide these"));
                title->Connect(wxEVT_COMMAND_BUTTON_CLICKED, wxCommandEventHandler(PropertiesPanel::OnFold), NULL, this);
                main->Add(title, 0, wxEXPAND | wxLEFT | wxTOP | wxBOTTOM, 2);
                m_titles.push_back(std::make_pair(title, section));
            }
            grid = new wxFlexGridSizer(0, 3, 3, 4);
            main->Add(grid, 0, wxLEFT | wxRIGHT, 8);
        }
        if (!m_folded.count(section)) {
            addRow(grid, p);
        }
    }
    main->AddSpacer(8);
    SetSizer(main);
    Scroll(0, 0);
    m_updating = false;
    Thaw();
    // after Thaw: on Windows a frozen window gets no scroll bar from this
    FitInside();
    Layout();
}

void PropertiesPanel::addRow(wxSizer* sizer, const noqt::Property& p)
{
    using Kind = noqt::Property::Kind;
    Row row;
    row.property = p;
    const wxSize size(m_controlWidth, -1);
    wxBoxSizer* cell = new wxBoxSizer(wxHORIZONTAL);

    wxStaticText* label = new wxStaticText(this, wxID_ANY, p.kind == Kind::Toggle ? wxString() : fromUtf8(p.label), wxDefaultPosition,
                                           wxSize(m_labelWidth, -1));
    label->Connect(wxEVT_LEFT_DOWN, wxMouseEventHandler(PropertiesPanel::OnClickBackground), NULL, this);
    sizer->Add(label, 0, wxALIGN_CENTER_VERTICAL);
    switch (p.kind) {
    case Kind::Toggle: {
        wxCheckBox* box = new wxCheckBox(this, wxID_ANY, fromUtf8(p.label), wxDefaultPosition, wxDefaultSize, wxCHK_3STATE);
        // as wide as its label, up to the room the panel has (the label column, the reset button and
        // a scroll bar take the rest); a label still cut off is shown whole as a tooltip
        const int room = std::max(m_controlWidth, GetClientSize().x - m_labelWidth - 22 - 16 - 20);
        const int best = box->GetBestSize().x;
        box->SetMinSize(wxSize(std::min(std::max(m_controlWidth, best), room), -1));
        if (best > room) {
            box->SetToolTip(fromUtf8(p.label));
        }
        box->Connect(wxEVT_COMMAND_CHECKBOX_CLICKED, wxCommandEventHandler(PropertiesPanel::OnCheck), NULL, this);
        row.control = box;
        break;
    }
    case Kind::Choice: {
        wxChoice* choice = new wxChoice(this, wxID_ANY, wxDefaultPosition, size);
        for (const std::string& c : p.choices) {
            choice->Append(fromUtf8(c));
        }
        choice->Connect(wxEVT_COMMAND_CHOICE_SELECTED, wxCommandEventHandler(PropertiesPanel::OnChoice), NULL, this);
        row.control = choice;
        break;
    }
    case Kind::Font: {
        wxComboBox* combo = new wxComboBox(this, wxID_ANY, wxEmptyString, wxDefaultPosition, size, m_fonts,
                                           wxCB_DROPDOWN | wxTE_PROCESS_ENTER);
        combo->Connect(wxEVT_COMMAND_COMBOBOX_SELECTED, wxCommandEventHandler(PropertiesPanel::OnTextEnter), NULL, this);
        combo->Connect(wxEVT_COMMAND_TEXT_ENTER, wxCommandEventHandler(PropertiesPanel::OnTextEnter), NULL, this);
        row.control = combo;
        break;
    }
    case Kind::Colour: {
        wxColourPickerCtrl* picker = new wxColourPickerCtrl(this, wxID_ANY);
        picker->Connect(wxEVT_COMMAND_COLOURPICKER_CHANGED, wxColourPickerEventHandler(PropertiesPanel::OnColour), NULL, this);
        row.control = picker;
        break;
    }
    case Kind::Fraction: {
        // [3]/[4], as MuseScore's measure properties
        wxTextCtrl* texts[2];
        for (wxTextCtrl*& text : texts) {
            text = new wxTextCtrl(this, wxID_ANY, wxEmptyString, wxDefaultPosition, wxSize(36, -1), wxTE_PROCESS_ENTER);
            text->Connect(wxEVT_COMMAND_TEXT_ENTER, wxCommandEventHandler(PropertiesPanel::OnTextEnter), NULL, this);
            text->Connect(wxEVT_KILL_FOCUS, wxFocusEventHandler(PropertiesPanel::OnKillFocus), NULL, this);
            text->Connect(wxEVT_KEY_DOWN, wxKeyEventHandler(PropertiesPanel::OnKey), NULL, this);
        }
        row.control = texts[0];
        row.denominator = texts[1];
        break;
    }
    case Kind::Number:
    case Kind::Text: {
        const bool number = p.kind == Kind::Number;
        wxTextCtrl* text = new wxTextCtrl(this, wxID_ANY, wxEmptyString, wxDefaultPosition, number ? wxSize(60, -1) : size,
                                          wxTE_PROCESS_ENTER);
        text->Connect(wxEVT_COMMAND_TEXT_ENTER, wxCommandEventHandler(PropertiesPanel::OnTextEnter), NULL, this);
        text->Connect(wxEVT_KILL_FOCUS, wxFocusEventHandler(PropertiesPanel::OnKillFocus), NULL, this);
        text->Connect(wxEVT_KEY_DOWN, wxKeyEventHandler(PropertiesPanel::OnKey), NULL, this);
        row.control = text;
        break;
    }
    }
    cell->Add(row.control, 0, wxALIGN_CENTER_VERTICAL);
    if (p.kind == Kind::Fraction) {
        wxSpinButton** spins[2] = { &row.spin, &row.spin2 };
        for (int i = 0; i < 2; ++i) {
            wxSpinButton* spin = new wxSpinButton(this, wxID_ANY, wxDefaultPosition, wxSize(-1, row.control->GetSize().y),
                                                  wxSP_VERTICAL | wxSP_ARROW_KEYS | wxSP_WRAP);
            spin->SetRange(-1000, 1000);
            spin->SetValue(0);
            spin->Connect(wxEVT_SCROLL_LINEUP, wxSpinEventHandler(PropertiesPanel::OnSpinUp), NULL, this);
            spin->Connect(wxEVT_SCROLL_LINEDOWN, wxSpinEventHandler(PropertiesPanel::OnSpinDown), NULL, this);
            *spins[i] = spin;
            cell->Add(spin, 0, wxALIGN_CENTER_VERTICAL);
            if (i == 0) {
                cell->Add(new wxStaticText(this, wxID_ANY, wxT("/")), 0, wxALIGN_CENTER_VERTICAL | wxLEFT | wxRIGHT, 4);
                cell->Add(row.denominator, 0, wxALIGN_CENTER_VERTICAL);
            }
        }
    }
    if (p.kind == Kind::Number) {
        row.spin = new wxSpinButton(this, wxID_ANY, wxDefaultPosition, wxSize(-1, row.control->GetSize().y),
                                    wxSP_VERTICAL | wxSP_ARROW_KEYS | wxSP_WRAP);
        row.spin->SetRange(-1000, 1000);
        row.spin->SetValue(0);
        row.spin->Connect(wxEVT_SCROLL_LINEUP, wxSpinEventHandler(PropertiesPanel::OnSpinUp), NULL, this);
        row.spin->Connect(wxEVT_SCROLL_LINEDOWN, wxSpinEventHandler(PropertiesPanel::OnSpinDown), NULL, this);
        cell->Add(row.spin, 0, wxALIGN_CENTER_VERTICAL);
        cell->Add(new wxStaticText(this, wxID_ANY, fromUtf8(p.unit)), 0, wxALIGN_CENTER_VERTICAL | wxLEFT, 4);
    }
    cell->SetMinSize(wxSize(m_controlWidth, -1));
    sizer->Add(cell, 0, wxALIGN_CENTER_VERTICAL);
    row.reset = new wxButton(this, wxID_ANY, wxT("x"), wxDefaultPosition, wxSize(22, 22));
    row.reset->SetToolTip(wxT("Reset to the style's value"));
    row.reset->Connect(wxEVT_COMMAND_BUTTON_CLICKED, wxCommandEventHandler(PropertiesPanel::OnReset), NULL, this);
    sizer->Add(row.reset, 0, wxALIGN_CENTER_VERTICAL);

    show(row);
    m_rows.push_back(row);
}

//! The property's value in its controls
void PropertiesPanel::show(Row& row)
{
    using Kind = noqt::Property::Kind;
    const noqt::Property& p = row.property;
    switch (p.kind) {
    case Kind::Toggle:
        wxStaticCast(row.control, wxCheckBox)->Set3StateValue(p.mixed ? wxCHK_UNDETERMINED : p.on ? wxCHK_CHECKED : wxCHK_UNCHECKED);
        break;
    case Kind::Choice:
        wxStaticCast(row.control, wxChoice)->SetSelection(p.mixed ? wxNOT_FOUND : p.choice);
        break;
    case Kind::Colour:
        wxStaticCast(row.control, wxColourPickerCtrl)->SetColour(wxColour(fromUtf8(p.text)));
        break;
    case Kind::Fraction: {
        long n = 0, d = 0;
        const bool shown = !p.mixed && parseFraction(p.text, n, d);
        setText(row.control, shown ? wxString::Format(wxT("%ld"), n) : wxString());
        setText(row.denominator, shown ? wxString::Format(wxT("%ld"), d) : wxString());
        break;
    }
    default:
        setText(row.control, shownText(p));
        break;
    }
    row.reset->Enable(!p.isDefault);
}

size_t PropertiesPanel::rowOf(wxObject* control) const
{
    for (size_t i = 0; i < m_rows.size(); ++i) {
        const Row& r = m_rows[i];
        if (control == r.control || control == r.spin || control == r.reset || (control && (control == r.denominator || control == r.spin2))) {
            return i;
        }
    }
    return m_rows.size();
}

//! Gives the selection the row's property
void PropertiesPanel::apply(size_t index)
{
    // not to another selection than the one shown (e.g. a click on the score that
    // takes the focus from a changed text field)
    if (!m_source.signature || m_source.signature() != m_signature) {
        return;
    }
    const noqt::Property p = m_rows[index].property;
    m_source.set(p);
    m_valid = false; // shown again when idle, not from within the control's event
    if (onChanged) {
        onChanged();
    }
}

void PropertiesPanel::commitText(size_t index)
{
    Row& row = m_rows[index];
    noqt::Property& p = row.property;
    if (p.kind == noqt::Property::Kind::Fraction) {
        wxString numerator = textOf(row.control);
        wxString denominator = row.denominator->GetValue();
        numerator.Trim().Trim(false);
        denominator.Trim().Trim(false);
        long n = 0, d = 0, n0 = 0, d0 = 0;
        if (numerator.empty() || denominator.empty()) {
            return; // (one of them isn't typed yet)
        }
        if (!numerator.ToLong(&n) || !denominator.ToLong(&d)) {
            m_updating = true;
            show(row);
            m_updating = false;
            return;
        }
        if (!p.mixed && parseFraction(p.text, n0, d0) && n == n0 && d == d0) {
            return;
        }
        p.text = toUtf8(wxString::Format(wxT("%ld/%ld"), n, d));
        apply(index); // (a length a measure can't have is refused, and the old one shown again)
        return;
    }
    const wxString text = textOf(row.control);
    if (text == shownText(p)) {
        return; // unchanged (or still mixed)
    }
    if (p.kind == noqt::Property::Kind::Number) {
        wxString number = text;
        number.Replace(wxT(","), wxT("."));
        double value = 0.0;
        if (!number.ToDouble(&value)) {
            m_updating = true;
            setText(row.control, shownText(p));
            m_updating = false;
            return;
        }
        p.number = value;
    } else {
        if (text.empty() && p.kind == noqt::Property::Kind::Font) {
            return;
        }
        p.text = toUtf8(text);
    }
    apply(index);
}

void PropertiesPanel::OnCheck(wxCommandEvent& event)
{
    const size_t i = rowOf(event.GetEventObject());
    if (m_updating || i == m_rows.size()) {
        return;
    }
    noqt::Property& p = m_rows[i].property;
    p.on = p.mixed || !p.on; // mixed: all on
    apply(i);
}

void PropertiesPanel::OnChoice(wxCommandEvent& event)
{
    const size_t i = rowOf(event.GetEventObject());
    if (m_updating || i == m_rows.size()) {
        return;
    }
    m_rows[i].property.choice = event.GetSelection();
    apply(i);
}

void PropertiesPanel::OnColour(wxColourPickerEvent& event)
{
    const size_t i = rowOf(event.GetEventObject());
    if (m_updating || i == m_rows.size()) {
        return;
    }
    const wxColour c = event.GetColour();
    m_rows[i].property.text = toUtf8(wxString::Format(wxT("#%02X%02X%02X"), c.Red(), c.Green(), c.Blue()));
    apply(i);
}

void PropertiesPanel::OnTextEnter(wxCommandEvent& event)
{
    const size_t i = rowOf(event.GetEventObject());
    if (m_updating || i == m_rows.size()) {
        return;
    }
    commitText(i);
    if (onDone && event.GetEventType() == wxEVT_COMMAND_TEXT_ENTER) {
        onDone();
    }
}

void PropertiesPanel::OnKillFocus(wxFocusEvent& event)
{
    const size_t i = rowOf(event.GetEventObject());
    if (!m_updating && i < m_rows.size() && !IsBeingDeleted()) {
        commitText(i);
    }
    event.Skip();
}

void PropertiesPanel::OnKey(wxKeyEvent& event)
{
    const size_t i = rowOf(event.GetEventObject());
    if (i == m_rows.size()) {
        event.Skip();
        return;
    }
    Row& row = m_rows[i];
    switch (event.GetKeyCode()) {
    case WXK_ESCAPE:
        m_updating = true;
        if (row.denominator) {
            show(row);
        } else {
            setText(row.control, shownText(row.property));
        }
        m_updating = false;
        if (onDone) {
            onDone();
        }
        return;
    case WXK_UP:
    case WXK_DOWN:
        if (row.spin) {
            step(event.GetEventObject(), event.GetKeyCode() == WXK_UP ? 1 : -1);
            return;
        }
        break;
    default:
        break;
    }
    event.Skip();
}

void PropertiesPanel::OnSpinUp(wxSpinEvent& event)
{
    step(event.GetEventObject(), 1);
}

void PropertiesPanel::OnSpinDown(wxSpinEvent& event)
{
    step(event.GetEventObject(), -1);
}

void PropertiesPanel::step(wxObject* control, int direction)
{
    const size_t i = rowOf(control);
    if (m_updating || i == m_rows.size()) {
        return;
    }
    noqt::Property& p = m_rows[i].property;
    if (p.kind == noqt::Property::Kind::Fraction) {
        // the numerator by 1, the denominator by doubling or halving (it's a power of 2)
        long n = 4, d = 4;
        parseFraction(p.text, n, d);
        if (control == m_rows[i].denominator || control == m_rows[i].spin2) {
            const long next = direction > 0 ? d * 2 : d / 2;
            if (next < 1 || next > 128 || n > 16 * next) {
                return;
            }
            d = next;
        } else {
            if (n + direction < 1 || n + direction > 16 * d) {
                return;
            }
            n += direction;
        }
        p.text = toUtf8(wxString::Format(wxT("%ld/%ld"), n, d));
        p.mixed = false;
        m_updating = true;
        show(m_rows[i]);
        m_updating = false;
        apply(i);
        // a held button steps again before the next idle: from this value, on this selection
        m_signature = m_source.signature ? m_source.signature() : 0;
        return;
    }
    const double value = std::min(std::max(p.number + direction * p.step, p.min), p.max);
    if (std::fabs(value - p.number) < 1e-9 && !p.mixed) {
        return;
    }
    p.number = value;
    p.mixed = false;
    m_updating = true;
    setText(m_rows[i].control, shownText(p));
    m_updating = false;
    apply(i);
    // a held button steps again before the next idle: from this value, on this selection
    m_signature = m_source.signature ? m_source.signature() : 0;
}

void PropertiesPanel::OnReset(wxCommandEvent& event)
{
    const size_t i = rowOf(event.GetEventObject());
    if (m_updating || i == m_rows.size() || !m_source.signature || m_source.signature() != m_signature) {
        return;
    }
    const std::string id = m_rows[i].property.id;
    m_source.reset(id);
    m_valid = false;
    if (onChanged) {
        onChanged();
    }
}

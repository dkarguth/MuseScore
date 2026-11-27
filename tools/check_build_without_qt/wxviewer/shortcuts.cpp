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
#include "shortcuts.h"

#include <wx/ffile.h>
#include <wx/filename.h>
#include <wx/tokenzr.h>

#include <algorithm>

namespace {
struct NamedKey {
    int code;
    const wxChar* name;
};

// Keys named in shortcuts (several key codes can share a name)
const NamedKey NAMED_KEYS[] = {
    { WXK_UP, wxT("Up") }, { WXK_DOWN, wxT("Down") }, { WXK_LEFT, wxT("Left") }, { WXK_RIGHT, wxT("Right") },
    { WXK_NUMPAD_UP, wxT("Up") }, { WXK_NUMPAD_DOWN, wxT("Down") },
    { WXK_NUMPAD_LEFT, wxT("Left") }, { WXK_NUMPAD_RIGHT, wxT("Right") },
    { WXK_DELETE, wxT("Delete") }, { WXK_NUMPAD_DELETE, wxT("Delete") }, { WXK_BACK, wxT("Backspace") },
    { WXK_ESCAPE, wxT("Escape") }, { WXK_RETURN, wxT("Enter") }, { WXK_NUMPAD_ENTER, wxT("Enter") },
    { WXK_TAB, wxT("Tab") }, { WXK_HOME, wxT("Home") }, { WXK_END, wxT("End") },
    { WXK_NUMPAD_HOME, wxT("Home") }, { WXK_NUMPAD_END, wxT("End") },
    { WXK_PAGEUP, wxT("PageUp") }, { WXK_PAGEDOWN, wxT("PageDown") },
    { WXK_NUMPAD_PAGEUP, wxT("PageUp") }, { WXK_NUMPAD_PAGEDOWN, wxT("PageDown") },
    { WXK_INSERT, wxT("Insert") }, { WXK_NUMPAD_INSERT, wxT("Insert") },
    { WXK_F1, wxT("F1") }, { WXK_F2, wxT("F2") }, { WXK_F3, wxT("F3") }, { WXK_F4, wxT("F4") },
    { WXK_F5, wxT("F5") }, { WXK_F6, wxT("F6") }, { WXK_F7, wxT("F7") }, { WXK_F8, wxT("F8") },
    { WXK_F9, wxT("F9") }, { WXK_F10, wxT("F10") }, { WXK_F11, wxT("F11") }, { WXK_F12, wxT("F12") },
};

wxString namedKey(int code)
{
    for (const NamedKey& k : NAMED_KEYS) {
        if (k.code == code) {
            return k.name;
        }
    }
    return wxEmptyString;
}

bool isKnownName(const wxString& name)
{
    for (const NamedKey& k : NAMED_KEYS) {
        if (name.CmpNoCase(k.name) == 0) {
            return true;
        }
    }
    return name.CmpNoCase(wxT("Space")) == 0 || name.CmpNoCase(wxT("Semicolon")) == 0;
}

//! The name of a printable character key
wxString charName(wxChar c)
{
    if (c == wxT(' ')) {
        return wxT("Space");
    }
    if (c == wxT(';')) {
        return wxT("Semicolon");
    }
    return wxString(c, 1);
}

wxString withModifiers(const wxKeyEvent& event, const wxString& key, bool shift)
{
    wxString s;
    if (event.ControlDown()) {
        s += wxT("Ctrl+");
    }
    if (event.AltDown()) {
        s += wxT("Alt+");
    }
    if (shift) {
        s += wxT("Shift+");
    }
    return s + key;
}

const wxChar* SEPARATOR = wxT("; ");
}

wxString shortcuts::fromKeyDown(const wxKeyEvent& event)
{
    const int code = event.GetKeyCode();
    const wxString named = namedKey(code);
    if (!named.empty()) {
        return withModifiers(event, named, event.ShiftDown());
    }
    if (!event.ControlDown() && !event.AltDown()) {
        return wxEmptyString; // a character: EVT_CHAR names it
    }
    // With Ctrl or Alt: name the key itself
    if (code >= 'A' && code <= 'Z') {
        return withModifiers(event, wxString(wxChar(code), 1), event.ShiftDown());
    }
    if (code >= 'a' && code <= 'z') {
        return withModifiers(event, wxString(wxChar(code - 'a' + 'A'), 1), event.ShiftDown());
    }
    if (code >= WXK_NUMPAD0 && code <= WXK_NUMPAD9) {
        return withModifiers(event, wxString(wxChar('0' + code - WXK_NUMPAD0), 1), event.ShiftDown());
    }
    if (code == WXK_NUMPAD_ADD) {
        return withModifiers(event, wxT("+"), event.ShiftDown());
    }
    if (code == WXK_NUMPAD_SUBTRACT) {
        return withModifiers(event, wxT("-"), event.ShiftDown());
    }
    if (code == WXK_SPACE) {
        return withModifiers(event, wxT("Space"), event.ShiftDown());
    }
    if (code > 32 && code < 127) {
        return withModifiers(event, charName(wxChar(code)), event.ShiftDown());
    }
    return wxEmptyString; // a lone modifier, or unknown
}

wxString shortcuts::fromChar(const wxKeyEvent& event)
{
    if (event.ControlDown() || event.AltDown()) {
        return wxEmptyString;
    }
#if wxUSE_UNICODE
    wxChar c = event.GetUnicodeKey();
    if (c == 0) {
        c = wxChar(event.GetKeyCode());
    }
#else
    const wxChar c = wxChar(event.GetKeyCode());
#endif
    if (c < 32 || c == 127) {
        return wxEmptyString;
    }
    if (c >= 'a' && c <= 'z') {
        return wxString(wxChar(c - 'a' + 'A'), 1);
    }
    if (c >= 'A' && c <= 'Z') {
        return wxT("Shift+") + wxString(c, 1);
    }
    return charName(c);
}

wxString shortcuts::normalize(const wxString& shortcut)
{
    wxString rest = shortcut;
    rest.Trim(true).Trim(false);
    bool ctrl = false, alt = false, shift = false;
    for (;;) {
        if (rest.Lower().StartsWith(wxT("ctrl+")) && rest.length() > 5) {
            ctrl = true;
            rest = rest.Mid(5);
        } else if (rest.Lower().StartsWith(wxT("alt+")) && rest.length() > 4) {
            alt = true;
            rest = rest.Mid(4);
        } else if (rest.Lower().StartsWith(wxT("shift+")) && rest.length() > 6) {
            shift = true;
            rest = rest.Mid(6);
        } else {
            break;
        }
    }
    if (rest.empty()) {
        return wxEmptyString;
    }
    wxString key;
    if (rest.length() == 1) {
        const wxChar c = rest[0];
        key = (c >= 'a' && c <= 'z') ? wxString(wxChar(c - 'a' + 'A'), 1) : rest;
        if (c == wxT(' ')) {
            key = wxT("Space");
        } else if (c == wxT(';')) {
            key = wxT("Semicolon");
        }
    } else if (isKnownName(rest)) {
        // canonical capitalisation
        for (const NamedKey& k : NAMED_KEYS) {
            if (rest.CmpNoCase(k.name) == 0) {
                key = k.name;
            }
        }
        if (rest.CmpNoCase(wxT("Space")) == 0) {
            key = wxT("Space");
        } else if (rest.CmpNoCase(wxT("Semicolon")) == 0) {
            key = wxT("Semicolon");
        }
    } else {
        return wxEmptyString;
    }
    wxString s;
    if (ctrl) {
        s += wxT("Ctrl+");
    }
    if (alt) {
        s += wxT("Alt+");
    }
    if (shift) {
        s += wxT("Shift+");
    }
    return s + key;
}

std::vector<wxString> shortcuts::split(const wxString& list)
{
    std::vector<wxString> out;
    wxStringTokenizer tokens(list, wxT(";"));
    while (tokens.HasMoreTokens()) {
        const wxString s = normalize(tokens.GetNextToken());
        if (!s.empty() && std::find(out.begin(), out.end(), s) == out.end()) {
            out.push_back(s);
        }
    }
    return out;
}

wxString shortcuts::join(const std::vector<wxString>& list)
{
    wxString s;
    for (const wxString& item : list) {
        if (!s.empty()) {
            s += SEPARATOR;
        }
        s += item;
    }
    return s;
}

wxString shortcuts::plainLabel(const wxString& label)
{
    wxString s = label;
    s.Replace(wxT("&"), wxEmptyString);
    if (s.EndsWith(wxT("..."))) {
        s = s.Left(s.length() - 3);
    }
    return s;
}

// --- Keymap ---------------------------------------------------------------------

void Keymap::setDefaults(const std::vector<Action>& actions)
{
    m_defaults.clear();
    for (const Action& a : actions) {
        m_defaults[a.id] = shortcuts::split(a.defaults);
    }
    m_shortcuts = m_defaults;
}

bool Keymap::load(const wxString& path, wxString& error)
{
    if (!wxFileName::FileExists(path)) {
        return true; // defaults
    }
    wxFFile file(path, wxT("rb"));
    wxString text;
    if (!file.IsOpened() || !file.ReadAll(&text, wxConvUTF8)) {
        error = wxT("Can't read ") + path;
        return false;
    }
    wxStringTokenizer lines(text, wxT("\r\n"));
    int lineNo = 0;
    wxString problems;
    while (lines.HasMoreTokens()) {
        wxString line = lines.GetNextToken();
        ++lineNo;
        line = line.BeforeFirst(wxT('#')); // comments
        line.Trim(true).Trim(false);
        if (line.empty()) {
            continue;
        }
        const int eq = line.Find(wxT('='));
        if (eq == wxNOT_FOUND) {
            problems += wxString::Format(wxT("line %d: no \"=\"\n"), lineNo);
            continue;
        }
        wxString id = line.Left(eq);
        id.Trim(true).Trim(false);
        const std::string key(id.mb_str(wxConvUTF8));
        if (m_defaults.find(key) == m_defaults.end()) {
            problems += wxString::Format(wxT("line %d: unknown action \"%s\"\n"), lineNo, id.c_str());
            continue;
        }
        m_shortcuts[key] = shortcuts::split(line.Mid(eq + 1));
    }
    if (!problems.empty()) {
        error = path + wxT(":\n") + problems;
        return false;
    }
    return true;
}

bool Keymap::save(const wxString& path, const std::vector<Action>& actions, wxString& error) const
{
    wxFileName name(path);
    if (!name.DirExists() && !wxFileName::Mkdir(name.GetPath(), 0755, wxPATH_MKDIR_FULL)) {
        error = wxT("Can't create ") + name.GetPath();
        return false;
    }

    wxString text;
    text += wxT("# Hymn Viewer keyboard shortcuts\n");
    text += wxT("#\n");
    text += wxT("# One action per line:  action-id = shortcut; another shortcut\n");
    text += wxT("# Nothing after \"=\" means no shortcut; actions not listed keep their defaults.\n");
    text += wxT("# Letters are upper case (\"T\" is the t key, \"Shift+T\" with Shift); other keys are\n");
    text += wxT("# the character they type (\"+\", \"=\") or a name (Up, Delete, Escape, F1, ...).\n");
    text += wxT("# Modifiers come first, in the order Ctrl+Alt+Shift+.\n");
    wxString category;
    for (const Action& a : actions) {
        if (a.category != category) {
            category = a.category;
            text += wxT("\n# ") + category + wxT("\n");
        }
        wxString line = wxString::FromAscii(a.id.c_str()) + wxT(" = ") + shortcuts::join(shortcutsFor(a.id));
        if (line.length() < 44) {
            line += wxString(wxT(' '), 44 - line.length());
        }
        text += line + wxT(" # ") + shortcuts::plainLabel(a.label) + wxT("\n");
    }

    wxFFile file(path, wxT("wb"));
    if (!file.IsOpened() || !file.Write(text, wxConvUTF8)) {
        error = wxT("Can't write ") + path;
        return false;
    }
    return true;
}

std::vector<wxString> Keymap::shortcutsFor(const std::string& actionId) const
{
    auto it = m_shortcuts.find(actionId);
    return it != m_shortcuts.end() ? it->second : std::vector<wxString>();
}

void Keymap::setShortcuts(const std::string& actionId, const std::vector<wxString>& list)
{
    m_shortcuts[actionId] = list;
}

void Keymap::resetToDefault(const std::string& actionId)
{
    m_shortcuts[actionId] = m_defaults[actionId];
}

void Keymap::resetAll()
{
    m_shortcuts = m_defaults;
}

std::string Keymap::actionFor(const wxString& shortcut) const
{
    for (const auto& [id, list] : m_shortcuts) {
        if (std::find(list.begin(), list.end(), shortcut) != list.end()) {
            return id;
        }
    }
    return std::string();
}

// --- Capturing a shortcut -----------------------------------------------------------

namespace {
//! Shows the key pressed while it has the focus. A plain window that takes the
//! focus itself (a wxPanel would pass it on to its children), once the dialog is up.
class KeyCapture : public wxWindow
{
public:
    explicit KeyCapture(wxWindow* parent)
        : wxWindow(parent, wxID_ANY, wxDefaultPosition, wxSize(400, 48), wxWANTS_CHARS | wxSUNKEN_BORDER)
    {
        SetBackgroundColour(wxSystemSettings::GetColour(wxSYS_COLOUR_WINDOW));
        m_text = new wxStaticText(this, wxID_ANY, wxT("Press a key..."), wxPoint(10, 14));
    }

    bool AcceptsFocus() const override { return true; }
    bool AcceptsFocusFromKeyboard() const override { return true; }

    std::function<void(const wxString&)> onCaptured;

private:
    void OnIdle(wxIdleEvent& event)
    {
        if (!m_focused) {
            m_focused = true;
            SetFocus();
        }
        event.Skip();
    }

    void OnKeyDown(wxKeyEvent& event)
    {
        const wxString s = shortcuts::fromKeyDown(event);
        if (s.empty()) {
            event.Skip(); // becomes EVT_CHAR, unless a lone modifier
            return;
        }
        captured(s);
    }

    void OnChar(wxKeyEvent& event)
    {
        const wxString s = shortcuts::fromChar(event);
        if (!s.empty()) {
            captured(s);
        }
    }

    void captured(const wxString& s)
    {
        m_text->SetLabel(s);
        if (onCaptured) {
            onCaptured(s);
        }
    }

    void OnClick(wxMouseEvent&) { SetFocus(); }

    bool m_focused = false;
    wxStaticText* m_text = nullptr;
    DECLARE_EVENT_TABLE()
};

BEGIN_EVENT_TABLE(KeyCapture, wxWindow)
    EVT_IDLE(KeyCapture::OnIdle)
    EVT_KEY_DOWN(KeyCapture::OnKeyDown)
    EVT_CHAR(KeyCapture::OnChar)
    EVT_LEFT_DOWN(KeyCapture::OnClick)
END_EVENT_TABLE()

enum {
    ID_CHANGE = wxID_HIGHEST + 1,
    ID_ADD,
    ID_REMOVE,
    ID_RESET,
    ID_RESET_ALL,
};
}

// --- ShortcutsDialog -------------------------------------------------------------------

BEGIN_EVENT_TABLE(ShortcutsDialog, wxDialog)
    EVT_BUTTON(ID_CHANGE, ShortcutsDialog::OnChange)
    EVT_BUTTON(ID_ADD, ShortcutsDialog::OnAdd)
    EVT_BUTTON(ID_REMOVE, ShortcutsDialog::OnRemove)
    EVT_BUTTON(ID_RESET, ShortcutsDialog::OnReset)
    EVT_BUTTON(ID_RESET_ALL, ShortcutsDialog::OnResetAll)
    EVT_LIST_ITEM_ACTIVATED(wxID_ANY, ShortcutsDialog::OnActivate)
    EVT_UPDATE_UI(ID_CHANGE, ShortcutsDialog::OnUpdateButtons)
    EVT_UPDATE_UI(ID_ADD, ShortcutsDialog::OnUpdateButtons)
    EVT_UPDATE_UI(ID_REMOVE, ShortcutsDialog::OnUpdateButtons)
    EVT_UPDATE_UI(ID_RESET, ShortcutsDialog::OnUpdateButtons)
END_EVENT_TABLE()

ShortcutsDialog::ShortcutsDialog(wxWindow* parent, const std::vector<Action>& actions, const Keymap& keymap,
                                 const wxString& filePath)
    : wxDialog(parent, wxID_ANY, wxT("Keyboard Shortcuts"), wxDefaultPosition, wxSize(640, 560),
               wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER),
    m_actions(actions), m_keymap(keymap)
{
    wxBoxSizer* top = new wxBoxSizer(wxVERTICAL);

    m_list = new wxListCtrl(this, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxLC_REPORT | wxLC_SINGLE_SEL);
    m_list->InsertColumn(0, wxT("Category"), wxLIST_FORMAT_LEFT, 110);
    m_list->InsertColumn(1, wxT("Action"), wxLIST_FORMAT_LEFT, 240);
    m_list->InsertColumn(2, wxT("Shortcut"), wxLIST_FORMAT_LEFT, 220);
    top->Add(m_list, 1, wxEXPAND | wxALL, 8);

    wxBoxSizer* buttons = new wxBoxSizer(wxHORIZONTAL);
    buttons->Add(new wxButton(this, ID_CHANGE, wxT("&Change...")), 0, wxRIGHT, 4);
    buttons->Add(new wxButton(this, ID_ADD, wxT("&Add...")), 0, wxRIGHT, 4);
    buttons->Add(new wxButton(this, ID_REMOVE, wxT("&Remove")), 0, wxRIGHT, 4);
    buttons->Add(new wxButton(this, ID_RESET, wxT("Reset to &Default")), 0, wxRIGHT, 4);
    buttons->AddStretchSpacer();
    buttons->Add(new wxButton(this, ID_RESET_ALL, wxT("Reset A&ll")), 0);
    top->Add(buttons, 0, wxEXPAND | wxLEFT | wxRIGHT, 8);

    top->Add(new wxStaticText(this, wxID_ANY, wxT("Saved in ") + filePath), 0, wxALL, 8);

    wxBoxSizer* okCancel = new wxBoxSizer(wxHORIZONTAL);
    okCancel->AddStretchSpacer();
    okCancel->Add(new wxButton(this, wxID_OK, wxT("OK")), 0, wxRIGHT, 4);
    okCancel->Add(new wxButton(this, wxID_CANCEL, wxT("Cancel")), 0);
    top->Add(okCancel, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 8);

    SetSizer(top);
    fillList();
}

void ShortcutsDialog::fillList()
{
    m_list->DeleteAllItems();
    for (size_t i = 0; i < m_actions.size(); ++i) {
        const long row = m_list->InsertItem(static_cast<long>(i), m_actions[i].category);
        m_list->SetItem(row, 1, shortcuts::plainLabel(m_actions[i].label));
        m_list->SetItemData(row, static_cast<long>(i));
        updateRow(row);
    }
}

void ShortcutsDialog::updateRow(long row)
{
    const Action& a = m_actions[static_cast<size_t>(m_list->GetItemData(row))];
    m_list->SetItem(row, 2, shortcuts::join(m_keymap.shortcutsFor(a.id)));
}

long ShortcutsDialog::selectedRow() const
{
    return m_list->GetNextItem(-1, wxLIST_NEXT_ALL, wxLIST_STATE_SELECTED);
}

bool ShortcutsDialog::capture(const Action& action, wxString& shortcut)
{
    wxDialog dlg(this, wxID_ANY, wxT("Shortcut for ") + shortcuts::plainLabel(action.label));
    wxBoxSizer* top = new wxBoxSizer(wxVERTICAL);
    top->Add(new wxStaticText(&dlg, wxID_ANY, wxT("Press the new shortcut, then click OK.")), 0, wxALL, 10);
    KeyCapture* keys = new KeyCapture(&dlg);
    top->Add(keys, 0, wxEXPAND | wxLEFT | wxRIGHT, 10);
    // wide enough for "Currently used by ..." (the dialog is sized before it's filled in)
    wxStaticText* note = new wxStaticText(&dlg, wxID_ANY, wxEmptyString, wxDefaultPosition, wxSize(400, -1));
    top->Add(note, 0, wxEXPAND | wxALL, 10);
    wxBoxSizer* okCancel = new wxBoxSizer(wxHORIZONTAL);
    okCancel->AddStretchSpacer();
    wxButton* ok = new wxButton(&dlg, wxID_OK, wxT("OK"));
    ok->Enable(false);
    okCancel->Add(ok, 0, wxRIGHT, 4);
    okCancel->Add(new wxButton(&dlg, wxID_CANCEL, wxT("Cancel")), 0);
    top->Add(okCancel, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, 10);
    dlg.SetSizerAndFit(top);

    wxString captured;
    keys->onCaptured = [&](const wxString& s) {
        captured = s;
        ok->Enable(true);
        const std::string other = m_keymap.actionFor(s);
        wxString text;
        if (!other.empty() && other != action.id) {
            for (const Action& a : m_actions) {
                if (a.id == other) {
                    text = wxT("Currently used by \"") + shortcuts::plainLabel(a.label) + wxT("\"");
                }
            }
        }
        note->SetLabel(text);
    };
    keys->SetFocus();
    if (dlg.ShowModal() != wxID_OK || captured.empty()) {
        return false;
    }
    shortcut = captured;
    return true;
}

bool ShortcutsDialog::resolveConflict(const Action& action, const wxString& shortcut)
{
    const std::string other = m_keymap.actionFor(shortcut);
    if (other.empty() || other == action.id) {
        return true;
    }
    wxString otherLabel;
    for (const Action& a : m_actions) {
        if (a.id == other) {
            otherLabel = shortcuts::plainLabel(a.label);
        }
    }
    const int answer = wxMessageBox(shortcut + wxT(" is used by \"") + otherLabel + wxT("\".\n\nUse it for \"")
                                    + shortcuts::plainLabel(action.label) + wxT("\" instead?"),
                                    wxT("Keyboard Shortcuts"), wxYES_NO | wxICON_QUESTION, this);
    if (answer != wxYES) {
        return false;
    }
    std::vector<wxString> list = m_keymap.shortcutsFor(other);
    list.erase(std::remove(list.begin(), list.end(), shortcut), list.end());
    m_keymap.setShortcuts(other, list);
    for (long row = 0; row < m_list->GetItemCount(); ++row) {
        if (m_actions[static_cast<size_t>(m_list->GetItemData(row))].id == other) {
            updateRow(row);
        }
    }
    return true;
}

void ShortcutsDialog::OnChange(wxCommandEvent&)
{
    const long row = selectedRow();
    if (row < 0) {
        return;
    }
    const Action& a = m_actions[static_cast<size_t>(m_list->GetItemData(row))];
    wxString s;
    if (capture(a, s) && resolveConflict(a, s)) {
        m_keymap.setShortcuts(a.id, { s });
        updateRow(row);
    }
}

void ShortcutsDialog::OnAdd(wxCommandEvent&)
{
    const long row = selectedRow();
    if (row < 0) {
        return;
    }
    const Action& a = m_actions[static_cast<size_t>(m_list->GetItemData(row))];
    wxString s;
    if (capture(a, s) && resolveConflict(a, s)) {
        std::vector<wxString> list = m_keymap.shortcutsFor(a.id);
        if (std::find(list.begin(), list.end(), s) == list.end()) {
            list.push_back(s);
        }
        m_keymap.setShortcuts(a.id, list);
        updateRow(row);
    }
}

void ShortcutsDialog::OnRemove(wxCommandEvent&)
{
    const long row = selectedRow();
    if (row >= 0) {
        m_keymap.setShortcuts(m_actions[static_cast<size_t>(m_list->GetItemData(row))].id, {});
        updateRow(row);
    }
}

void ShortcutsDialog::OnReset(wxCommandEvent&)
{
    const long row = selectedRow();
    if (row < 0) {
        return;
    }
    const Action& a = m_actions[static_cast<size_t>(m_list->GetItemData(row))];
    // The defaults may be in use elsewhere by now
    std::vector<wxString> kept;
    Keymap defaults = m_keymap;
    defaults.resetToDefault(a.id);
    for (const wxString& s : defaults.shortcutsFor(a.id)) {
        if (resolveConflict(a, s)) {
            kept.push_back(s);
        }
    }
    m_keymap.setShortcuts(a.id, kept);
    updateRow(row);
}

void ShortcutsDialog::OnResetAll(wxCommandEvent&)
{
    if (wxMessageBox(wxT("Set every shortcut back to its default?"), wxT("Keyboard Shortcuts"),
                     wxYES_NO | wxICON_QUESTION, this) == wxYES) {
        m_keymap.resetAll();
        for (long row = 0; row < m_list->GetItemCount(); ++row) {
            updateRow(row);
        }
    }
}

void ShortcutsDialog::OnActivate(wxListEvent& event)
{
    wxCommandEvent change(wxEVT_COMMAND_BUTTON_CLICKED, ID_CHANGE);
    OnChange(change);
    event.Skip();
}

void ShortcutsDialog::OnUpdateButtons(wxUpdateUIEvent& event)
{
    event.Enable(selectedRow() >= 0);
}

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

//! Re-definable keyboard shortcuts for the composer (wxWidgets 2.8 and 3.x).
//!
//! Every command is an Action with an id, a label and default shortcuts. The
//! user's bindings live in a plain text file (one "action-id = shortcut; ..."
//! line per action), edited with ShortcutsDialog or by hand.
//!
//! Shortcut names: modifiers in the order Ctrl+Alt+Shift+, then the key.
//! - Letters are upper case: "T" is the t key, "Shift+T" with Shift.
//! - Other characters are what the key types: "+", "-", "=", ".", "0".
//!   (So "+" works whatever Shift combination types it on a keyboard layout.)
//!   Space and ";" are "Space" and "Semicolon".
//! - Named keys: Up, Down, Left, Right, Delete, Backspace, Escape, Enter, Tab,
//!   Home, End, PageUp, PageDown, Insert, F1-F12.
//! - With Ctrl or Alt, keys are named by their unshifted key: "Ctrl+Shift+=".

#include <wx/wx.h>
#include <wx/listctrl.h>

#include <functional>
#include <map>
#include <string>
#include <vector>

struct Action {
    std::string id;           // e.g. "pitch-up"; the key in the shortcuts file
    wxString category;        // e.g. "Notes"
    wxString label;           // menu label, e.g. "Pitch &Up"
    wxString help;            // status bar help
    wxString defaults;        // default shortcuts, "; "-separated
    bool inMenu = true;
    std::function<void()> run;
    std::function<bool()> enabled; // null: always
    std::function<bool()> checked; // null: not a toggle; else shown checked/pressed when true
    uint32_t icon = 0;        // toolbar icon: a code point of MuseScore's icon font (0: none)
    int menuId = wxID_ANY;    // set when menus are built
};

namespace shortcuts {
//! The shortcut for a key press, from EVT_KEY_DOWN: named keys, and anything with
//! Ctrl or Alt. Empty for other keys (they arrive as EVT_CHAR) and lone modifiers.
wxString fromKeyDown(const wxKeyEvent& event);
//! The shortcut for a typed character, from EVT_CHAR (without Ctrl/Alt)
wxString fromChar(const wxKeyEvent& event);

//! Canonical form of a shortcut typed by hand ("ctrl+s" -> "Ctrl+S"); empty if invalid
wxString normalize(const wxString& shortcut);
std::vector<wxString> split(const wxString& list); // "A; Shift+B" -> normalized items
wxString join(const std::vector<wxString>& shortcuts);

//! Action label without the menu mnemonic: "Pitch &Up" -> "Pitch Up"
wxString plainLabel(const wxString& label);
}

//! Shortcuts per action id
class Keymap
{
public:
    void setDefaults(const std::vector<Action>& actions);
    //! Reads the user's file over the defaults; missing file: defaults. False on errors.
    bool load(const wxString& path, wxString& error);
    bool save(const wxString& path, const std::vector<Action>& actions, wxString& error) const;

    std::vector<wxString> shortcutsFor(const std::string& actionId) const;
    void setShortcuts(const std::string& actionId, const std::vector<wxString>& list);
    void resetToDefault(const std::string& actionId);
    void resetAll();

    //! The action a shortcut runs, or empty
    std::string actionFor(const wxString& shortcut) const;

private:
    std::map<std::string, std::vector<wxString> > m_shortcuts;
    std::map<std::string, std::vector<wxString> > m_defaults;
};

//! Edit > Keyboard Shortcuts: lists every action; change, add or remove shortcuts
class ShortcutsDialog : public wxDialog
{
public:
    ShortcutsDialog(wxWindow* parent, const std::vector<Action>& actions, const Keymap& keymap, const wxString& filePath);
    const Keymap& keymap() const { return m_keymap; }

private:
    void fillList();
    void updateRow(long row);
    long selectedRow() const;
    //! Asks for a key; returns false if cancelled
    bool capture(const Action& action, wxString& shortcut);
    //! Takes a shortcut away from other actions, after asking; false if the user declines
    bool resolveConflict(const Action& action, const wxString& shortcut);

    void OnChange(wxCommandEvent&);
    void OnAdd(wxCommandEvent&);
    void OnRemove(wxCommandEvent&);
    void OnReset(wxCommandEvent&);
    void OnResetAll(wxCommandEvent&);
    void OnActivate(wxListEvent&);
    void OnUpdateButtons(wxUpdateUIEvent&);

    const std::vector<Action>& m_actions;
    Keymap m_keymap;
    wxListCtrl* m_list = nullptr;

    DECLARE_EVENT_TABLE()
};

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

#include <vector>

#include "../noqtengine.h"

//! File > Score Properties: title, composer, lyricist...
class ScorePropertiesDialog : public wxDialog
{
public:
    ScorePropertiesDialog(wxWindow* parent, const std::vector<noqt::Property>& properties);
    std::vector<noqt::Property> properties() const;
    bool fillTitleFrame() const { return m_fill->GetValue(); }

private:
    std::vector<noqt::Property> m_properties;
    std::vector<wxTextCtrl*> m_texts;
    wxCheckBox* m_fill = NULL;
};

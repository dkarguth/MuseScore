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

#include "../noqtengine.h"

class wxSpinCtrl;

//! Split Measures At...: each selected measure into two, as MuseScore's dialog
class SplitMeasuresDialog : public wxDialog
{
public:
    SplitMeasuresDialog(wxWindow* parent, const noqt::SplitMeasuresOptions& options);
    noqt::SplitMeasuresOptions options() const;

private:
    wxSpinCtrl* m_amount = nullptr;
    wxChoice* m_unit = nullptr;
    wxChoice* m_from = nullptr;
    wxCheckBox* m_break = nullptr;
    wxCheckBox* m_exclude = nullptr;
};

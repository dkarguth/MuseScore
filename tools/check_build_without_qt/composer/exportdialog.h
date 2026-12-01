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

struct ExportSettings {
    enum Format { Pdf, Png, Svg };
    int format = Pdf;
    bool allPages = true;
    int firstPage = 1;
    int lastPage = 1;
    noqt::PictureOptions picture;
};

//! File > Export: the format, the pages, how pictures are drawn
class ExportDialog : public wxDialog
{
public:
    ExportDialog(wxWindow* parent, const ExportSettings& settings, int pageCount);
    ExportSettings settings() const;

private:
    void OnUpdate(wxUpdateUIEvent&);

    wxRadioBox* m_format = NULL;
    wxRadioButton* m_all = NULL;
    wxRadioButton* m_some = NULL;
    wxSpinCtrl* m_first = NULL;
    wxSpinCtrl* m_last = NULL;
    wxSpinCtrl* m_dpi = NULL;
    wxCheckBox* m_transparent = NULL;
    wxCheckBox* m_grayscale = NULL;
    wxCheckBox* m_trim = NULL;
    wxSpinCtrl* m_margin = NULL;

    DECLARE_EVENT_TABLE()
};

/*
 * SPDX-License-Identifier: GPL-3.0-only
 * MuseScore-Studio-CLA-applies
 *
 * MuseScore Studio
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

#include <QDialog>

#include "actions/iactionsdispatcher.h"
#include "context/iglobalcontext.h"
#include "modularity/ioc.h"

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QSpinBox;

namespace mu::notation {
//! "Convert to slides": builds a new score from the current page score, written out once per
//! verse and sized for projection, saves it next to the original and opens it.
class SlidesDialog : public QDialog, public muse::Contextable
{
    Q_OBJECT

    muse::ContextInject<context::IGlobalContext> context = { this };
    muse::ContextInject<muse::actions::IActionsDispatcher> dispatcher = { this };

public:
    SlidesDialog(QWidget* parent = nullptr);

private slots:
    void accept() override;
    void updateSizeControls();

private:
    QString suggestedPath() const;

    QSpinBox* m_verses = nullptr;
    QSpinBox* m_linesPerVerse = nullptr;
    QComboBox* m_size = nullptr;
    QDoubleSpinBox* m_width = nullptr;
    QDoubleSpinBox* m_height = nullptr;
    QCheckBox* m_removeBreaks = nullptr;
    QCheckBox* m_expandRepeats = nullptr;
    QCheckBox* m_removeFrames = nullptr;
    QCheckBox* m_newSlidePerVerse = nullptr;
    QCheckBox* m_chorusOnNewSlide = nullptr;
    QSpinBox* m_measuresPerSystem = nullptr;
    QCheckBox* m_slideSpacing = nullptr;
    QDoubleSpinBox* m_spatium = nullptr;
    QCheckBox* m_hidePageNumbers = nullptr;
    QDoubleSpinBox* m_lyricsSize = nullptr;
    QCheckBox* m_lyricsBold = nullptr;
    QCheckBox* m_justifyLyrics = nullptr;
    QCheckBox* m_onlyManualSystemBreaks = nullptr;
};
}

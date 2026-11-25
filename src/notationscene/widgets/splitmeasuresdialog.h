/*
 * SPDX-License-Identifier: GPL-3.0-only
 * MuseScore-Studio-CLA-applies
 *
 * MuseScore Studio
 * Music Composition & Notation
 *
 * Copyright (C) 2025 MuseScore Limited and others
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

#include "context/iglobalcontext.h"
#include "modularity/ioc.h"

class QCheckBox;
class QComboBox;
class QSpinBox;

namespace mu::notation {
//! Splits each selected measure at a given position, measured from either the
//! start or the end of the measure (e.g. "1 quarter from the end" to move a
//! pickup beat onto the next system, as is common in hymnals).
class SplitMeasuresDialog : public QDialog, public muse::Contextable
{
    Q_OBJECT

    muse::ContextInject<context::IGlobalContext> context = { this };

public:
    SplitMeasuresDialog(QWidget* parent = nullptr);

private slots:
    void accept() override;

private:
    QSpinBox* m_amount = nullptr;
    QComboBox* m_unit = nullptr;
    QComboBox* m_from = nullptr;
    QCheckBox* m_lineBreak = nullptr;
    QCheckBox* m_excludeFromCount = nullptr;
};
}

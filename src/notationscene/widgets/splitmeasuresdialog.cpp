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

#include "splitmeasuresdialog.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QSpinBox>
#include <QVBoxLayout>

#include "translation.h"

#include "engraving/dom/measure.h"

using namespace mu::notation;

namespace {
// Remembered for the rest of the session so repeated use (one line of a hymn
// at a time) doesn't require re-entering the values.
struct LastUsed {
    int amount = 1;
    int denominator = 0; // 0 = use the time signature's beat unit
    bool fromEnd = true;
    bool lineBreak = true;
    bool excludeFromCount = true;
};
LastUsed s_lastUsed;
}

SplitMeasuresDialog::SplitMeasuresDialog(QWidget* parent)
    : QDialog(parent), muse::Contextable(muse::iocCtxForQWidget(this))
{
    setObjectName("SplitMeasuresDialog");
    setWindowTitle(muse::qtrc("notation/splitmeasures", "Split measures"));
    setWindowFlags(windowFlags() & ~Qt::WindowContextHelpButtonHint);

    auto* mainLayout = new QVBoxLayout(this);

    auto* intro = new QLabel(muse::qtrc("notation/splitmeasures",
                                        "Split each selected measure into two. Existing notes and lyrics are kept; "
                                        "notes that cross the split point are tied."), this);
    intro->setWordWrap(true);
    mainLayout->addWidget(intro);

    auto* form = new QFormLayout();
    auto* positionRow = new QHBoxLayout();

    m_amount = new QSpinBox(this);
    m_amount->setRange(1, 64);
    m_amount->setValue(s_lastUsed.amount);
    m_amount->setAccessibleName(muse::qtrc("notation/splitmeasures", "Amount"));
    positionRow->addWidget(m_amount);

    m_unit = new QComboBox(this);
    m_unit->addItem(muse::qtrc("notation/splitmeasures", "whole note(s)"), 1);
    m_unit->addItem(muse::qtrc("notation/splitmeasures", "half note(s)"), 2);
    m_unit->addItem(muse::qtrc("notation/splitmeasures", "quarter note(s)"), 4);
    m_unit->addItem(muse::qtrc("notation/splitmeasures", "eighth note(s)"), 8);
    m_unit->addItem(muse::qtrc("notation/splitmeasures", "16th note(s)"), 16);
    m_unit->addItem(muse::qtrc("notation/splitmeasures", "32nd note(s)"), 32);
    m_unit->setAccessibleName(muse::qtrc("notation/splitmeasures", "Duration"));
    positionRow->addWidget(m_unit);

    m_from = new QComboBox(this);
    m_from->addItem(muse::qtrc("notation/splitmeasures", "from the end of the measure"), true);
    m_from->addItem(muse::qtrc("notation/splitmeasures", "from the start of the measure"), false);
    m_from->setCurrentIndex(s_lastUsed.fromEnd ? 0 : 1);
    m_from->setAccessibleName(muse::qtrc("notation/splitmeasures", "Measured from"));
    positionRow->addWidget(m_from);
    positionRow->addStretch();

    form->addRow(muse::qtrc("notation/splitmeasures", "Split at:"), positionRow);
    mainLayout->addLayout(form);

    m_lineBreak = new QCheckBox(muse::qtrc("notation/splitmeasures",
                                           "Put a system break between the two parts (moves an existing system break)"), this);
    m_lineBreak->setChecked(s_lastUsed.lineBreak);
    mainLayout->addWidget(m_lineBreak);

    m_excludeFromCount = new QCheckBox(muse::qtrc("notation/splitmeasures", "Exclude second part from measure count"), this);
    m_excludeFromCount->setChecked(s_lastUsed.excludeFromCount);
    mainLayout->addWidget(m_excludeFromCount);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    connect(buttons, &QDialogButtonBox::accepted, this, &SplitMeasuresDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &SplitMeasuresDialog::reject);
    mainLayout->addWidget(buttons);

    // Default the unit to the beat unit of the selected measure's time signature
    int denominator = s_lastUsed.denominator;
    if (denominator == 0) {
        denominator = 4;
        if (INotationPtr notation = context()->currentNotation()) {
            if (const mu::engraving::Measure* m = notation->interaction()->selectedMeasure()) {
                denominator = m->timesig().denominator();
            }
        }
    }
    const int unitIndex = m_unit->findData(denominator);
    m_unit->setCurrentIndex(unitIndex >= 0 ? unitIndex : 2);
}

void SplitMeasuresDialog::accept()
{
    INotationPtr notation = context()->currentNotation();
    if (!notation) {
        QDialog::accept();
        return;
    }

    s_lastUsed.amount = m_amount->value();
    s_lastUsed.denominator = m_unit->currentData().toInt();
    s_lastUsed.fromEnd = m_from->currentData().toBool();
    s_lastUsed.lineBreak = m_lineBreak->isChecked();
    s_lastUsed.excludeFromCount = m_excludeFromCount->isChecked();

    const Fraction offset(s_lastUsed.amount, s_lastUsed.denominator);

    QDialog::accept();

    notation->interaction()->splitSelectedMeasuresAt(offset, s_lastUsed.fromEnd, s_lastUsed.lineBreak, s_lastUsed.excludeFromCount);
}

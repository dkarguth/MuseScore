/*
 * SPDX-License-Identifier: GPL-3.0-only
 * MuseScore-Studio-CLA-applies
 *
 * MuseScore Studio
 * Music Composition & Notation
 *
 * Copyright (C) 2021 MuseScore Limited and others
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

#include "ui_measureproperties.h"
#include "engraving/dom/sig.h"
#include "modularity/ioc.h"
#include "context/iglobalcontext.h"
#include "notation/inotation.h"

namespace mu::engraving {
class Measure;
}

namespace mu::notation {
class MeasurePropertiesDialog : public QDialog, private Ui::MeasurePropertiesBase, public muse::Contextable
{
    Q_OBJECT

    muse::ContextInject<mu::context::IGlobalContext> context = { this };

public:
    MeasurePropertiesDialog(QWidget* parent = nullptr);

private slots:
    void bboxClicked(QAbstractButton* button);
    void gotoNextMeasure();
    void gotoPreviousMeasure();

private:
    bool eventFilter(QObject* obj, QEvent* event) override;

    void initMeasure();

    //! Values shown in the dialog. In multi-measure mode, only the values the user
    //! changed (compared to what was initially shown) are applied to each measure.
    struct DialogValues {
        mu::engraving::Fraction len;
        bool irregular = false;
        bool breakMMRest = false;
        int repeatCount = 0;
        double stretch = 1.0;
        int numberMode = 0;
        int numberOffset = 0;
        std::vector<bool> visible;
        std::vector<bool> stemless;
    };
    DialogValues currentValues();
    void applyToMeasure(mu::engraving::Measure* measure, const DialogValues& values, const DialogValues* initialValues);
    bool isMultiMeasure() const { return m_rangeMeasures.size() > 1; }

    void apply();
    mu::engraving::Fraction len() const;
    bool isIrregular() const;
    int repeatCount() const;
    bool visible(int staffIdx);
    bool stemless(int staffIdx);
    void setMeasure(mu::engraving::Measure* measure);

    void showEvent(QShowEvent*) override;
    void hideEvent(QHideEvent*) override;

    mu::engraving::Measure* m_measure = nullptr;
    int m_measureIndex = -1;

    std::vector<mu::engraving::Measure*> m_rangeMeasures;
    mu::engraving::staff_idx_t m_rangeStaffStart = 0;
    mu::engraving::staff_idx_t m_rangeStaffEnd = 0;
    DialogValues m_initialValues;
    bool m_lenEdited = false;

    std::shared_ptr<INotation> m_notation;
};
}

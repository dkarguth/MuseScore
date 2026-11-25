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

#include "measureproperties.h"

#include <QKeyEvent>

#include "translation.h"

#include "engraving/dom/masterscore.h"
#include "engraving/dom/measure.h"
#include "engraving/dom/measurerepeat.h"
#include "engraving/dom/range.h"
#include "engraving/dom/sig.h"
#include "engraving/editing/editstaff.h"

#include "notation/inotationelements.h"

#include "ui/view/widgetnavigationfix.h"
#include "ui/view/widgetstatestore.h"
#include "ui/view/widgetutils.h"

using namespace mu::notation;
using namespace muse::ui;

static const int ITEM_ACCESSIBLE_TITLE_ROLE = Qt::UserRole + 1;

MeasurePropertiesDialog::MeasurePropertiesDialog(QWidget* parent)
    : QDialog(parent), muse::Contextable(muse::iocCtxForQWidget(this))
{
    setObjectName("MeasureProperties");
    setupUi(this);
    setWindowFlags(this->windowFlags() & ~Qt::WindowContextHelpButtonHint);

    m_notation = context()->currentNotation();
    initMeasure();

    staves->verticalHeader()->hide();

    nextButton->setText(iconCodeToChar(IconCode::Code::ARROW_RIGHT));
    previousButton->setText(iconCodeToChar(IconCode::Code::ARROW_LEFT));

    connect(buttonBox, &QDialogButtonBox::clicked, this, &MeasurePropertiesDialog::bboxClicked);
    connect(nextButton, &QToolButton::clicked, this, &MeasurePropertiesDialog::gotoNextMeasure);
    connect(previousButton, &QToolButton::clicked, this, &MeasurePropertiesDialog::gotoPreviousMeasure);
    connect(actualZ, &QSpinBox::valueChanged, this, [this]() { m_lenEdited = true; });
    connect(actualN, &QComboBox::activated, this, [this]() { m_lenEdited = true; });

    if (qApp->layoutDirection() == Qt::LayoutDirection::RightToLeft) {
        horizontalLayout_2->removeWidget(nextButton);
        horizontalLayout_2->insertWidget(0, nextButton);
    }

    WidgetUtils::setWidgetIcon(previousButton, IconCode::Code::ARROW_LEFT);
    WidgetUtils::setWidgetIcon(nextButton, IconCode::Code::ARROW_RIGHT);

    //! NOTE: It is necessary for the correct start of navigation in the dialog
    setFocus();

    qApp->installEventFilter(this);
}

void MeasurePropertiesDialog::initMeasure()
{
    if (!m_notation) {
        return;
    }

    mu::engraving::Measure* measure = m_notation->interaction()->selectedMeasure();

    IF_ASSERT_FAILED(measure) {
        return;
    }

    // A range spanning several measures: edit all of them at once
    INotationSelectionPtr selection = m_notation->interaction()->selection();
    if (selection->isRange()) {
        INotationSelectionRange::MeasureRange range = selection->range()->measureRange();
        if (range.startMeasure && range.endMeasure && range.startMeasure != range.endMeasure) {
            mu::engraving::Score* score = range.startMeasure->score();
            const mu::engraving::Fraction endTick = range.endMeasure->endTick();
            for (mu::engraving::Measure* m = score->tick2measure(range.startMeasure->tick()); m && m->tick() < endTick;
                 m = m->nextMeasure()) {
                m_rangeMeasures.push_back(m);
            }
            m_rangeStaffStart = selection->range()->startStaffIndex();
            m_rangeStaffEnd = selection->range()->endStaffIndex();
        }
    }

    if (isMultiMeasure()) {
        measure = m_rangeMeasures.front();
    }

    setMeasure(measure);
}

//---------------------------------------------------------
//   getNextMeasure
//    skip multi measure rests
//---------------------------------------------------------

mu::engraving::Measure* getNextMeasure(mu::engraving::Measure* m)
{
    mu::engraving::Measure* mm = m->nextMeasureMM();
    while (mm && mm->isMMRest()) {
        mm = mm->nextMeasureMM();
    }
    return mm;
}

//---------------------------------------------------------
//   getPrevMeasure
//    skip multi measure rests
//---------------------------------------------------------

mu::engraving::Measure* getPrevMeasure(mu::engraving::Measure* m)
{
    mu::engraving::Measure* mm = m->prevMeasureMM();
    while (mm && mm->isMMRest()) {
        mm = mm->prevMeasureMM();
    }
    return mm;
}

//---------------------------------------------------------
//   gotoNextMeasure
//---------------------------------------------------------

void MeasurePropertiesDialog::gotoNextMeasure()
{
    apply();
    if (getNextMeasure(m_measure)) {
        setMeasure(getNextMeasure(m_measure));
    }
    nextButton->setEnabled(getNextMeasure(m_measure));
    previousButton->setEnabled(getPrevMeasure(m_measure));
    m_notation->notationChanged().notify();
}

//---------------------------------------------------------
//   gotoPreviousMeasure
//---------------------------------------------------------

void MeasurePropertiesDialog::gotoPreviousMeasure()
{
    apply();
    if (getPrevMeasure(m_measure)) {
        setMeasure(getPrevMeasure(m_measure));
    }
    nextButton->setEnabled(getNextMeasure(m_measure));
    previousButton->setEnabled(getPrevMeasure(m_measure));
    m_notation->notationChanged().notify();
}

bool MeasurePropertiesDialog::eventFilter(QObject* obj, QEvent* event)
{
    if (event->type() == QEvent::KeyPress) {
        QKeyEvent* keyEvent = dynamic_cast<QKeyEvent*>(event);
        if (keyEvent
            && WidgetNavigationFix::fixNavigationForTableWidget(
                WidgetNavigationFix::NavigationChain { staves, actualZ, buttonBox },
                keyEvent->key())) {
            return true;
        }
    }

    return QDialog::eventFilter(obj, event);
}

//---------------------------------------------------------
//   setMeasure
//---------------------------------------------------------

void MeasurePropertiesDialog::setMeasure(mu::engraving::Measure* measure)
{
    m_measure = measure;

    if (isMultiMeasure()) {
        // Values shown are those of the first measure; navigation doesn't apply
        nextButton->setVisible(false);
        previousButton->setVisible(false);
        setWindowTitle(muse::qtrc("notation/measureproperties", "Properties for measures %1–%2")
                       .arg(m_rangeMeasures.front()->no() + 1)
                       .arg(m_rangeMeasures.back()->no() + 1));
    } else {
        nextButton->setEnabled(m_measure->nextMeasure() != 0);
        previousButton->setEnabled(m_measure->prevMeasure() != 0);

        setWindowTitle(muse::qtrc("notation/measureproperties", "Properties for measure %1").arg(m_measure->no() + 1));
        m_notation->interaction()->clearSelection();
        m_notation->interaction()->select({ m_measure }, mu::engraving::SelectType::ADD, 0);
    }

    actualZ->setValue(m_measure->ticks().numerator());
    int index = actualN->findText(QString::number(m_measure->ticks().denominator()));
    if (index == -1) {
        index = 2;
    }
    actualN->setCurrentIndex(index);
    nominalZ->setNum(m_measure->timesig().numerator());
    nominalN->setNum(m_measure->timesig().denominator());

    irregular->setChecked(m_measure->irregular());
    breakMultiMeasureRest->setChecked(m_measure->breakMultiMeasureRest());
    int n  = m_measure->repeatCount();
    count->setValue(n);
    bool enableCount = m_measure->repeatEnd();
    count->setEnabled(enableCount);
    count->setVisible(enableCount);
    labelCount->setVisible(enableCount);
    layoutStretch->setValue(m_measure->userStretch());
    measureNumberMode->setCurrentIndex(int(m_measure->measureNumberMode()));
    measureNumberOffset->setValue(m_measure->noOffset());

    mu::engraving::Score* score = m_measure->score();
    size_t rows = score->nstaves();
    staves->setRowCount(static_cast<int>(rows));
    staves->setColumnCount(3);

    auto itemAccessibleText = [](const QTableWidgetItem* item){
        return item->data(ITEM_ACCESSIBLE_TITLE_ROLE).toString() + ": "
               + (item->checkState() == Qt::Checked ? muse::qtrc("ui", "checked", "checkstate") : muse::qtrc("ui", "unchecked",
                                                                                                             "checkstate"));
    };

    for (size_t staffIdx = 0; staffIdx < rows; ++staffIdx) {
        QTableWidgetItem* item = new QTableWidgetItem(QString("%1").arg(staffIdx + 1));
        staves->setItem(static_cast<int>(staffIdx), 0, item);

        item = new QTableWidgetItem();
        item->setFlags(item->flags() | Qt::ItemIsUserCheckable | Qt::ItemIsEnabled);
        item->setCheckState(m_measure->visible(staffIdx) ? Qt::Checked : Qt::Unchecked);
        if (rows == 1) {                  // cannot be invisible if only one row
            item->setFlags(item->flags() & ~Qt::ItemIsEnabled);
        }
        item->setData(ITEM_ACCESSIBLE_TITLE_ROLE, muse::qtrc("notation/measureproperties", "Visible"));
        item->setData(Qt::AccessibleTextRole, itemAccessibleText(item));
        staves->setItem(static_cast<int>(staffIdx), 1, item);

        item = new QTableWidgetItem();
        item->setFlags(item->flags() | Qt::ItemIsUserCheckable | Qt::ItemIsEnabled);
        item->setCheckState(m_measure->stemless(staffIdx) ? Qt::Checked : Qt::Unchecked);
        item->setData(ITEM_ACCESSIBLE_TITLE_ROLE, muse::qtrc("notation/measureproperties", "Stemless"));
        item->setData(Qt::AccessibleTextRole, itemAccessibleText(item));
        staves->setItem(static_cast<int>(staffIdx), 2, item);
    }

    connect(staves, &QTableWidget::itemChanged, this, [&itemAccessibleText](QTableWidgetItem* item){
        item->setData(Qt::AccessibleTextRole, itemAccessibleText(item));
    });

    m_initialValues = currentValues();
    m_lenEdited = false;
}

//---------------------------------------------------------
//   bboxClicked
//---------------------------------------------------------

void MeasurePropertiesDialog::bboxClicked(QAbstractButton* button)
{
    switch (buttonBox->buttonRole(button)) {
    case QDialogButtonBox::ApplyRole:
    case QDialogButtonBox::AcceptRole:
        apply();
        break;
    default:
        break;
    }
}

//---------------------------------------------------------
//   visible
//---------------------------------------------------------

bool MeasurePropertiesDialog::visible(int staffIdx)
{
    QTableWidgetItem* item = staves->item(staffIdx, 1);
    return item->checkState() == Qt::Checked;
}

//---------------------------------------------------------
//   stemless
//---------------------------------------------------------

bool MeasurePropertiesDialog::stemless(int staffIdx)
{
    QTableWidgetItem* item = staves->item(staffIdx, 2);
    return item->checkState() == Qt::Checked;
}

//---------------------------------------------------------
//   sig
//---------------------------------------------------------

mu::engraving::Fraction MeasurePropertiesDialog::len() const
{
    return mu::engraving::Fraction(actualZ->value(), 1 << actualN->currentIndex());
}

//---------------------------------------------------------
//   isIrregular
//---------------------------------------------------------

bool MeasurePropertiesDialog::isIrregular() const
{
    return irregular->isChecked();
}

//---------------------------------------------------------
//   repeatCount
//---------------------------------------------------------

int MeasurePropertiesDialog::repeatCount() const
{
    return count->value();
}

//---------------------------------------------------------
//   currentValues
//---------------------------------------------------------

MeasurePropertiesDialog::DialogValues MeasurePropertiesDialog::currentValues()
{
    DialogValues v;
    v.len = len();
    v.irregular = isIrregular();
    v.breakMMRest = breakMultiMeasureRest->isChecked();
    v.repeatCount = repeatCount();
    v.stretch = layoutStretch->value();
    v.numberMode = measureNumberMode->currentIndex();
    v.numberOffset = measureNumberOffset->value();
    for (int staffIdx = 0; staffIdx < staves->rowCount(); ++staffIdx) {
        v.visible.push_back(visible(staffIdx));
        v.stemless.push_back(stemless(staffIdx));
    }
    return v;
}

//---------------------------------------------------------
//   applyToMeasure
//    if initialValues is given, only values that differ from
//    it (i.e. that the user changed) are applied
//---------------------------------------------------------

void MeasurePropertiesDialog::applyToMeasure(mu::engraving::Measure* measure, const DialogValues& values,
                                             const DialogValues* initialValues)
{
    mu::engraving::Score* score = measure->score();

    auto changed = [initialValues](const auto& current, const auto& initial) {
        return !initialValues || current != initial;
    };

    bool propertiesChanged = false;
    for (size_t staffIdx = 0; staffIdx < score->nstaves() && staffIdx < values.visible.size(); ++staffIdx) {
        const bool v = changed(values.visible[staffIdx], initialValues ? initialValues->visible[staffIdx] : false)
                       ? values.visible[staffIdx] : measure->visible(staffIdx);
        const bool s = changed(values.stemless[staffIdx], initialValues ? initialValues->stemless[staffIdx] : false)
                       ? values.stemless[staffIdx] : measure->stemless(staffIdx);
        if (measure->visible(staffIdx) != v || measure->stemless(staffIdx) != s) {
            score->undo(new mu::engraving::ChangeMStaffProperties(measure, static_cast<int>(staffIdx), v, s));
            propertiesChanged = true;
        }
    }

    if (changed(values.repeatCount, initialValues ? initialValues->repeatCount : 0)) {
        measure->undoChangeProperty(mu::engraving::Pid::REPEAT_COUNT, values.repeatCount);
    }
    if (changed(values.breakMMRest, initialValues ? initialValues->breakMMRest : false)) {
        measure->undoChangeProperty(mu::engraving::Pid::BREAK_MMR, values.breakMMRest);
    }
    if (changed(values.stretch, initialValues ? initialValues->stretch : 0.0)) {
        measure->undoChangeProperty(mu::engraving::Pid::USER_STRETCH, values.stretch);
    }
    if (changed(values.numberMode, initialValues ? initialValues->numberMode : 0)) {
        measure->undoChangeProperty(mu::engraving::Pid::MEASURE_NUMBER_MODE, values.numberMode);
    }
    if (changed(values.numberOffset, initialValues ? initialValues->numberOffset : 0)) {
        measure->undoChangeProperty(mu::engraving::Pid::NO_OFFSET, values.numberOffset);
    }
    if (changed(values.irregular, initialValues ? initialValues->irregular : false)) {
        measure->undoChangeProperty(mu::engraving::Pid::IRREGULAR, values.irregular);
    }

    const bool lenChanged = m_lenEdited || changed(values.len, initialValues ? initialValues->len : mu::engraving::Fraction());
    if (lenChanged && measure->ticks() != values.len) {
        mu::engraving::ScoreRange range;
        range.read(measure->first(), measure->last());
        measure->adjustToLen(values.len);
    }

    if (propertiesChanged) {
        measure->triggerLayout();
    }
}

//---------------------------------------------------------
//   apply
//---------------------------------------------------------

void MeasurePropertiesDialog::apply()
{
    if (!m_notation || !m_measure) {
        return;
    }

    const DialogValues values = currentValues();

    m_notation->undoStack()->prepareChanges(muse::TranslatableString("undoableAction", "Edit measure properties"));
    if (isMultiMeasure()) {
        for (mu::engraving::Measure* m : m_rangeMeasures) {
            applyToMeasure(m, values, &m_initialValues);
        }
    } else {
        applyToMeasure(m_measure, values, nullptr);
    }
    m_notation->undoStack()->commitChanges();

    if (isMultiMeasure()) {
        // restore the range selection (resizing measures may have invalidated it)
        m_notation->interaction()->clearSelection();
        m_notation->interaction()->select({ m_rangeMeasures.front() }, mu::engraving::SelectType::RANGE, m_rangeStaffStart);
        m_notation->interaction()->select({ m_rangeMeasures.back() }, mu::engraving::SelectType::RANGE,
                                          m_rangeStaffEnd > 0 ? m_rangeStaffEnd - 1 : 0);
        // a further "Apply" only applies what changes after this point
        m_initialValues = values;
        m_lenEdited = false;
    } else {
        m_notation->interaction()->select({ m_measure }, mu::engraving::SelectType::SINGLE, 0);
    }
    m_notation->notationChanged().notify();
}

void MeasurePropertiesDialog::showEvent(QShowEvent* event)
{
    WidgetStateStore::restoreGeometry(this);
    QDialog::showEvent(event);
}

void MeasurePropertiesDialog::hideEvent(QHideEvent* event)
{
    WidgetStateStore::saveGeometry(this);
    QDialog::hideEvent(event);
}

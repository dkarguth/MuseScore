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
#include "classiccolorsdialog.h"

#include <QCheckBox>
#include <QColorDialog>
#include <QDialogButtonBox>
#include <QFrame>
#include <QGridLayout>
#include <QLabel>
#include <QMetaEnum>
#include <QPainter>
#include <QPixmap>
#include <QPushButton>
#include <QVBoxLayout>

#include "translation.h"

using namespace mu::appshell;
using namespace muse;

static QIcon swatchIcon(const QColor& color, const QSize& size)
{
    QPixmap pm(size);
    pm.fill(color);

    QPainter p(&pm);
    p.setPen(Qt::black);
    p.drawRect(QRect(QPoint(), size).adjusted(0, 0, -1, -1));

    return QIcon(pm);
}

ClassicColorsDialog::ClassicColorsDialog(const modularity::ContextPtr& ctx, QWidget* parent)
    : QDialog(parent), muse::Contextable(ctx)
{
    setWindowTitle(qtrc("appshell", "Customize Colors"));

    m_systemPalette = uiConfiguration()->systemPalette();
    m_initialOverrides = uiConfiguration()->classicPaletteOverrides();

    const std::pair<QPalette::ColorRole, QString> roles[] = {
        { QPalette::Window, qtrc("appshell", "Window background") },
        { QPalette::WindowText, qtrc("appshell", "Window text") },
        { QPalette::Button, qtrc("appshell", "Button face") },
        { QPalette::ButtonText, qtrc("appshell", "Button text") },
        { QPalette::Base, qtrc("appshell", "Input field background") },
        { QPalette::Text, qtrc("appshell", "Input field text") },
        { QPalette::Highlight, qtrc("appshell", "Selection") },
        { QPalette::HighlightedText, qtrc("appshell", "Selected text") },
        { QPalette::Light, qtrc("appshell", "3D highlight") },
        { QPalette::Dark, qtrc("appshell", "3D shadow") },
        { QPalette::ToolTipBase, qtrc("appshell", "Tooltip background") },
        { QPalette::ToolTipText, qtrc("appshell", "Tooltip text") },
        { QPalette::Link, qtrc("appshell", "Link") },
    };

    auto* grid = new QGridLayout();
    grid->setColumnStretch(0, 1);

    const QMetaEnum roleEnum = QMetaEnum::fromType<QPalette::ColorRole>();

    m_rows.reserve(std::size(roles));
    for (const auto& [role, title] : roles) {
        Row row;
        row.role = role;
        row.key = QString::fromLatin1(roleEnum.valueToKey(role));

        const QVariant overridden = m_initialOverrides.value(row.key);
        row.customColor = overridden.isValid() ? QColor(overridden.toString()) : m_systemPalette.color(role);

        row.swatch = new QPushButton(this);
        row.swatch->setIconSize(QSize(48, 14));
        row.swatch->setToolTip(qtrc("appshell", "Choose color…"));

        row.useDefault = new QCheckBox(qtrc("appshell", "Default"), this);
        row.useDefault->setChecked(!overridden.isValid());

        auto* label = new QLabel(title, this);
        label->setBuddy(row.swatch);

        const int r = grid->rowCount();
        grid->addWidget(label, r, 0);
        grid->addWidget(row.swatch, r, 1);
        grid->addWidget(row.useDefault, r, 2);

        m_rows.push_back(row);
    }

    // Score background
    m_initialScoreBg = notationConfiguration()->backgroundColor();
    m_initialScoreBgUseColor = notationConfiguration()->backgroundUseColor();
    m_scoreBgColor = m_initialScoreBg;

    m_scoreBgSwatch = new QPushButton(this);
    m_scoreBgSwatch->setIconSize(QSize(48, 14));
    m_scoreBgSwatch->setToolTip(qtrc("appshell", "Choose color…"));

    m_scoreBgDefault = new QCheckBox(qtrc("appshell", "Default"), this);
    m_scoreBgDefault->setChecked(m_initialScoreBgUseColor && m_initialScoreBg == notationConfiguration()->defaultBackgroundColor());

    auto* scoreBgLabel = new QLabel(qtrc("appshell", "Score background (behind the pages)"), this);
    scoreBgLabel->setBuddy(m_scoreBgSwatch);

    {
        const int r = grid->rowCount();
        auto* line = new QFrame(this);
        line->setFrameShape(QFrame::HLine);
        line->setFrameShadow(QFrame::Sunken);
        grid->addWidget(line, r, 0, 1, 3);
        grid->addWidget(scoreBgLabel, r + 1, 0);
        grid->addWidget(m_scoreBgSwatch, r + 1, 1);
        grid->addWidget(m_scoreBgDefault, r + 1, 2);
    }

    connect(m_scoreBgSwatch, &QPushButton::clicked, this, [this]() {
        const QColor color = QColorDialog::getColor(m_scoreBgColor, this);
        if (color.isValid()) {
            m_scoreBgColor = color;
            m_scoreBgTouched = true;
            m_scoreBgDefault->setChecked(false);
            updateScoreBackground();
        }
    });
    connect(m_scoreBgDefault, &QCheckBox::toggled, this, [this]() {
        m_scoreBgTouched = true;
        updateScoreBackground();
    });
    updateScoreBackground();

    for (int i = 0; i < m_rows.size(); ++i) {
        connect(m_rows[i].swatch, &QPushButton::clicked, this, [this, i]() { chooseColor(m_rows[i]); });
        connect(m_rows[i].useDefault, &QCheckBox::toggled, this, [this, i]() { updateRow(m_rows[i]); });
        updateRow(m_rows[i]);
    }

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel | QDialogButtonBox::Apply
                                         | QDialogButtonBox::RestoreDefaults, this);
    buttons->button(QDialogButtonBox::RestoreDefaults)->setText(qtrc("appshell", "&Reset all"));

    connect(buttons, &QDialogButtonBox::accepted, this, [this]() {
        apply();
        accept();
    });
    connect(buttons, &QDialogButtonBox::rejected, this, [this]() {
        //! Undo what was applied with the Apply button
        if (uiConfiguration()->classicPaletteOverrides() != m_initialOverrides) {
            uiConfiguration()->setClassicPaletteOverrides(m_initialOverrides);
        }
        applyScoreBackground(m_initialScoreBg, m_initialScoreBgUseColor);
        reject();
    });
    connect(buttons->button(QDialogButtonBox::Apply), &QPushButton::clicked, this, &ClassicColorsDialog::apply);
    connect(buttons->button(QDialogButtonBox::RestoreDefaults), &QPushButton::clicked, this, &ClassicColorsDialog::resetAll);

    auto* intro = new QLabel(qtrc("appshell", "Colors marked \"Default\" follow the system theme."), this);
    intro->setWordWrap(true);

    auto* layout = new QVBoxLayout(this);
    layout->addWidget(intro);
    layout->addLayout(grid);
    layout->addStretch();
    layout->addWidget(buttons);
}

void ClassicColorsDialog::updateRow(Row& row)
{
    const bool isDefault = row.useDefault->isChecked();
    const QColor color = isDefault ? m_systemPalette.color(row.role) : row.customColor;

    row.swatch->setIcon(swatchIcon(color, row.swatch->iconSize()));
    row.swatch->setAccessibleName(color.name());
}

void ClassicColorsDialog::chooseColor(Row& row)
{
    const QColor initial = row.useDefault->isChecked() ? m_systemPalette.color(row.role) : row.customColor;
    const QColor color = QColorDialog::getColor(initial, this);
    if (!color.isValid()) {
        return;
    }

    row.customColor = color;
    row.useDefault->setChecked(false);
    updateRow(row);
}

QVariantMap ClassicColorsDialog::currentOverrides() const
{
    QVariantMap overrides;
    for (const Row& row : m_rows) {
        if (!row.useDefault->isChecked()) {
            overrides[row.key] = row.customColor.name();
        }
    }
    return overrides;
}

void ClassicColorsDialog::apply()
{
    uiConfiguration()->setClassicPaletteOverrides(currentOverrides());

    //! NOTE Applied after the palette: the default background depends on whether the palette is light or dark
    //! Only touch the background when it was changed here, so that a wallpaper set in Preferences is kept
    if (m_scoreBgTouched) {
        const QColor color = m_scoreBgDefault->isChecked() ? notationConfiguration()->defaultBackgroundColor() : m_scoreBgColor;
        applyScoreBackground(color, true);
    }
    updateScoreBackground();
}

void ClassicColorsDialog::updateScoreBackground()
{
    const QColor color = m_scoreBgDefault->isChecked() ? notationConfiguration()->defaultBackgroundColor() : m_scoreBgColor;
    m_scoreBgSwatch->setIcon(swatchIcon(color, m_scoreBgSwatch->iconSize()));
    m_scoreBgSwatch->setAccessibleName(color.name());
}

void ClassicColorsDialog::applyScoreBackground(const QColor& color, bool useColor)
{
    if (notationConfiguration()->backgroundColor() != color) {
        notationConfiguration()->setBackgroundColor(color);
    }
    if (notationConfiguration()->backgroundUseColor() != useColor) {
        notationConfiguration()->setBackgroundUseColor(useColor);
    }
}

void ClassicColorsDialog::resetAll()
{
    m_scoreBgDefault->setChecked(true);
    updateScoreBackground();

    for (Row& row : m_rows) {
        row.useDefault->setChecked(true);
        row.customColor = m_systemPalette.color(row.role);
        updateRow(row);
    }
}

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

#include <QDialog>
#include <QPalette>
#include <QVariantMap>
#include <QVector>

#include "modularity/ioc.h"
#include "ui/iuiconfiguration.h"
#include "notation/inotationconfiguration.h"

class QCheckBox;
class QPushButton;

namespace mu::appshell {
//! Tools > Customize colors… in the classic (Qt Widgets) shell.
//! Each color of the UI either follows the system palette ("Default")
//! or is overridden by the user. Overrides are stored by IUiConfiguration.
class ClassicColorsDialog : public QDialog, public muse::Contextable
{
    Q_OBJECT

    muse::GlobalInject<muse::ui::IUiConfiguration> uiConfiguration;
    muse::GlobalInject<mu::notation::INotationConfiguration> notationConfiguration;

public:
    ClassicColorsDialog(const muse::modularity::ContextPtr& ctx, QWidget* parent = nullptr);

private:
    struct Row {
        QPalette::ColorRole role;
        QString key;
        QPushButton* swatch = nullptr;
        QCheckBox* useDefault = nullptr;
        QColor customColor;
    };

    void updateRow(Row& row);
    void chooseColor(Row& row);
    QVariantMap currentOverrides() const;
    void apply();
    void resetAll();

    void updateScoreBackground();
    void applyScoreBackground(const QColor& color, bool useColor);

    QVector<Row> m_rows;
    QVariantMap m_initialOverrides;
    QPalette m_systemPalette;

    //! The background behind the score pages (a notation setting, see INotationConfiguration)
    QPushButton* m_scoreBgSwatch = nullptr;
    QCheckBox* m_scoreBgDefault = nullptr;
    QColor m_scoreBgColor;
    QColor m_initialScoreBg;
    bool m_initialScoreBgUseColor = true;
    bool m_scoreBgTouched = false;
};
}

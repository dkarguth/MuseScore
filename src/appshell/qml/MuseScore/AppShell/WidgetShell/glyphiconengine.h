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

#include <QIconEngine>
#include <QIcon>
#include <QString>

namespace mu::appshell {
//! Renders one glyph of MuseScore's icon font as a QIcon.
//! The glyph is painted with the current application palette's button text color,
//! so the icons follow the system (Qt style / qt6ct / Windows) theme.
class GlyphIconEngine : public QIconEngine
{
public:
    GlyphIconEngine(const QString& fontFamily, char16_t glyph);

    void paint(QPainter* painter, const QRect& rect, QIcon::Mode mode, QIcon::State state) override;
    QPixmap pixmap(const QSize& size, QIcon::Mode mode, QIcon::State state) override;
    QPixmap scaledPixmap(const QSize& size, QIcon::Mode mode, QIcon::State state, qreal scale) override;
    QIconEngine* clone() const override;
    QString key() const override;

    static QIcon icon(const QString& fontFamily, char16_t glyph);

private:
    QString m_fontFamily;
    char16_t m_glyph = 0;
};
}

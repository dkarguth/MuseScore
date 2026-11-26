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
#include "glyphiconengine.h"

#include <algorithm>

#include <QApplication>
#include <QFont>
#include <QPainter>
#include <QPalette>
#include <QPixmap>

using namespace mu::appshell;

GlyphIconEngine::GlyphIconEngine(const QString& fontFamily, char16_t glyph)
    : m_fontFamily(fontFamily), m_glyph(glyph)
{
}

void GlyphIconEngine::paint(QPainter* painter, const QRect& rect, QIcon::Mode mode, QIcon::State)
{
    const QPalette pal = QApplication::palette();
    QPalette::ColorGroup group = QPalette::Active;
    if (mode == QIcon::Disabled) {
        group = QPalette::Disabled;
    }

    const QPalette::ColorRole role = (mode == QIcon::Selected) ? QPalette::HighlightedText : QPalette::ButtonText;

    QFont font(m_fontFamily);
    font.setPixelSize(std::max(1, rect.height()));
    font.setHintingPreference(QFont::PreferNoHinting);

    painter->save();
    painter->setRenderHint(QPainter::Antialiasing);
    painter->setRenderHint(QPainter::TextAntialiasing);
    painter->setFont(font);
    painter->setPen(pal.color(group, role));
    painter->drawText(rect, Qt::AlignCenter, QString(QChar(m_glyph)));
    painter->restore();
}

QPixmap GlyphIconEngine::pixmap(const QSize& size, QIcon::Mode mode, QIcon::State state)
{
    return scaledPixmap(size, mode, state, 1.0);
}

QPixmap GlyphIconEngine::scaledPixmap(const QSize& size, QIcon::Mode mode, QIcon::State state, qreal scale)
{
    const QSize pixelSize = size * scale;
    QPixmap pm(pixelSize);
    pm.fill(Qt::transparent);

    {
        QPainter p(&pm);
        paint(&p, QRect(QPoint(), pixelSize), mode, state);
    }

    pm.setDevicePixelRatio(scale);
    return pm;
}

QIconEngine* GlyphIconEngine::clone() const
{
    return new GlyphIconEngine(*this);
}

QString GlyphIconEngine::key() const
{
    return QStringLiteral("MuseGlyphIconEngine");
}

QIcon GlyphIconEngine::icon(const QString& fontFamily, char16_t glyph)
{
    return QIcon(new GlyphIconEngine(fontFamily, glyph));
}

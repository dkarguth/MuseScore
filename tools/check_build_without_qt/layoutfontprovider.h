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

#include <memory>

#include "draw/ifontprovider.h"

//! Adapts MuseScore's FreeType FontProvider for engraving layout.
//!
//! FontsEngine converts point sizes at 360 DPI (draw/types/fontstypes.h, DPI = 72 * 5):
//! right for drawing, where Painter first scales fonts by 1200 / 360. Layout measures
//! unscaled fonts and expects 1200 DPI units, which QFontProvider delivers by measuring
//! on a 1200 DPI paint device. Without this, text metrics come out 3.33x too small.
class LayoutFontProvider : public muse::draw::IFontProvider
{
public:
    explicit LayoutFontProvider(std::shared_ptr<muse::draw::IFontProvider> origin)
        : m_origin(std::move(origin)) {}

    int addSymbolFont(const muse::String& family, const muse::io::path_t& path) override
    {
        return m_origin->addSymbolFont(family, path);
    }

    double lineSpacing(const muse::draw::Font& f) const override { return m_origin->lineSpacing(scaled(f)); }
    double xHeight(const muse::draw::Font& f) const override { return m_origin->xHeight(scaled(f)); }
    double height(const muse::draw::Font& f) const override { return m_origin->height(scaled(f)); }
    double capHeight(const muse::draw::Font& f) const override { return m_origin->capHeight(scaled(f)); }
    double ascent(const muse::draw::Font& f) const override { return m_origin->ascent(scaled(f)); }
    double descent(const muse::draw::Font& f) const override { return m_origin->descent(scaled(f)); }

    bool inFont(const muse::draw::Font& f, char32_t ucs4) const override { return m_origin->inFont(f, ucs4); }

    double horizontalAdvance(const muse::draw::Font& f, const muse::String& s) const override
    {
        return m_origin->horizontalAdvance(scaled(f), s);
    }

    double horizontalAdvance(const muse::draw::Font& f, char32_t ucs4) const override
    {
        return m_origin->horizontalAdvance(scaled(f), ucs4);
    }

    muse::RectF boundingRect(const muse::draw::Font& f, const muse::String& s) const override
    {
        return m_origin->boundingRect(scaled(f), s);
    }

    muse::RectF boundingRect(const muse::draw::Font& f, char32_t ucs4) const override
    {
        return m_origin->boundingRect(scaled(f), ucs4);
    }

    muse::RectF tightBoundingRect(const muse::draw::Font& f, const muse::String& s) const override
    {
        return m_origin->tightBoundingRect(scaled(f), s);
    }

private:
    static constexpr double ENGRAVING_DPI = 1200.0;
    static constexpr double FONTS_ENGINE_DPI = 360.0;

    static muse::draw::Font scaled(const muse::draw::Font& f)
    {
        muse::draw::Font s = f;
        if (s.pixelSize() <= 0) {
            s.setPointSizeF(f.pointSizeF() * ENGRAVING_DPI / FONTS_ENGINE_DPI);
        }
        return s;
    }

    std::shared_ptr<muse::draw::IFontProvider> m_origin;
};

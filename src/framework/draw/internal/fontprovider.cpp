/*
 * SPDX-License-Identifier: GPL-3.0-only
 * MuseScore-CLA-applies
 *
 * MuseScore
 * Music Composition & Notation
 *
 * Copyright (C) 2024 MuseScore Limited and others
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
#include "fontprovider.h"

#include "types/fontstypes.h"

#include "log.h"

using namespace muse;
using namespace muse::draw;

//! Engraving lays out in units of 1/1200 inch (mu::engraving::DPI) and expects
//! metrics in those units; QFontProvider gets them by measuring on a 1200 DPI
//! paint device. FontsEngine converts point sizes to pixels at 360 DPI
//! (draw/types/fontstypes.h: DPI = 72 * 5), which suits drawing, where Painter
//! first scales fonts by 1200 / 360. So point sizes are scaled up here, before
//! measuring; without this, every text metric comes out 1200 / 360 too small.
static constexpr double ENGRAVING_DPI = 1200.0;
static constexpr double FONTS_ENGINE_DPI = DPI;

static Font layoutFont(const Font& f)
{
    if (f.pixelSize() > 0) {
        return f;
    }
    Font scaled = f;
    scaled.setPointSizeF(f.pointSizeF() * ENGRAVING_DPI / FONTS_ENGINE_DPI);
    return scaled;
}

int FontProvider::addSymbolFont(const muse::String& family, const io::path_t& path)
{
    UNUSED(family);
    UNUSED(path);
    return 1;
}

double FontProvider::lineSpacing(const muse::draw::Font& f) const
{
    return fontsEngine()->lineSpacing(layoutFont(f));
}

double FontProvider::xHeight(const muse::draw::Font& f) const
{
    return fontsEngine()->xHeight(layoutFont(f));
}

double FontProvider::height(const muse::draw::Font& f) const
{
    return fontsEngine()->height(layoutFont(f));
}

double FontProvider::ascent(const muse::draw::Font& f) const
{
    return fontsEngine()->ascent(layoutFont(f));
}

double FontProvider::capHeight(const muse::draw::Font& f) const
{
    return fontsEngine()->capHeight(layoutFont(f));
}

double FontProvider::descent(const muse::draw::Font& f) const
{
    return fontsEngine()->descent(layoutFont(f));
}

bool FontProvider::inFont(const muse::draw::Font& f, char32_t ucs4) const
{
    return fontsEngine()->inFont(f, ucs4);
}

// Text
double FontProvider::horizontalAdvance(const muse::draw::Font& f, const muse::String& string) const
{
    return fontsEngine()->horizontalAdvance(layoutFont(f), string.toStdU32String());
}

double FontProvider::horizontalAdvance(const muse::draw::Font& f, char32_t ucs4) const
{
    return fontsEngine()->horizontalAdvance(layoutFont(f), ucs4);
}

RectF FontProvider::boundingRect(const muse::draw::Font& f, const muse::String& string) const
{
    return fontsEngine()->boundingRect(layoutFont(f), string.toStdU32String());
}

RectF FontProvider::boundingRect(const muse::draw::Font& f, char32_t ucs4) const
{
    return fontsEngine()->boundingRect(layoutFont(f), ucs4);
}

RectF FontProvider::tightBoundingRect(const muse::draw::Font& f, const muse::String& string) const
{
    return fontsEngine()->tightBoundingRect(layoutFont(f), string.toStdU32String());
}

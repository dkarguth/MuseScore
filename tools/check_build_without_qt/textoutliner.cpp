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
#include "textoutliner.h"

#include <algorithm>

#include <cstdio>
#include <vector>

#include FT_OUTLINE_H

#include "global/modularity/ioc.h"
#include "global/io/ifilesystem.h"
#include "draw/internal/ifontsdatabase.h"

using namespace muse;
using namespace muse::draw;

namespace {
//! Same as BufferedPaintProvider::deviceLogicalDpi(): Painter scales font point sizes
//! by engraving DPI / this, so an em is pointSize * this / 72 logical units.
constexpr double PROVIDER_LOGICAL_DPI = 360.0;

struct DecomposeCtx {
    OutlineSink* sink;
    double ox, oy, s;
    double x(const FT_Vector* v) const { return ox + v->x * s; }
    double y(const FT_Vector* v) const { return oy - v->y * s; } // font units are y-up
};

int ftMove(const FT_Vector* to, void* user)
{
    auto* c = static_cast<DecomposeCtx*>(user);
    c->sink->moveTo(c->x(to), c->y(to));
    return 0;
}

int ftLine(const FT_Vector* to, void* user)
{
    auto* c = static_cast<DecomposeCtx*>(user);
    c->sink->lineTo(c->x(to), c->y(to));
    return 0;
}

int ftConic(const FT_Vector* ctrl, const FT_Vector* to, void* user)
{
    auto* c = static_cast<DecomposeCtx*>(user);
    c->sink->quadTo(c->x(ctrl), c->y(ctrl), c->x(to), c->y(to));
    return 0;
}

int ftCubic(const FT_Vector* c1, const FT_Vector* c2, const FT_Vector* to, void* user)
{
    auto* c = static_cast<DecomposeCtx*>(user);
    c->sink->cubicTo(c->x(c1), c->y(c1), c->x(c2), c->y(c2), c->x(to), c->y(to));
    return 0;
}

//! Outlines one line of text into sink (if not null); returns its advance in logical units
double outlineLine(FT_Face face, const std::u32string& text, double x, double y, double scale, OutlineSink* sink,
                   RenderStats& stats)
{
    static const FT_Outline_Funcs funcs = { ftMove, ftLine, ftConic, ftCubic, 0, 0 };
    double pen = 0.0;
    FT_UInt prev = 0;
    for (char32_t ch : text) {
        FT_UInt gi = FT_Get_Char_Index(face, ch);
        if (gi == 0 && ch != U' ' && sink) {
            ++stats.missingGlyphs;
        }
        if (prev && gi && FT_HAS_KERNING(face)) {
            FT_Vector k;
            if (FT_Get_Kerning(face, prev, gi, FT_KERNING_UNSCALED, &k) == 0) {
                pen += k.x * scale;
            }
        }
        if (FT_Load_Glyph(face, gi, FT_LOAD_NO_SCALE | FT_LOAD_NO_HINTING | FT_LOAD_NO_BITMAP) != 0) {
            continue;
        }
        if (sink && face->glyph->format == FT_GLYPH_FORMAT_OUTLINE && face->glyph->outline.n_points > 0) {
            DecomposeCtx ctx { sink, x + pen, y, scale };
            FT_Outline_Decompose(&face->glyph->outline, &funcs, &ctx);
            ++stats.glyphs;
        }
        pen += face->glyph->advance.x * scale;
        prev = gi;
    }
    return pen;
}

//! The lines of underlined and struck out text
void lineDecorations(FT_Face face, const Font& f, double x, double y, double width, double scale, OutlineSink& sink)
{
    const double thickness = std::max<double>(face->underline_thickness, face->units_per_EM / 20.0) * scale;
    auto line = [&](double middle) {
        sink.moveTo(x, middle - thickness / 2);
        sink.lineTo(x + width, middle - thickness / 2);
        sink.lineTo(x + width, middle + thickness / 2);
        sink.lineTo(x, middle + thickness / 2);
        sink.lineTo(x, middle - thickness / 2);
    };
    if (f.underline()) {
        line(y - face->underline_position * scale);
    }
    if (f.strike()) {
        line(y - face->ascender * scale * 0.3);
    }
}

std::vector<std::u32string> splitLines(const std::u32string& s)
{
    std::vector<std::u32string> lines(1);
    for (char32_t c : s) {
        if (c == U'\n') {
            lines.emplace_back();
        } else {
            lines.back().push_back(c);
        }
    }
    return lines;
}
}

TextOutliner::TextOutliner()
{
    FT_Init_FreeType(&m_lib);
    m_fdb = muse::modularity::globalIoc()->resolve<IFontsDatabase>("textoutliner");
}

TextOutliner::~TextOutliner()
{
    for (auto& f : m_faces) {
        if (f.second) {
            FT_Done_Face(f.second);
        }
    }
    FT_Done_FreeType(m_lib);
}

FT_Face TextOutliner::face(const std::string& path)
{
    auto it = m_faces.find(path);
    if (it != m_faces.end()) {
        return it->second;
    }
    // Read through IFileSystem, so ":/" resource paths work like in the engine
    FT_Face f = nullptr;
    auto fs = muse::modularity::globalIoc()->resolve<muse::io::IFileSystem>("textoutliner");
    RetVal<ByteArray> data = fs ? fs->readFile(io::path_t(path)) : RetVal<ByteArray>();
    if (!data.ret || data.val.empty()) {
        std::fprintf(stderr, "text: can't read font %s\n", path.c_str());
    } else {
        m_data[path] = data.val;
        const ByteArray& buf = m_data[path];
        if (FT_New_Memory_Face(m_lib, buf.constData(), static_cast<FT_Long>(buf.size()), 0, &f) != 0) {
            std::fprintf(stderr, "text: can't load font %s\n", path.c_str());
            f = nullptr;
        }
    }
    m_faces[path] = f;
    return f;
}

void TextOutliner::outline(const DrawText& tx, const Font& f, OutlineSink& sink, RenderStats& stats)
{
    ++stats.texts;
    const io::path_t fontPath = m_fdb ? m_fdb->fontPath(FontDataKey(f.family(), f.bold(), f.italic()), f.type()) : io::path_t();
    FT_Face face = fontPath.empty() ? nullptr : this->face(fontPath.toStdString());
    if (!face) {
        ++stats.missingGlyphs;
        return;
    }

    const double em = f.pointSizeF() * PROVIDER_LOGICAL_DPI / 72.0;
    const double scale = em / face->units_per_EM;
    const double ascent = face->ascender * scale;
    const double descent = -face->descender * scale;
    const double lineHeight = face->height * scale;

    const std::vector<std::u32string> lines = splitLines(tx.text.toStdU32String());

    if (tx.mode != DrawText::Rect) {
        // Point mode: rect.topLeft() is the baseline origin
        double y = tx.rect.y();
        for (const std::u32string& line : lines) {
            const double w = outlineLine(face, line, tx.rect.x(), y, scale, &sink, stats);
            lineDecorations(face, f, tx.rect.x(), y, w, scale, sink);
            y += lineHeight;
        }
        return;
    }

    const RectF& r = tx.rect;
    const double blockHeight = ascent + descent + lineHeight * (lines.size() - 1);
    double y;
    if (tx.flags & AlignBottom) {
        y = r.bottom() - blockHeight + ascent;
    } else if (tx.flags & AlignVCenter) {
        y = r.top() + (r.height() - blockHeight) / 2 + ascent;
    } else {
        y = r.top() + ascent;
    }
    for (const std::u32string& line : lines) {
        double x = r.left();
        if (tx.flags & (AlignRight | AlignHCenter)) {
            const double w = outlineLine(face, line, 0, 0, scale, nullptr, stats);
            x = (tx.flags & AlignRight) ? r.right() - w : r.left() + (r.width() - w) / 2;
        }
        const double width = outlineLine(face, line, x, y, scale, &sink, stats);
        lineDecorations(face, f, x, y, width, scale, sink);
        y += lineHeight;
    }
}

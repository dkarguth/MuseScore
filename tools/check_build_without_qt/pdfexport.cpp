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
#include "pdfexport.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <functional>

#include <zlib.h>

using namespace muse;
using namespace muse::draw;

namespace {
const int CATALOG = 1;      // fixed object numbers
const int PAGES = 2;
const int FONT = 3;
const int RESOURCES = 4;
const int INFO = 5;

std::string num(double v)
{
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%.3f", v);
    std::string s(buf);
    while (!s.empty() && s.back() == '0') {
        s.pop_back();
    }
    if (!s.empty() && s.back() == '.') {
        s.pop_back();
    }
    return s == "-0" || s.empty() ? "0" : s;
}

std::string colour(const Color& c, const char* op)
{
    if (c.red() == c.green() && c.green() == c.blue()) {
        return num(c.red() / 255.0) + (op[0] == 'r' ? " g " : " G ");
    }
    return num(c.red() / 255.0) + " " + num(c.green() / 255.0) + " " + num(c.blue() / 255.0) + " " + op + " ";
}

//! A text string object: UTF-16, so any title can be written
std::string textString(const std::string& utf8)
{
    const String s = String::fromStdString(utf8);
    std::string out = "<FEFF";
    char buf[8];
    for (size_t i = 0; i < s.size(); ++i) {
        std::snprintf(buf, sizeof(buf), "%04X", static_cast<unsigned>(s.at(i).unicode()));
        out += buf;
    }
    return out + ">";
}

//! The text in WinAnsi, as PDF's standard fonts use it; what it lacks (music symbols) is left out
std::string winAnsi(const std::u32string& text)
{
    std::string out;
    for (char32_t c : text) {
        if (c >= 0xE000 && c <= 0xF8FF) {
            continue; // music symbols
        }
        switch (c) {
        case 0x2018: c = 0x91;
            break;
        case 0x2019: c = 0x92;
            break;
        case 0x201C: c = 0x93;
            break;
        case 0x201D: c = 0x94;
            break;
        case 0x2013: c = 0x96;
            break;
        case 0x2014: c = 0x97;
            break;
        case 0x2026: c = 0x85;
            break;
        case 0x00A0: c = ' ';
            break;
        default: break;
        }
        if (c < 32 || c > 255 || (c >= 127 && c < 145 && c != 0x85)) {
            continue;
        }
        if (c == '(' || c == ')' || c == '\\') {
            out += '\\';
        }
        out += static_cast<char>(static_cast<unsigned char>(c));
    }
    return out;
}

std::string deflated(const std::string& data)
{
    uLongf size = compressBound(static_cast<uLong>(data.size()));
    std::string out(size, '\0');
    if (compress2(reinterpret_cast<Bytef*>(&out[0]), &size, reinterpret_cast<const Bytef*>(data.data()),
                  static_cast<uLong>(data.size()), 9) != Z_OK) {
        return std::string();
    }
    out.resize(size);
    return out;
}

std::string strokeState(const Pen& pen)
{
    std::string s = colour(pen.color(), "RG");
    s += num(std::max(0.0, pen.widthF())) + " w ";
    s += pen.capStyle() == PenCapStyle::RoundCap ? "1 J " : pen.capStyle() == PenCapStyle::SquareCap ? "2 J " : "0 J ";
    s += pen.joinStyle() == PenJoinStyle::RoundJoin ? "1 j " : pen.joinStyle() == PenJoinStyle::BevelJoin ? "2 j " : "0 j 4 M ";
    const double u = std::max(pen.widthF(), 1.0);
    s += "[";
    for (double d : pen.dashPattern()) {
        s += num(d * u) + " ";
    }
    s += "] 0 d ";
    return s;
}

std::string pathData(const PainterPath& path)
{
    std::string d;
    const size_t n = path.elementCount();
    for (size_t i = 0; i < n; ++i) {
        const PainterPath::Element e = path.elementAt(i);
        if (e.isMoveTo()) {
            d += num(e.x) + " " + num(e.y) + " m ";
        } else if (e.isLineTo()) {
            d += num(e.x) + " " + num(e.y) + " l ";
        } else if (e.isCurveTo() && i + 2 < n) {
            const PainterPath::Element c2 = path.elementAt(i + 1);
            const PainterPath::Element end = path.elementAt(i + 2);
            d += num(e.x) + " " + num(e.y) + " " + num(c2.x) + " " + num(c2.y) + " " + num(end.x) + " " + num(end.y) + " c ";
            i += 2;
        }
    }
    return d;
}

//! Outlines as PDF path data, and the box around them
class PdfPathSink : public OutlineSink
{
public:
    void moveTo(double x, double y) override
    {
        point(x, y);
        d += num(x) + " " + num(y) + " m ";
    }

    void lineTo(double x, double y) override
    {
        point(x, y);
        d += num(x) + " " + num(y) + " l ";
    }

    void quadTo(double cx, double cy, double x, double y) override
    {
        // as a cubic curve
        const double ax = m_x + (cx - m_x) * 2 / 3, ay = m_y + (cy - m_y) * 2 / 3;
        const double bx = x + (cx - x) * 2 / 3, by = y + (cy - y) * 2 / 3;
        cubicTo(ax, ay, bx, by, x, y);
    }

    void cubicTo(double c1x, double c1y, double c2x, double c2y, double x, double y) override
    {
        point(x, y);
        d += num(c1x) + " " + num(c1y) + " " + num(c2x) + " " + num(c2y) + " " + num(x) + " " + num(y) + " c ";
    }

    std::string d;
    double left = 1e30, right = -1e30, bottom = -1e30;

private:
    void point(double x, double y)
    {
        m_x = x;
        m_y = y;
        left = std::min(left, x);
        right = std::max(right, x);
        bottom = std::max(bottom, y);
    }

    double m_x = 0.0;
    double m_y = 0.0;
};
}

PdfExporter::PdfExporter(const std::string& title, const std::string& author)
    : m_title(title), m_author(author)
{
    m_objects.resize(INFO);
}

int PdfExporter::addObject(const std::string& body)
{
    m_objects.push_back(body);
    return static_cast<int>(m_objects.size());
}

//! The operator that sets these opacities (0-1)
std::string PdfExporter::opacity(double fill, double stroke)
{
    const std::string state = "/ca " + num(fill) + " /CA " + num(stroke);
    auto it = std::find(m_opacities.begin(), m_opacities.end(), state);
    if (it == m_opacities.end()) {
        it = m_opacities.insert(m_opacities.end(), state);
    }
    return "/G" + std::to_string(it - m_opacities.begin()) + " gs ";
}

void PdfExporter::addPage(const DrawData& data, const SizeF& pageSize, RenderStats& stats)
{
    const double UNIT = 72.0 / 1200.0; // points
    std::string out = num(UNIT) + " 0 0 -" + num(UNIT) + " 0 " + num(pageSize.height() * UNIT) + " cm\n";
    std::string words;
    double fillAlpha = 1.0, strokeAlpha = 1.0;

    // one paint operator for a path in the current point's state
    auto paint = [&](const std::string& path, bool fill, const Color& fillColor, bool evenOdd, bool stroke, const Pen& pen) {
        fill = fill && fillColor.alpha() > 0;
        stroke = stroke && pen.style() != PenStyle::NoPen && pen.color().alpha() > 0;
        if (path.empty() || (!fill && !stroke)) {
            return;
        }
        const double fa = fill ? fillColor.alpha() / 255.0 : 1.0;
        const double sa = stroke ? pen.color().alpha() / 255.0 : 1.0;
        if (fa != fillAlpha || sa != strokeAlpha) {
            out += opacity(fa, sa);
            fillAlpha = fa;
            strokeAlpha = sa;
        }
        if (fill) {
            out += colour(fillColor, "rg");
        }
        if (stroke) {
            out += strokeState(pen);
        }
        out += path;
        out += fill && stroke ? (evenOdd ? "B*\n" : "B\n") : fill ? (evenOdd ? "f*\n" : "f\n") : "S\n";
    };

    std::function<void(const DrawData::Item&)> writeItem = [&](const DrawData::Item& item) {
        for (const DrawData::Data& d : item.datas) {
            if (d.empty()) {
                continue;
            }
            auto it = data.states.find(d.state);
            const DrawData::State st = it != data.states.end() ? it->second : DrawData::State();
            const Transform& t = st.transform;
            const std::string matrix = num(t.m11()) + " " + num(t.m12()) + " " + num(t.m21()) + " " + num(t.m22()) + " " + num(t.dx())
                                       + " " + num(t.dy()) + " cm ";
            out += "q " + matrix + "\n";
            fillAlpha = strokeAlpha = -1.0; // set again inside q
            for (const DrawPath& p : d.paths) {
                ++stats.paths;
                paint(pathData(p.path), p.mode != DrawMode::Stroke && p.brush.style() != BrushStyle::NoBrush, p.brush.color(),
                      p.path.fillRule() == PainterPath::FillRule::OddEvenFill, p.mode != DrawMode::Fill, p.pen);
            }
            for (const DrawPolygon& p : d.polygons) {
                ++stats.polygons;
                if (p.polygon.empty()) {
                    continue;
                }
                const bool polyline = p.mode == PolygonMode::Polyline;
                std::string path;
                for (size_t i = 0; i < p.polygon.size(); ++i) {
                    path += num(p.polygon.at(i).x()) + " " + num(p.polygon.at(i).y()) + (i == 0 ? " m " : " l ");
                }
                if (!polyline) {
                    path += "h ";
                }
                paint(path, !polyline && st.brush.style() != BrushStyle::NoBrush, st.brush.color(), p.mode == PolygonMode::OddEven, true,
                      st.pen);
            }
            std::string texts;
            for (const DrawText& tx : d.texts) {
                PdfPathSink sink;
                m_outliner.outline(tx, st.font, sink, stats);
                paint(sink.d, true, st.pen.color(), false, false, Pen());
                const std::string ansi = winAnsi(tx.text.toStdU32String());
                if (!ansi.empty() && sink.right > sink.left) {
                    // as wide as the outlines (Helvetica's letters are half an em, about)
                    const double size = std::max(1.0, st.font.pointSizeF() * 5.0);
                    const double stretch = (sink.right - sink.left) / (ansi.size() * 0.5 * size) * 100.0;
                    const double baseline = tx.mode == DrawText::Rect ? sink.bottom : tx.rect.y();
                    texts += "BT 3 Tr /F0 " + num(size) + " Tf " + num(stretch) + " Tz 1 0 0 -1 " + num(sink.left) + " " + num(baseline)
                             + " Tm (" + ansi + ") Tj ET\n";
                }
            }
            stats.pixmaps += d.pixmaps.size();
            out += texts + "Q\n";
        }
        for (const DrawData::Item& child : item.chilren) {
            writeItem(child);
        }
    };
    writeItem(data.item);

    const std::string packed = deflated(out);
    const int content = addObject("<< /Length " + std::to_string(packed.size()) + " /Filter /FlateDecode >>\nstream\n" + packed
                                  + "\nendstream");
    m_pages.push_back(addObject("<< /Type /Page /Parent " + std::to_string(PAGES) + " 0 R /MediaBox [0 0 " + num(pageSize.width() * UNIT)
                                + " " + num(pageSize.height() * UNIT) + "] /Contents " + std::to_string(content) + " 0 R /Resources "
                                + std::to_string(RESOURCES) + " 0 R >>"));
}

std::string PdfExporter::finish()
{
    m_objects[CATALOG - 1] = "<< /Type /Catalog /Pages " + std::to_string(PAGES) + " 0 R >>";
    std::string kids;
    for (int p : m_pages) {
        kids += std::to_string(p) + " 0 R ";
    }
    m_objects[PAGES - 1] = "<< /Type /Pages /Count " + std::to_string(m_pages.size()) + " /Kids [" + kids + "] >>";
    m_objects[FONT - 1] = "<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica /Encoding /WinAnsiEncoding >>";
    std::string states;
    for (size_t i = 0; i < m_opacities.size(); ++i) {
        states += "/G" + std::to_string(i) + " << " + m_opacities[i] + " >> ";
    }
    m_objects[RESOURCES - 1] = "<< /Font << /F0 " + std::to_string(FONT) + " 0 R >> /ExtGState << " + states + ">> >>";
    char date[40] = "";
    const std::time_t now = std::time(nullptr);
    if (const std::tm* t = std::localtime(&now)) {
        std::strftime(date, sizeof(date), "D:%Y%m%d%H%M%S", t);
    }
    m_objects[INFO - 1] = "<< /Title " + textString(m_title) + " /Author " + textString(m_author) + " /Creator (Composer) /Producer (Composer)"
                          + " /CreationDate (" + date + ") >>";

    std::string file = "%PDF-1.4\n%\xE2\xE3\xCF\xD3\n";
    std::vector<size_t> offsets;
    for (size_t i = 0; i < m_objects.size(); ++i) {
        offsets.push_back(file.size());
        file += std::to_string(i + 1) + " 0 obj\n" + m_objects[i] + "\nendobj\n";
    }
    const size_t xref = file.size();
    file += "xref\n0 " + std::to_string(m_objects.size() + 1) + "\n0000000000 65535 f \n";
    char line[32];
    for (size_t offset : offsets) {
        std::snprintf(line, sizeof(line), "%010lu 00000 n \n", static_cast<unsigned long>(offset));
        file += line;
    }
    file += "trailer\n<< /Size " + std::to_string(m_objects.size() + 1) + " /Root " + std::to_string(CATALOG) + " 0 R /Info "
            + std::to_string(INFO) + " 0 R >>\nstartxref\n" + std::to_string(xref) + "\n%%EOF\n";
    return file;
}

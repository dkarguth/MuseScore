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
#include "svgexport.h"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>

#include "textoutliner.h"

using namespace muse;
using namespace muse::draw;

namespace {
std::string num(double v)
{
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%.2f", v);
    std::string s(buf);
    // trim trailing zeros
    while (!s.empty() && s.back() == '0') {
        s.pop_back();
    }
    if (!s.empty() && s.back() == '.') {
        s.pop_back();
    }
    return s == "-0" ? "0" : s;
}

std::string colorAttr(const Color& c)
{
    char buf[8];
    std::snprintf(buf, sizeof(buf), "#%02x%02x%02x", c.red(), c.green(), c.blue());
    return buf;
}

std::string escape(const std::string& s)
{
    std::string out;
    for (char c : s) {
        switch (c) {
        case '&': out += "&amp;";
            break;
        case '<': out += "&lt;";
            break;
        case '>': out += "&gt;";
            break;
        case '"': out += "&quot;";
            break;
        default: out += c;
        }
    }
    return out;
}

std::string fillAttrs(const Brush& brush, bool wantFill)
{
    if (!wantFill || brush.style() == BrushStyle::NoBrush) {
        return " fill=\"none\"";
    }
    std::string s = " fill=\"" + colorAttr(brush.color()) + "\"";
    if (brush.color().alpha() < 255) {
        s += " fill-opacity=\"" + num(brush.color().alpha() / 255.0) + "\"";
    }
    return s;
}

std::string strokeAttrs(const Pen& pen, bool wantStroke)
{
    if (!wantStroke || pen.style() == PenStyle::NoPen) {
        return " stroke=\"none\"";
    }
    std::string s = " stroke=\"" + colorAttr(pen.color()) + "\"";
    if (pen.color().alpha() < 255) {
        s += " stroke-opacity=\"" + num(pen.color().alpha() / 255.0) + "\"";
    }
    const double w = pen.widthF();
    if (w <= 0.0) {
        // cosmetic pen: one device pixel
        s += " stroke-width=\"1\" vector-effect=\"non-scaling-stroke\"";
    } else {
        s += " stroke-width=\"" + num(w) + "\"";
    }
    switch (pen.capStyle()) {
    case PenCapStyle::FlatCap: s += " stroke-linecap=\"butt\"";
        break;
    case PenCapStyle::SquareCap: s += " stroke-linecap=\"square\"";
        break;
    case PenCapStyle::RoundCap: s += " stroke-linecap=\"round\"";
        break;
    }
    switch (pen.joinStyle()) {
    case PenJoinStyle::MiterJoin: s += " stroke-linejoin=\"miter\"";
        break;
    case PenJoinStyle::BevelJoin: s += " stroke-linejoin=\"bevel\"";
        break;
    case PenJoinStyle::RoundJoin: s += " stroke-linejoin=\"round\"";
        break;
    }
    const double u = std::max(w, 1.0);
    switch (pen.style()) {
    case PenStyle::DashLine: s += " stroke-dasharray=\"" + num(4 * u) + " " + num(2 * u) + "\"";
        break;
    case PenStyle::DotLine: s += " stroke-dasharray=\"" + num(u) + " " + num(2 * u) + "\"";
        break;
    case PenStyle::DashDotLine:
        s += " stroke-dasharray=\"" + num(4 * u) + " " + num(2 * u) + " " + num(u) + " " + num(2 * u) + "\"";
        break;
    default:
        break;
    }
    return s;
}

std::string pathData(const PainterPath& path)
{
    std::ostringstream d;
    const size_t n = path.elementCount();
    for (size_t i = 0; i < n; ++i) {
        const PainterPath::Element e = path.elementAt(i);
        if (e.isMoveTo()) {
            d << "M" << num(e.x) << " " << num(e.y);
        } else if (e.isLineTo()) {
            d << "L" << num(e.x) << " " << num(e.y);
        } else if (e.isCurveTo() && i + 2 < n) {
            const PainterPath::Element c2 = path.elementAt(i + 1);
            const PainterPath::Element end = path.elementAt(i + 2);
            d << "C" << num(e.x) << " " << num(e.y) << " " << num(c2.x) << " " << num(c2.y)
              << " " << num(end.x) << " " << num(end.y);
            i += 2;
        }
    }
    return d.str();
}

//! Writes outlines as SVG path data
class SvgPathSink : public OutlineSink
{
public:
    void moveTo(double x, double y) override { d << "M" << num(x) << " " << num(y); }
    void lineTo(double x, double y) override { d << "L" << num(x) << " " << num(y); }
    void quadTo(double cx, double cy, double x, double y) override
    {
        d << "Q" << num(cx) << " " << num(cy) << " " << num(x) << " " << num(y);
    }

    void cubicTo(double c1x, double c1y, double c2x, double c2y, double x, double y) override
    {
        d << "C" << num(c1x) << " " << num(c1y) << " " << num(c2x) << " " << num(c2y) << " " << num(x) << " " << num(y);
    }

    std::ostringstream d;
};

class Writer
{
public:
    Writer(std::ostream& out, SvgExportStats& stats)
        : m_out(out), m_stats(stats)
    {
    }

    void writeItem(const DrawData& dd, const DrawData::Item& item)
    {
        for (const DrawData::Data& data : item.datas) {
            if (data.empty()) {
                continue;
            }
            auto it = dd.states.find(data.state);
            const DrawData::State st = it != dd.states.end() ? it->second : DrawData::State();
            const Transform& t = st.transform;
            m_out << "<g transform=\"matrix(" << num(t.m11()) << " " << num(t.m12()) << " " << num(t.m21()) << " "
                  << num(t.m22()) << " " << num(t.dx()) << " " << num(t.dy()) << ")\">\n";
            for (const DrawPath& p : data.paths) {
                writePath(p);
            }
            for (const DrawPolygon& p : data.polygons) {
                writePolygon(p, st);
            }
            for (const DrawText& tx : data.texts) {
                writeText(tx, st);
            }
            m_stats.pixmaps += data.pixmaps.size();
            m_out << "</g>\n";
        }
        for (const DrawData::Item& child : item.chilren) {
            writeItem(dd, child);
        }
    }

private:
    void writePath(const DrawPath& p)
    {
        ++m_stats.paths;
        const bool fill = p.mode != DrawMode::Stroke;
        const bool stroke = p.mode != DrawMode::Fill;
        m_out << "<path d=\"" << pathData(p.path) << "\"" << fillAttrs(p.brush, fill) << strokeAttrs(p.pen, stroke);
        if (fill && p.path.fillRule() == PainterPath::FillRule::OddEvenFill) {
            m_out << " fill-rule=\"evenodd\"";
        }
        m_out << "/>\n";
    }

    void writePolygon(const DrawPolygon& p, const DrawData::State& st)
    {
        ++m_stats.polygons;
        std::ostringstream pts;
        for (const PointF& pt : p.polygon) {
            pts << num(pt.x()) << "," << num(pt.y()) << " ";
        }
        const bool polyline = p.mode == PolygonMode::Polyline;
        m_out << (polyline ? "<polyline" : "<polygon") << " points=\"" << pts.str() << "\""
              << fillAttrs(st.brush, !polyline) << strokeAttrs(st.pen, true);
        if (p.mode == PolygonMode::OddEven) {
            m_out << " fill-rule=\"evenodd\"";
        }
        m_out << "/>\n";
    }

    void writeText(const DrawText& tx, const DrawData::State& st)
    {
        SvgPathSink sink;
        m_outliner.outline(tx, st.font, sink, m_stats);
        const std::string dstr = sink.d.str();
        if (dstr.empty()) {
            return;
        }
        // Text is filled with the pen colour, as in Qt
        m_out << "<path d=\"" << dstr << "\" fill=\"" << colorAttr(st.pen.color()) << "\"";
        if (st.pen.color().alpha() < 255) {
            m_out << " fill-opacity=\"" << num(st.pen.color().alpha() / 255.0) << "\"";
        }
        m_out << "><title>" << escape(tx.text.toStdString()) << "</title></path>\n";
    }

    std::ostream& m_out;
    SvgExportStats& m_stats;
    TextOutliner m_outliner;
};
}

bool writeSvg(const DrawData& data, const SizeF& pageSize, const std::string& outPath, SvgExportStats& stats)
{
    std::ofstream out(std::filesystem::u8path(outPath), std::ios::binary);
    if (!out) {
        return false;
    }
    out << "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
        << "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 " << num(pageSize.width()) << " " << num(pageSize.height())
        << "\" width=\"" << num(pageSize.width() / 12.0) << "\" height=\"" << num(pageSize.height() / 12.0) << "\">\n";
    // width/height: 1200 DPI page units shown at 100 px per inch
    out << "<rect width=\"100%\" height=\"100%\" fill=\"white\"/>\n";

    Writer w(out, stats);
    w.writeItem(data, data.item);

    out << "</svg>\n";
    return bool(out);
}

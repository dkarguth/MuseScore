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
#include "raster.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <type_traits>
#include <vector>

#include FT_OUTLINE_H

using namespace muse;
using namespace muse::draw;

struct PageRasterizer::Target {
    uint8_t* rgb;
    int width, height, stride;
    double scale, originX, originY;
    RenderStats* stats;
};

//! An outline in device pixels (26.6 fixed point), laid out like an FT_Outline,
//! plus whether each contour was closed (matters only for stroking)
struct PageRasterizer::DevPath : public OutlineSink {
    DevPath(const Transform& t, const Target& target)
        : m_t(t), m_target(target) {}

    void moveTo(double x, double y) override
    {
        finish();
        m_start = pts.size();
        push(x, y, FT_CURVE_TAG_ON);
        m_open = true;
    }

    void lineTo(double x, double y) override
    {
        if (!m_open) {
            moveTo(x, y);
            return;
        }
        push(x, y, FT_CURVE_TAG_ON);
    }

    void quadTo(double cx, double cy, double x, double y) override
    {
        if (!m_open) {
            moveTo(cx, cy);
        }
        push(cx, cy, FT_CURVE_TAG_CONIC);
        push(x, y, FT_CURVE_TAG_ON);
    }

    void cubicTo(double c1x, double c1y, double c2x, double c2y, double x, double y) override
    {
        if (!m_open) {
            moveTo(c1x, c1y);
        }
        push(c1x, c1y, FT_CURVE_TAG_CUBIC);
        push(c2x, c2y, FT_CURVE_TAG_CUBIC);
        push(x, y, FT_CURVE_TAG_ON);
    }

    //! Ends the current contour. A contour that returns to its start point is closed.
    void finish()
    {
        if (!m_open) {
            return;
        }
        m_open = false;
        const size_t n = pts.size() - m_start;
        if (n < 2) {
            pts.resize(m_start);
            tags.resize(m_start);
            return;
        }
        const FT_Vector& first = pts[m_start];
        const FT_Vector& last = pts.back();
        const bool isClosed = n > 2 && last.x == first.x && last.y == first.y;
        if (isClosed) {
            // FT_Outline contours close implicitly
            pts.pop_back();
            tags.pop_back();
        }
        ends.push_back(pts.size() - 1);
        closed.push_back(isClosed);
    }

    void addPath(const PainterPath& path)
    {
        const size_t n = path.elementCount();
        for (size_t i = 0; i < n; ++i) {
            const PainterPath::Element e = path.elementAt(i);
            if (e.isMoveTo()) {
                moveTo(e.x, e.y);
            } else if (e.isLineTo()) {
                lineTo(e.x, e.y);
            } else if (e.isCurveTo() && i + 2 < n) {
                const PainterPath::Element c2 = path.elementAt(i + 1);
                const PainterPath::Element end = path.elementAt(i + 2);
                cubicTo(e.x, e.y, c2.x, c2.y, end.x, end.y);
                i += 2;
            }
        }
        finish();
    }

    std::vector<FT_Vector> pts;
    using Tag = std::remove_pointer_t<decltype(FT_Outline::tags)>; // char or unsigned char, by FreeType version
    std::vector<Tag> tags;
    std::vector<size_t> ends;
    std::vector<bool> closed;

private:
    void push(double x, double y, Tag tag)
    {
        // logical -> page (state transform) -> device pixels
        const double px = m_t.m11() * x + m_t.m21() * y + m_t.dx();
        const double py = m_t.m12() * x + m_t.m22() * y + m_t.dy();
        const double dx = (px - m_target.originX) * m_target.scale;
        const double dy = (py - m_target.originY) * m_target.scale;
        pts.push_back({ static_cast<FT_Pos>(std::lround(dx * 64.0)), static_cast<FT_Pos>(std::lround(dy * 64.0)) });
        tags.push_back(tag);
    }

    const Transform& m_t;
    const Target& m_target;
    size_t m_start = 0;
    bool m_open = false;
};

namespace {
struct SpanCtx {
    uint8_t* rgb;
    int width, height, stride;
    int r, g, b, a;
};

// Device y grows downwards and outlines are not flipped, so FreeType's y is the row.
// (The smooth rasterizer's coverage doesn't depend on contour orientation.)
void blendSpans(int y, int count, const FT_Span* spans, void* user)
{
    const auto* c = static_cast<const SpanCtx*>(user);
    if (y < 0 || y >= c->height) {
        return;
    }
    uint8_t* row = c->rgb + static_cast<ptrdiff_t>(y) * c->stride;
    for (int i = 0; i < count; ++i) {
        const int a = spans[i].coverage * c->a / 255;
        if (a == 0) {
            continue;
        }
        const int x0 = std::max(0, static_cast<int>(spans[i].x));
        const int x1 = std::min(c->width, static_cast<int>(spans[i].x) + spans[i].len);
        for (int x = x0; x < x1; ++x) {
            uint8_t* p = row + x * 3;
            p[0] = static_cast<uint8_t>((p[0] * (255 - a) + c->r * a + 127) / 255);
            p[1] = static_cast<uint8_t>((p[1] * (255 - a) + c->g * a + 127) / 255);
            p[2] = static_cast<uint8_t>((p[2] * (255 - a) + c->b * a + 127) / 255);
        }
    }
}

void renderOutline(FT_Library lib, FT_Outline& outline, const Color& color, uint8_t* rgb, int width, int height, int stride)
{
    SpanCtx ctx { rgb, width, height, stride, color.red(), color.green(), color.blue(), color.alpha() };
    FT_Raster_Params params;
    std::memset(&params, 0, sizeof(params));
    params.flags = FT_RASTER_FLAG_AA | FT_RASTER_FLAG_DIRECT | FT_RASTER_FLAG_CLIP;
    params.gray_spans = blendSpans;
    params.user = &ctx;
    params.clip_box.xMin = 0;
    params.clip_box.yMin = 0;
    params.clip_box.xMax = width;
    params.clip_box.yMax = height;
    FT_Outline_Render(lib, &outline, &params);
}

FT_Stroker_LineCap capStyle(PenCapStyle c)
{
    switch (c) {
    case PenCapStyle::SquareCap: return FT_STROKER_LINECAP_SQUARE;
    case PenCapStyle::RoundCap: return FT_STROKER_LINECAP_ROUND;
    case PenCapStyle::FlatCap: break;
    }
    return FT_STROKER_LINECAP_BUTT;
}

FT_Stroker_LineJoin joinStyle(PenJoinStyle j)
{
    switch (j) {
    case PenJoinStyle::BevelJoin: return FT_STROKER_LINEJOIN_BEVEL;
    case PenJoinStyle::RoundJoin: return FT_STROKER_LINEJOIN_ROUND;
    case PenJoinStyle::MiterJoin: break;
    }
    return FT_STROKER_LINEJOIN_MITER;
}
}

PageRasterizer::PageRasterizer()
{
    FT_Init_FreeType(&m_lib);
    FT_Stroker_New(m_lib, &m_stroker);
}

PageRasterizer::~PageRasterizer()
{
    FT_Stroker_Done(m_stroker);
    FT_Done_FreeType(m_lib);
}

void PageRasterizer::fill(const DevPath& path, const Color& color, bool evenOdd, Target& t)
{
    if (path.ends.empty() || color.alpha() == 0) {
        return;
    }

    using PointCount = decltype(FT_Outline::n_points);
    using ContourCount = decltype(FT_Outline::n_contours);
    using ContourEnd = std::remove_pointer_t<decltype(FT_Outline::contours)>;
    const size_t maxPoints = static_cast<size_t>(std::numeric_limits<PointCount>::max());

    // FT_Outline counts are 16 bit: split huge paths at contour boundaries
    size_t c = 0;
    while (c < path.ends.size()) {
        const size_t firstPoint = c == 0 ? 0 : path.ends[c - 1] + 1;
        size_t lastContour = c;
        while (lastContour + 1 < path.ends.size() && path.ends[lastContour + 1] - firstPoint + 1 <= maxPoints) {
            ++lastContour;
        }
        const size_t nPoints = path.ends[lastContour] - firstPoint + 1;
        if (nPoints > maxPoints) {
            ++c; // a single contour that is too big: skip it
            continue;
        }

        std::vector<ContourEnd> ends;
        for (size_t i = c; i <= lastContour; ++i) {
            ends.push_back(static_cast<ContourEnd>(path.ends[i] - firstPoint));
        }
        FT_Outline o;
        std::memset(&o, 0, sizeof(o));
        o.n_points = static_cast<PointCount>(nPoints);
        o.n_contours = static_cast<ContourCount>(ends.size());
        o.points = const_cast<FT_Vector*>(path.pts.data() + firstPoint);
        o.tags = const_cast<DevPath::Tag*>(path.tags.data() + firstPoint);
        o.contours = ends.data();
        o.flags = evenOdd ? FT_OUTLINE_EVEN_ODD_FILL : FT_OUTLINE_NONE;
        renderOutline(m_lib, o, color, t.rgb, t.width, t.height, t.stride);

        c = lastContour + 1;
    }
}

void PageRasterizer::dash(const DevPath& path, const std::vector<double>& pattern, DevPath& out)
{
    for (size_t c = 0; c < path.ends.size(); ++c) {
        // the contour as a polyline
        const size_t start = c == 0 ? 0 : path.ends[c - 1] + 1;
        const size_t end = path.ends[c];
        std::vector<std::pair<double, double> > line;
        auto at = [&](size_t i) {
            const FT_Vector& v = path.pts[i <= end ? i : start];
            return std::make_pair(static_cast<double>(v.x), static_cast<double>(v.y));
        };
        line.push_back(at(start));
        const int STEPS = 16;
        size_t i = start + 1;
        while (i <= end) {
            const auto p0 = line.back();
            const auto tag = FT_CURVE_TAG(path.tags[i]);
            if (tag == FT_CURVE_TAG_CONIC) {
                const auto p1 = at(i), p2 = at(i + 1);
                for (int k = 1; k <= STEPS; ++k) {
                    const double s = double(k) / STEPS, r = 1 - s;
                    line.push_back({ r * r * p0.first + 2 * r * s * p1.first + s * s * p2.first,
                                     r * r * p0.second + 2 * r * s * p1.second + s * s * p2.second });
                }
                i += 2;
            } else if (tag == FT_CURVE_TAG_CUBIC) {
                const auto p1 = at(i), p2 = at(i + 1), p3 = at(i + 2);
                for (int k = 1; k <= STEPS; ++k) {
                    const double s = double(k) / STEPS, r = 1 - s;
                    line.push_back({ r * r * r * p0.first + 3 * r * r * s * p1.first + 3 * r * s * s * p2.first + s * s * s * p3.first,
                                     r * r * r * p0.second + 3 * r * r * s * p1.second + 3 * r * s * s * p2.second + s * s * s * p3.second });
                }
                i += 3;
            } else {
                line.push_back(at(i));
                ++i;
            }
        }
        if (path.closed[c]) {
            line.push_back(at(start));
        }
        // its dashes
        std::vector<std::vector<std::pair<double, double> > > dashes(1);
        dashes.back().push_back(line[0]);
        size_t k = 0;
        double left = pattern[0] * 64.0;
        for (size_t p = 1; p < line.size(); ++p) {
            double x = line[p - 1].first, y = line[p - 1].second;
            double length = std::hypot(line[p].first - x, line[p].second - y);
            while (length > left) {
                const double f = left / length;
                x += (line[p].first - x) * f;
                y += (line[p].second - y) * f;
                length -= left;
                k = (k + 1) % pattern.size();
                left = std::max(pattern[k] * 64.0, 1.0);
                if (k % 2 == 0) {
                    dashes.emplace_back(); // a dash starts; otherwise one ends
                }
                dashes.back().push_back({ x, y });
            }
            left -= length;
            if (k % 2 == 0) {
                dashes.back().push_back(line[p]);
            }
        }
        for (const auto& d : dashes) {
            if (d.size() < 2) {
                continue;
            }
            for (const auto& p : d) {
                out.pts.push_back({ static_cast<FT_Pos>(std::lround(p.first)), static_cast<FT_Pos>(std::lround(p.second)) });
                out.tags.push_back(FT_CURVE_TAG_ON);
            }
            out.ends.push_back(out.pts.size() - 1);
            out.closed.push_back(false);
        }
    }
}

void PageRasterizer::stroke(const DevPath& path, const Pen& pen, double penScale, Target& t)
{
    if (path.ends.empty() || pen.style() == PenStyle::NoPen || pen.color().alpha() == 0) {
        return;
    }
    // Width 0 is a cosmetic pen: one device pixel, whatever the scale
    const double widthPx = pen.widthF() <= 0.0 ? 1.0 : pen.widthF() * penScale * t.scale;
    if (pen.style() != PenStyle::SolidLine) {
        std::vector<double> pattern = pen.dashPattern(); // in pen widths
        double total = 0.0;
        for (double& p : pattern) {
            p *= std::max(widthPx, 0.5);
            total += p;
        }
        if (total > 1.0 && pattern.size() % 2 == 0) {
            static const Transform none;
            DevPath dashes(none, t);
            dash(path, pattern, dashes);
            Pen solid = pen;
            solid.setStyle(PenStyle::SolidLine);
            stroke(dashes, solid, penScale, t);
            return;
        }
    }
    const FT_Fixed radius = std::max<FT_Fixed>(1, static_cast<FT_Fixed>(std::lround(widthPx * 32.0))); // half width, 26.6
    FT_Stroker_Set(m_stroker, radius, capStyle(pen.capStyle()), joinStyle(pen.joinStyle()), 4 << 16);

    auto* pts = const_cast<FT_Vector*>(path.pts.data());
    for (size_t c = 0; c < path.ends.size(); ++c) {
        const size_t start = c == 0 ? 0 : path.ends[c - 1] + 1;
        const size_t end = path.ends[c];
        // the closing curve of a closed contour ends at its first point
        auto at = [&](size_t i) { return i <= end ? &pts[i] : &pts[start]; };

        FT_Stroker_BeginSubPath(m_stroker, &pts[start], !path.closed[c]);
        size_t i = start + 1;
        while (i <= end) {
            switch (FT_CURVE_TAG(path.tags[i])) {
            case FT_CURVE_TAG_CONIC:
                FT_Stroker_ConicTo(m_stroker, at(i), at(i + 1));
                i += 2;
                break;
            case FT_CURVE_TAG_CUBIC:
                FT_Stroker_CubicTo(m_stroker, at(i), at(i + 1), at(i + 2));
                i += 3;
                break;
            default:
                FT_Stroker_LineTo(m_stroker, at(i));
                i += 1;
                break;
            }
        }
        FT_Stroker_EndSubPath(m_stroker);
    }

    FT_UInt nPoints = 0;
    FT_UInt nContours = 0;
    FT_Stroker_GetCounts(m_stroker, &nPoints, &nContours);
    if (nPoints > 0 && nContours > 0) {
        FT_Outline out;
        if (FT_Outline_New(m_lib, nPoints, static_cast<FT_Int>(nContours), &out) == 0) {
            out.n_points = 0;
            out.n_contours = 0;
            FT_Stroker_Export(m_stroker, &out);
            renderOutline(m_lib, out, pen.color(), t.rgb, t.width, t.height, t.stride);
            FT_Outline_Done(m_lib, &out);
        }
    }
    FT_Stroker_Rewind(m_stroker);
}

void PageRasterizer::renderItem(const DrawData& dd, const DrawData::Item& item, Target& t)
{
    for (const DrawData::Data& data : item.datas) {
        if (data.empty()) {
            continue;
        }
        auto it = dd.states.find(data.state);
        const DrawData::State st = it != dd.states.end() ? it->second : DrawData::State();
        const Transform& tr = st.transform;
        const double penScale = std::sqrt(std::fabs(tr.m11() * tr.m22() - tr.m12() * tr.m21()));

        for (const DrawPath& p : data.paths) {
            ++t.stats->paths;
            DevPath dp(tr, t);
            dp.addPath(p.path);
            if (p.mode != DrawMode::Stroke && p.brush.style() != BrushStyle::NoBrush) {
                fill(dp, p.brush.color(), p.path.fillRule() == PainterPath::FillRule::OddEvenFill, t);
            }
            if (p.mode != DrawMode::Fill) {
                stroke(dp, p.pen, penScale, t);
            }
        }

        for (const DrawPolygon& p : data.polygons) {
            ++t.stats->polygons;
            if (p.polygon.empty()) {
                continue;
            }
            const bool polyline = p.mode == PolygonMode::Polyline;
            DevPath dp(tr, t);
            dp.moveTo(p.polygon.front().x(), p.polygon.front().y());
            for (size_t i = 1; i < p.polygon.size(); ++i) {
                dp.lineTo(p.polygon.at(i).x(), p.polygon.at(i).y());
            }
            if (!polyline) {
                dp.lineTo(p.polygon.front().x(), p.polygon.front().y());
            }
            dp.finish();
            if (!polyline && st.brush.style() != BrushStyle::NoBrush) {
                fill(dp, st.brush.color(), p.mode == PolygonMode::OddEven, t);
            }
            stroke(dp, st.pen, penScale, t);
        }

        for (const DrawText& tx : data.texts) {
            DevPath dp(tr, t);
            m_text.outline(tx, st.font, dp, *t.stats);
            dp.finish();
            // Text is filled with the pen colour, as in Qt
            fill(dp, st.pen.color(), false, t);
        }

        t.stats->pixmaps += data.pixmaps.size();
    }
    for (const DrawData::Item& child : item.chilren) {
        renderItem(dd, child, t);
    }
}

void PageRasterizer::render(const DrawData& data, double scale, double originX, double originY,
                            uint8_t* rgb, int width, int height, int stride, RenderStats& stats, bool clear)
{
    for (int y = 0; clear && y < height; ++y) {
        std::memset(rgb + static_cast<ptrdiff_t>(y) * stride, 255, static_cast<size_t>(width) * 3);
    }
    Target t { rgb, width, height, stride, scale, originX, originY, &stats };
    renderItem(data, data.item, t);
}

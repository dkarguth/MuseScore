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

//! The palette: which cells it has, and how they are drawn (as MuseScore's
//! EngravingItemPreviewPainter does, into a small picture).

#include "addnotation.h"

#include <algorithm>
#include <cmath>
#include <map>

#include "draw/bufferedpaintprovider.h"
#include "draw/painter.h"
#include "modularity/ioc.h"

#include "engraving/compat/scoreaccess.h"
#include "engraving/dom/expression.h"
#include "engraving/dom/factory.h"
#include "engraving/dom/masterscore.h"
#include "engraving/dom/rehearsalmark.h"
#include "engraving/dom/segment.h"
#include "engraving/dom/spanner.h"
#include "engraving/dom/stafftext.h"
#include "engraving/dom/systemtext.h"
#include "engraving/dom/text.h"
#include "engraving/iengravingfontsprovider.h"
#include "engraving/infrastructure/localfileinfoprovider.h"
#include "engraving/rendering/isinglerenderer.h"
#include "engraving/rendering/paintoptions.h"
#include "engraving/style/defaultstyle.h"

#include "raster.h"

using namespace muse;
using namespace muse::draw;
using namespace mu::engraving;

namespace {
// A staff space, in pixels, as MuseScore's palettes (1.764 mm at 96 dpi)
const double STAFF_SPACE = 1.764 * 96.0 / 25.4;

//! How a section draws its cells
struct Look {
    double mag = 1.0;
    bool staff = false;     // on a staff
    double yOffset = 0.0;   // staff spaces
};

const std::map<std::string, Look>& looks()
{
    static const std::map<std::string, Look> map = {
        { "Clefs", { 0.75, true, 0.0 } }, { "Key Signatures", { 0.75, true, 0.0 } }, { "Time Signatures", { 0.75, true, 0.0 } },
        { "Barlines", { 0.75, true, 0.0 } }, { "Repeats and Jumps", { 0.75, false, 0.0 } }, { "Tempo", { 0.9, false, 0.0 } },
        { "Text", { 0.85, false, 0.0 } }, { "Noteheads", { 1.3, false, 0.0 } }, { "Layout", { 1.0, false, 0.0 } },
    };
    return map;
}

//! The score the cells' elements are made for, as EngravingModule sets it up
MasterScore* paletteScore()
{
    if (!gpaletteScore) {
        gpaletteScore = compat::ScoreAccess::createMasterScore(nullptr);
        gpaletteScore->setFileInfoProvider(std::make_shared<LocalFileInfoProvider>(""));
        gpaletteScore->setStyle(DefaultStyle::baseStyle());
        gpaletteScore->style().set(Sid::musicalTextFont, String(u"Leland Text"));
        auto fonts = modularity::globalIoc()->resolve<IEngravingFontsProvider>("engraving");
        IEngravingFontPtr font = fonts->fontByName("Leland");
        gpaletteScore->setEngravingFont(font);
        gpaletteScore->setNoteHeadWidth(font->width(SymId::noteheadBlack, gpaletteScore->style().spatium())
                                        / gpaletteScore->style().defaultSpatium());
    }
    return gpaletteScore;
}

//! A text cell: the kind of text in its own style
EngravingItem* makeSampleText(Score* score, const noqt::detail::NotationEntry& entry)
{
    std::string label = entry.label;
    label.erase(std::remove(label.begin(), label.end(), '&'), label.end());
    Segment* segment = score->dummy()->segment();
    TextBase* text = nullptr;
    switch (entry.text) {
    case TextStyleType::EXPRESSION: text = Factory::createExpression(segment);
        break;
    case TextStyleType::REHEARSAL_MARK: text = Factory::createRehearsalMark(segment);
        label = "B1";
        break;
    case TextStyleType::SYSTEM: text = Factory::createSystemText(segment);
        break;
    case TextStyleType::STAFF: text = Factory::createStaffText(segment);
        break;
    default: text = Factory::createText(score->dummy(), entry.text);
        break;
    }
    text->setXmlText(String::fromUtf8(label.c_str()));
    return text;
}

//! Shrinks (if needed) to fit the ink of a cell: the part of a wxh cell with ink, as coverage
void fill(const DrawData& data, double scale, const PointF& center, int width, int height, std::vector<uint8_t>& coverage)
{
    static PageRasterizer rasterizer;
    std::vector<uint8_t> rgb(static_cast<size_t>(width * height * 3));
    RenderStats stats;
    rasterizer.render(data, scale, center.x() - width / 2.0 / scale, center.y() - height / 2.0 / scale, rgb.data(), width, height,
                      width * 3, stats);
    for (size_t i = 0; i < coverage.size(); ++i) {
        // by luminance: a formatting mark in its own colour is drawn as ink too
        const int lum = (rgb[i * 3] * 77 + rgb[i * 3 + 1] * 150 + rgb[i * 3 + 2] * 29) >> 8;
        coverage[i] = static_cast<uint8_t>(255 - lum);
    }
}
}

const std::vector<noqt::PaletteSection>& noqt::paletteSections()
{
    static std::vector<PaletteSection> sections;
    if (!sections.empty()) {
        return sections;
    }
    std::vector<std::string> keys;
    for (int k = 1; k <= 7; ++k) {
        keys.push_back("key-" + std::to_string(k));
    }
    for (int k = -7; k <= 0; ++k) {
        keys.push_back("key-" + std::to_string(k));
    }
    sections = {
        { "Clefs", 42, 44, { "clef-treble", "clef-treble-8vb", "clef-bass" } },
        { "Key Signatures", 54, 44, keys },
        { "Time Signatures", 42, 38, { "time-2-4", "time-3-4", "time-4-4", "time-5-4", "time-6-4", "time-9-4", "time-3-8", "time-6-8",
                                       "time-9-8", "time-12-8", "time-common", "time-cut", "time-2-2", "time-3-2" } },
        { "Tempo", 88, 28, { "tempo-half", "tempo-quarter", "tempo-eighth", "tempo-half-dot", "tempo-quarter-dot", "tempo-eighth-dot",
                             "tempo-grave", "tempo-largo", "tempo-lento", "tempo-adagio", "tempo-andante", "tempo-moderato",
                             "tempo-allegretto", "tempo-allegro", "tempo-vivace", "tempo-presto", "tempo-rit", "tempo-rall",
                             "tempo-accel", "tempo-allarg", "tempo-a-tempo", "tempo-primo" } },
        { "Accidentals", 34, 34, { "accidental-flat", "accidental-natural", "accidental-sharp", "accidental-double-flat",
                                   "accidental-double-sharp", "parentheses" } },
        { "Dynamics", 50, 28, { "dynamic-ppp", "dynamic-pp", "dynamic-p", "dynamic-mp", "dynamic-mf", "dynamic-f", "dynamic-ff",
                                "dynamic-fff", "dynamic-fp", "dynamic-sf", "dynamic-sfz", "crescendo", "diminuendo", "crescendo-line",
                                "diminuendo-line" } },
        { "Articulations", 42, 28, { "articulation-slur", "accent", "staccato", "staccatissimo", "tenuto", "portato", "marcato",
                                     "accent-staccato", "marcato-staccato", "marcato-tenuto", "tenuto-accent", "stress", "unstress" } },
        { "Text", 96, 28, { "staff-text", "system-text", "expression", "tempo", "rehearsal-mark", "title", "subtitle", "composer",
                            "lyricist", "frame-text", "staff-text-line", "system-text-line" } },
        { "Repeats and Jumps", 96, 30, { "segno", "coda", "fine", "to-coda", "to-coda-symbol", "dc", "dc-al-fine", "dc-al-coda",
                                         "ds-al-coda", "ds-al-fine", "ds", "barline-start-repeat", "barline-end-repeat",
                                         "barline-end-start-repeat", "volta-1", "volta-2", "volta-2-open", "volta-3" } },
        { "Barlines", 48, 38, { "barline-normal", "barline-double", "barline-start-repeat", "barline-end-repeat",
                                "barline-end-start-repeat", "barline-dashed", "barline-final", "barline-dotted",
                                "barline-reverse-final", "barline-heavy", "barline-heavy-double", "barline-invisible" } },
        { "Layout", 42, 36, { "layout-system-break", "layout-page-break", "layout-section-break", "layout-no-break",
                              "layout-system-lock", "spacer-down", "spacer-up", "spacer-fixed", "vertical-frame", "horizontal-frame",
                              "text-frame", "layout-insert-measure" } },
        { "Breaths and Pauses", 42, 34, { "fermata", "fermata-short", "fermata-long", "breath-comma", "breath-tick", "caesura",
                                          "caesura-curved", "caesura-short", "caesura-thick" } },
        { "Grace Notes", 42, 36, { "grace-acciaccatura", "grace-appoggiatura", "grace-quarter", "grace-16th", "grace-32nd",
                                   "grace-eighth-after", "grace-16th-after", "grace-32nd-after" } },
        { "Noteheads", 38, 34, { "head-normal", "head-do", "head-re", "head-mi", "head-fa", "head-sol", "head-la", "head-ti",
                                 "head-cross", "head-diamond", "head-triangle-up", "head-slash", "parentheses" } },
        { "Beams", 38, 34, { "beam-auto", "beam-none", "beam-break-left", "beam-break-inner-8th", "beam-break-inner-16th",
                             "beam-join" } },
        { "Symbols", 38, 34, { "symbol-rest-z" } },
    };
    return sections;
}

void noqt::renderPaletteCell(const PaletteSection& section, const std::string& id, int width, int height, std::vector<uint8_t>& coverage)
{
    coverage.assign(static_cast<size_t>(width * height), 0);
    const detail::NotationEntry* entry = detail::findNotationEntry(id);
    if (!entry) {
        return;
    }
    auto icon = [&](uint32_t code) {
        const int box = std::min(width, height);
        std::vector<uint8_t> glyph;
        renderGlyph(resourcePath("src/framework/ui/data/MusescoreIcon.ttf"), code, std::min(24, box - 4), box, glyph);
        const int x0 = (width - box) / 2, y0 = (height - box) / 2;
        for (int y = 0; y < box; ++y) {
            std::copy_n(glyph.begin() + y * box, box, coverage.begin() + (y0 + y) * width + x0);
        }
    };
    if (entry->icon || id == "vertical-frame") {
        icon(entry->icon ? entry->icon : 0xEF6C);
        return;
    }

    MasterScore* score = paletteScore();
    const bool isText = !entry->make && !entry->preview;
    std::unique_ptr<EngravingItem> item(entry->preview ? entry->preview(score) : entry->make ? entry->make(score)
                                        : makeSampleText(score, *entry));
    if (!item) {
        return;
    }
    auto renderer = modularity::globalIoc()->resolve<rendering::ISingleRenderer>("engraving");
    renderer->layoutItem(item.get());

    const auto look = looks().find(section.name);
    Look l = look == looks().end() ? Look() : look->second;
    const double spatium = score->style().spatium();
    RectF box = item->ldata()->bbox();
    EngravingItem* drawn = item.get();
    if (item->isSpanner() && !toSpanner(item.get())->segmentsEmpty()) {
        drawn = toSpanner(item.get())->frontSegment();
        box = box.united(drawn->ldata()->bbox());
    }

    auto provider = std::make_shared<BufferedPaintProvider>();
    double scale = STAFF_SPACE * l.mag / spatium;
    PointF center = box.center();
    {
        Painter painter(provider, "cell");
        if (l.staff) {
            center.setY(2.0 * spatium);
            Pen pen(Color(150, 150, 150));
            pen.setWidthF(DefaultStyle::defaultStyle().styleS(Sid::staffLineWidth).val() * spatium);
            painter.setPen(pen);
            const double half = (width / 2.0 - 4.0) / scale;
            for (int i = 0; i < 5; ++i) {
                painter.drawLine(LineF(center.x() - half, i * spatium, center.x() + half, i * spatium));
            }
        } else {
            // smaller, if it wouldn't fit
            const double margin = isText ? 5.0 : 4.0;
            if (box.width() > 0 && box.height() > 0) {
                scale = std::min({ scale, (width - 2 * margin) / box.width(), (height - 2 * margin) / box.height() });
            }
        }
        painter.setPen(Color::BLACK);
        rendering::PaintOptions opt;
        drawn->scanElements([&](EngravingItem* e) {
            painter.save();
            painter.translate(e->pos());
            renderer->drawItem(e, &painter, opt);
            painter.restore();
        });
        painter.endDraw();
    }
    fill(*provider->drawData(), scale, center, width, height, coverage);
}

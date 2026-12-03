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

//! Style and page settings, score properties and style files for noqt::Document:
//! MuseScore's Format > Style, Page Settings, and Project Properties. Each setting is
//! a noqt::Property, as those of the selection are.

#include "documentimpl.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <functional>
#include <set>
#include <unordered_map>

#include "engraving/editing/editscoreproperties.h"
#include "engraving/editing/hymnaltools.h"
#include "engraving/editing/undo.h"
#include "engraving/style/defaultstyle.h"
#include "engraving/style/style.h"
#include "engraving/style/textstyle.h"
#include "engraving/types/typesconv.h"
#include "global/io/buffer.h"
#include "global/io/file.h"
#include "global/types/translatablestring.h"

using namespace muse;
using namespace muse::draw;
using namespace mu::engraving;

namespace {
using noqt::Property;
using Kind = Property::Kind;

enum class Piece { Whole, X, Y, Bold, Italic, Underline };

struct Choice {
    int value;
    const char* name;
};

//! One style value, or (Sid::NOSTYLE) something made from several: see `special`
struct Row {
    std::string section;
    std::string label;
    Sid sid = Sid::NOSTYLE;
    std::string special;
    Piece piece = Piece::Whole;
    std::vector<Choice> choices = {};
    std::string unit = {};       // "in", "mm", "%": converted from the style's unit; else by its type
};

using Values = std::unordered_map<Sid, PropertyValue>;

bool endsWith(const std::string& s, const char* end)
{
    const size_t n = std::strlen(end);
    return s.size() >= n && s.compare(s.size() - n, n, end) == 0;
}

const std::vector<Choice>& hAligns()
{
    static const std::vector<Choice> c = { { int(AlignH::LEFT), "Left" }, { int(AlignH::HCENTER), "Center" }, { int(AlignH::RIGHT), "Right" } };
    return c;
}

//! A style value, as a row for its type
Row row(const char* section, const char* label, Sid sid, std::vector<Choice> choices = {}, const char* unit = "")
{
    Row r;
    r.section = section;
    r.label = label;
    r.sid = sid;
    r.choices = std::move(choices);
    r.unit = unit;
    return r;
}

Row special(const char* section, const char* label, const char* id, std::vector<Choice> choices = {}, const char* unit = "")
{
    Row r;
    r.section = section;
    r.label = label;
    r.special = id;
    r.choices = std::move(choices);
    r.unit = unit;
    return r;
}

Row piece(Row r, Piece p)
{
    r.piece = p;
    return r;
}

//! "lyricsMinTopDistance" -> "Lyrics min top distance"
std::string readableName(Sid sid)
{
    const std::string name = MStyle::valueName(sid);
    std::string s;
    for (size_t i = 0; i < name.size(); ++i) {
        const char c = name[i];
        if (i == 0) {
            s += static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        } else if (std::isupper(static_cast<unsigned char>(c)) && !std::isupper(static_cast<unsigned char>(name[i - 1]))) {
            s += ' ';
            s += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        } else {
            s += c;
        }
    }
    return s;
}

//! The rows for any style value: several for a font style or a point
void addGeneric(std::vector<Row>& rows, const std::string& section, const std::string& label, Sid sid)
{
    const std::string name = MStyle::valueName(sid);
    const P_TYPE type = MStyle::valueType(sid);
    Row r;
    r.section = section;
    r.label = label;
    r.sid = sid;
    if (endsWith(name, "FontStyle") && type == P_TYPE::INT) {
        for (const auto& p : { std::make_pair(Piece::Bold, "Bold"), std::make_pair(Piece::Italic, "Italic"),
                               std::make_pair(Piece::Underline, "Underline") }) {
            r.label = label.empty() ? p.second : label + ": " + p.second;
            r.piece = p.first;
            rows.push_back(r);
        }
        return;
    }
    if (type == P_TYPE::POINT) {
        r.label = label + ", right";
        r.piece = Piece::X;
        rows.push_back(r);
        r.label = label + ", down";
        r.piece = Piece::Y;
        rows.push_back(r);
        return;
    }
    switch (type) {
    case P_TYPE::ALIGN:
    case P_TYPE::ALIGN_H: r.choices = hAligns();
        break;
    case P_TYPE::PLACEMENT_V: r.choices = { { 0, "Above" }, { 1, "Below" } };
        break;
    case P_TYPE::DIRECTION_V: r.choices = { { 0, "Automatic" }, { 1, "Up" }, { 2, "Down" } };
        break;
    case P_TYPE::TIE_PLACEMENT: r.choices = { { 0, "Automatic" }, { 1, "Inside" }, { 2, "Outside" } };
        break;
    case P_TYPE::INT:
        if (endsWith(name, "FrameType")) {
            r.choices = { { 0, "None" }, { 1, "Rectangle" }, { 2, "Circle" } };
        }
        break;
    case P_TYPE::BOOL:
    case P_TYPE::REAL:
    case P_TYPE::SPATIUM:
    case P_TYPE::STRING:
    case P_TYPE::COLOR:
        break;
    default:
        return; // types with no control here
    }
    rows.push_back(r);
}

struct StylePage {
    std::string name;
    std::vector<Row> rows;
};

std::vector<Choice> paperSizes()
{
    return { { 0, "Letter (8.5 x 11 in)" }, { 1, "Half letter (5.5 x 8.5 in)" }, { 2, "Hymnal (5.25 x 8.5 in)" }, { 3, "Legal (8.5 x 14 in)" },
             { 4, "A4" }, { 5, "A5" }, { 6, "Slide (7.11 x 4 in)" }, { 7, "Slide (5.333 x 4 in)" } };
}

const double PAPER[][2] = { { 8.5, 11 }, { 5.5, 8.5 }, { 5.25, 8.5 }, { 8.5, 14 }, { 210 / 25.4, 297 / 25.4 }, { 148 / 25.4, 210 / 25.4 },
                            { 7.11, 4 }, { 5.333, 4 } };

std::vector<Choice> musicFonts()
{
    return { { 0, "Leland" }, { 1, "Bravura" }, { 2, "Emmentaler" }, { 3, "Gonville" }, { 4, "MuseJazz" }, { 5, "Petaluma" },
             { 6, "Finale Maestro" }, { 7, "Finale Broadway" } };
}

// --- Even lines of lyrics as the odd ones ------------------------------------------------

//! The style values of odd and even lines of lyrics, in pairs (odd, even)
const std::vector<std::pair<Sid, Sid> >& lyricsLinePairs()
{
    static const std::vector<std::pair<Sid, Sid> > pairs = [] {
        std::vector<std::pair<Sid, Sid> > list;
        const TextStyle* odd = textStyle(TextStyleType::LYRICS_ODD);
        const TextStyle* even = textStyle(TextStyleType::LYRICS_EVEN);
        for (const TextStyleProperty& o : *odd) {
            for (const TextStyleProperty& e : *even) {
                if (o.type == e.type && o.sid != Sid::NOSTYLE && e.sid != Sid::NOSTYLE && o.sid != e.sid) {
                    list.emplace_back(o.sid, e.sid);
                    break;
                }
            }
        }
        return list;
    }();
    return pairs;
}

bool isEvenLyricsSid(Sid sid)
{
    for (const auto& p : lyricsLinePairs()) {
        if (p.second == sid) {
            return true;
        }
    }
    return false;
}

//! Scores whose even lines were set apart from the odd ones in this session (while
//! they are equal, they are otherwise taken to be the same)
std::set<const MasterScore*>& separateLyricsLines()
{
    static std::set<const MasterScore*> scores;
    return scores;
}

//! "Even lines same as odd lines": every even line style value as its odd one
bool lyricsLinesLinked(const MasterScore* score)
{
    if (separateLyricsLines().count(score)) {
        return false;
    }
    for (const auto& p : lyricsLinePairs()) {
        if (!(score->style().value(p.first) == score->style().value(p.second))) {
            return false;
        }
    }
    return true;
}

//! Changes to odd lines, made to even lines too while they are linked
void mirrorLyricsLines(const MasterScore* score, Values& values)
{
    if (!lyricsLinesLinked(score)) {
        return;
    }
    for (const auto& p : lyricsLinePairs()) {
        auto it = values.find(p.first);
        if (it != values.end()) {
            values[p.second] = it->second;
        }
    }
}

void addTextStyle(std::vector<StylePage>& pages, const char* title, std::initializer_list<std::pair<const char*, TextStyleType> > styles)
{
    StylePage page;
    page.name = title;
    if (std::string(title) == "Text: Lyrics") {
        page.rows.push_back(special("Even lines", "Same as odd lines", "lyrics-even-as-odd"));
    }
    for (const auto& style : styles) {
        const TextStyle* ts = textStyle(style.second);
        if (!ts) {
            continue;
        }
        for (const TextStyleProperty& p : *ts) {
            if (p.sid == Sid::NOSTYLE) {
                continue;
            }
            const char* label = nullptr;
            switch (p.type) {
            case TextStylePropertyType::FontFace: label = "Font";
                break;
            case TextStylePropertyType::FontSize: label = "Size";
                break;
            case TextStylePropertyType::LineSpacing: label = "Line spacing";
                break;
            case TextStylePropertyType::SizeSpatiumDependent: label = "Follow staff size";
                break;
            case TextStylePropertyType::FontStyle: label = "";
                break;
            case TextStylePropertyType::Color: label = "Color";
                break;
            case TextStylePropertyType::TextAlign: label = "Alignment";
                break;
            case TextStylePropertyType::Offset: label = "Offset";
                break;
            case TextStylePropertyType::FrameType: label = "Frame";
                break;
            default: break;
            }
            if (label) {
                addGeneric(page.rows, style.first, label, p.sid);
            }
        }
    }
    pages.push_back(page);
}

const std::vector<StylePage>& pages()
{
    static std::vector<StylePage> list;
    if (!list.empty()) {
        return list;
    }
    list = {
        { "Page", {
              special("Paper", "Paper", "paper", paperSizes()),
              special("Paper", "Orientation", "orientation", { { 0, "Portrait" }, { 1, "Landscape" } }),
              special("Paper", "Width", "page-width", {}, "in"),
              special("Paper", "Height", "page-height", {}, "in"),
              special("Margins", "Two sided", "two-sided"),
              special("Margins", "Top", "margin-top", {}, "in"),
              special("Margins", "Bottom", "margin-bottom", {}, "in"),
              special("Margins", "Left (inside)", "margin-left", {}, "in"),
              special("Margins", "Right (outside)", "margin-right", {}, "in"),
              special("Margins", "Top, even pages", "margin-even-top", {}, "in"),
              special("Margins", "Bottom, even pages", "margin-even-bottom", {}, "in"),
              special("Size", "Staff space", "spatium", {}, "mm"),
              special("Size", "First page number", "first-page"),
          } },
        { "Fonts", {
              special("Music", "Music font", "music-font", musicFonts()),
              special("Text", "All text", "all-text-fonts"),
          } },
        { "Systems", {
              row("Distances", "Between staves", Sid::staffDistance),
              row("Distances", "Within grand staff", Sid::akkoladeDistance),
              row("Distances", "Min. between systems", Sid::minSystemDistance),
              row("Distances", "Max. between systems", Sid::maxSystemDistance),
              row("Distances", "Above music", Sid::staffUpperBorder),
              row("Distances", "Below music", Sid::staffLowerBorder),
              row("Distances", "To header and footer", Sid::staffHeaderFooterPadding),
              row("Frames", "System to frame", Sid::systemFrameDistance),
              row("Frames", "Frame to system", Sid::frameSystemDistance),
              row("Frames", "To music above", Sid::paddingToNotationAbove),
              row("Frames", "To music below", Sid::paddingToNotationBelow),
              row("Fill the page", "Vertical justification", Sid::enableVerticalSpread),
              row("Fill the page", "System factor", Sid::spreadSystem),
              row("Fill the page", "Bracket factor", Sid::spreadSquareBracket),
              row("Fill the page", "Min. between systems", Sid::minSystemSpread),
              row("Fill the page", "Max. between systems", Sid::maxSystemSpread),
              row("Fill the page", "Min. between staves", Sid::minStaffSpread),
              row("Fill the page", "Max. between staves", Sid::maxStaffSpread),
              row("Fill the page", "Max. stretch of page", Sid::maxPageFillSpread),
              row("System breaks", "Only where set by hand", Sid::onlyManualSystemBreaks),
              row("System breaks", "Fill last system from", Sid::lastSystemFillLimit, {}, "%"),
              row("First system", "Indent", Sid::enableIndentationOnFirstSystem),
              row("First system", "Indentation", Sid::firstSystemIndentationValue),
              row("Empty staves", "Hide empty staves", Sid::hideEmptyStaves),
              row("Empty staves", "Not in the first system", Sid::dontHideStavesInFirstSystem),
              row("Brackets", "Bracket thickness", Sid::bracketWidth),
              row("Brackets", "Bracket distance", Sid::bracketDistance),
              row("Brackets", "Brace thickness", Sid::akkoladeWidth),
              row("Brackets", "Brace distance", Sid::akkoladeBarDistance),
          } },
        { "Measures", {
              row("Spacing", "Margin to barlines", Sid::barlineMargin),
              row("Spacing", "Note spacing", Sid::measureSpacing),
              row("Spacing", "Density", Sid::spacingDensity, {}, "%"),
              row("Spacing", "Min. measure width", Sid::minMeasureWidth),
              row("Spacing", "Min. note distance", Sid::minNoteDistance),
              row("Spacing", "Barline to note", Sid::barNoteDistance),
              row("Spacing", "Barline to accidental", Sid::barAccidentalDistance),
              row("Spacing", "Note to barline", Sid::noteBarDistance),
              row("Signatures", "Clef left margin", Sid::clefLeftMargin),
              row("Signatures", "Key left margin", Sid::keysigLeftMargin),
              row("Signatures", "Time left margin", Sid::timesigLeftMargin),
              row("Signatures", "Clef to key", Sid::clefKeyDistance),
              row("Signatures", "Clef to time", Sid::clefTimesigDistance),
              row("Signatures", "Key to time", Sid::keyTimesigDistance),
              row("Signatures", "To first note", Sid::systemHeaderDistance),
              row("Signatures", "Time to first note", Sid::systemHeaderTimeSigDistance),
              row("Signatures", "Courtesy clefs", Sid::genCourtesyClef),
              row("Signatures", "Courtesy keys", Sid::genCourtesyKeysig),
              row("Signatures", "Courtesy times", Sid::genCourtesyTimesig),
              row("Signatures", "Clef on every system", Sid::genClef),
              row("Signatures", "Key on every system", Sid::genKeysig),
              row("Measure numbers", "Show", Sid::showMeasureNumber),
              row("Measure numbers", "Number measure 1", Sid::showMeasureNumberOne),
              row("Measure numbers", "Only on new systems", Sid::measureNumberSystem),
              row("Measure numbers", "Every", Sid::measureNumberInterval),
              row("Rests", "Multimeasure rests", Sid::createMultiMeasureRests),
          } },
        { "Barlines", {
              row("", "At start of one staff", Sid::startBarlineSingle),
              row("", "At start of systems", Sid::startBarlineMultiple),
              row("", "Open after partial measure at system end", Sid::openBarlineAfterPartialMeasureAtSystemEnd),
              row("", "Thickness", Sid::barWidth),
              row("", "Thick barline", Sid::endBarWidth),
              row("", "Thick barline distance", Sid::endBarDistance),
              row("", "Double thickness", Sid::doubleBarWidth),
              row("", "Double distance", Sid::doubleBarDistance),
              row("", "Repeat dots distance", Sid::repeatBarlineDotSeparation),
              row("", "Repeat wings", Sid::repeatBarTips),
              row("", "Mask for text", Sid::maskBarlinesForText),
          } },
        { "Notes", {
              row("Stems", "Direction by voice", Sid::stemDirectionByVoice),
              row("Stems", "Length", Sid::stemLength),
              row("Stems", "Shortest", Sid::shortestStem),
              row("Stems", "Shorten outside staff", Sid::shortenStem),
              row("Stems", "Thickness", Sid::stemWidth),
              row("Stems", "Straight flags", Sid::useStraightNoteFlags),
              row("Heads", "Share unison heads", Sid::combineVoice),
              row("Heads", "Cue size", Sid::smallNoteMag, {}, "%"),
              row("Heads", "Staff line thickness", Sid::staffLineWidth),
              row("Heads", "Ledger line thickness", Sid::ledgerLineWidth),
              row("Heads", "Ledger line length", Sid::ledgerLineLength),
              row("Beams", "Thickness", Sid::beamWidth),
              row("Beams", "Wide spacing", Sid::useWideBeams),
              row("Beams", "Flat", Sid::beamNoSlope),
              row("Accidentals", "Between accidentals", Sid::accidentalDistance),
              row("Accidentals", "To note", Sid::accidentalNoteDistance),
              row("Dots", "Size", Sid::dotMag, {}, "%"),
              row("Dots", "Note to dot", Sid::dotNoteDistance),
              row("Dots", "Dot to dot", Sid::dotDotDistance),
              row("Articulations", "Size", Sid::articulationMag, {}, "%"),
              row("Articulations", "To note", Sid::propertyDistanceHead),
              row("Articulations", "To stem", Sid::propertyDistanceStem),
              row("Fermatas", "Min. distance", Sid::fermataMinDistance),
          } },
        { "Slurs and Ties", {
              row("Slurs", "End thickness", Sid::slurEndWidth),
              row("Slurs", "Middle thickness", Sid::slurMidWidth),
              row("Slurs", "Dotted thickness", Sid::slurDottedWidth),
              row("Slurs", "Min. distance", Sid::slurMinDistance),
              row("Ties", "End thickness", Sid::tieEndWidth),
              row("Ties", "Middle thickness", Sid::tieMidWidth),
              row("Ties", "Min. distance", Sid::tieMinDistance),
              row("Ties", "Single notes", Sid::tiePlacementSingleNote, { { 0, "Automatic" }, { 1, "Inside" }, { 2, "Outside" } }),
              row("Ties", "Chords", Sid::tiePlacementChord, { { 0, "Automatic" }, { 1, "Inside" }, { 2, "Outside" } }),
          } },
        { "Lyrics", {
              row("Position", "Placement", Sid::lyricsPlacement, { { 0, "Above" }, { 1, "Below" } }),
              row("Position", "New lyrics between the staves", Sid::lyricsBetweenStaves),
              row("Position", "Center between the staves", Sid::lyricsCenterBetweenStaves),
              row("Position", "Line up across the staves", Sid::lyricsAlignBetweenStaves),
              piece(row("Position", "Below staff", Sid::lyricsPosBelow), Piece::Y),
              piece(row("Position", "Above staff", Sid::lyricsPosAbove), Piece::Y),
              row("Position", "Min. top distance", Sid::lyricsMinTopDistance),
              row("Position", "Min. bottom distance", Sid::lyricsMinBottomDistance),
              row("Position", "Line height", Sid::lyricsLineHeight, {}, "%"),
              row("Position", "Lines per verse", Sid::lyricsLinesPerVerse),
              row("Position", "Verse numbers left", Sid::lyricsAlignVerseNumber),
              row("Spacing", "Min. distance", Sid::lyricsMinDistance),
              row("Spacing", "Avoid barlines", Sid::lyricsAvoidBarlines),
              row("Even out space between words", "Even out", Sid::lyricsJustifyWords),
              row("Even out space between words", "Max. shift", Sid::lyricsJustifyMaxShift),
              row("Even out space between words", "Min. word gap", Sid::lyricsJustifyMinWordGap),
              row("Even out space between words", "Max. word gap", Sid::lyricsJustifyMaxWordGap),
              row("Crowded lyrics", "Font", Sid::lyricsCrowdedFontFace),
              row("Crowded lyrics", "Closer than min. +", Sid::lyricsCrowdedGap),
              row("Hyphens", "Always show", Sid::lyricsDashForce),
              row("Hyphens", "Min. length", Sid::lyricsDashMinLength),
              row("Hyphens", "Max. length", Sid::lyricsDashMaxLength),
              row("Hyphens", "Max. distance", Sid::lyricsDashMaxDistance),
              row("Hyphens", "Thickness", Sid::lyricsDashLineThickness),
              row("Hyphens", "Space around", Sid::lyricsDashPad),
              row("Hyphens", "Height", Sid::lyricsDashYposRatio),
              row("Hyphens", "Half gaps at ends", Sid::lyricsDashFirstAndLastGapAreHalf),
              row("Hyphens", "At start of system", Sid::lyricsShowDashIfSyllableOnFirstNote),
              row("Hyphens", "Limit number", Sid::lyricsLimitDashCount),
              row("Hyphens", "Max. number", Sid::lyricsMaxDashCount),
              row("Hyphens", "Center hyphenated", Sid::lyricsCenterDashedSyllables),
              row("Extension dots", "Diameter", Sid::lyricsMelismaDotDiameter),
              row("Extension dots", "Spacing", Sid::lyricsMelismaDotSpacing),
              row("Extension dots", "Space before", Sid::lyricsMelismaPad),
              row("Extension dots", "Min. length", Sid::lyricsMelismaMinLength),
              row("Extension dots", "Always show", Sid::lyricsMelismaForce),
          } },
        { "Header and Footer", {
              row("Header", "Show", Sid::showHeader),
              row("Header", "On first page", Sid::headerFirstPage),
              row("Header", "Differ on odd/even", Sid::headerOddEven),
              row("Header", "Odd: left", Sid::oddHeaderL),
              row("Header", "Odd: center", Sid::oddHeaderC),
              row("Header", "Odd: right", Sid::oddHeaderR),
              row("Header", "Even: left", Sid::evenHeaderL),
              row("Header", "Even: center", Sid::evenHeaderC),
              row("Header", "Even: right", Sid::evenHeaderR),
              row("Footer", "Show", Sid::showFooter),
              row("Footer", "On first page", Sid::footerFirstPage),
              row("Footer", "Differ on odd/even", Sid::footerOddEven),
              row("Footer", "Odd: left", Sid::oddFooterL),
              row("Footer", "Odd: center", Sid::oddFooterC),
              row("Footer", "Odd: right", Sid::oddFooterR),
              row("Footer", "Even: left", Sid::evenFooterL),
              row("Footer", "Even: center", Sid::evenFooterC),
              row("Footer", "Even: right", Sid::evenFooterR),
              row("Page numbers", "Show", Sid::showPageNumber),
              row("Page numbers", "On first page", Sid::showPageNumberOne),
              row("Page numbers", "Differ on odd/even", Sid::pageNumberOddEven),
          } },
    };
    addTextStyle(list, "Text: Lyrics", { { "Lyrics, odd lines", TextStyleType::LYRICS_ODD }, { "Lyrics, even lines", TextStyleType::LYRICS_EVEN } });
    addTextStyle(list, "Text: Titles", { { "Title", TextStyleType::TITLE }, { "Subtitle", TextStyleType::SUBTITLE },
                                         { "Composer", TextStyleType::COMPOSER }, { "Lyricist", TextStyleType::LYRICIST },
                                         { "Translator", TextStyleType::TRANSLATOR } });
    addTextStyle(list, "Text: Marks", { { "Staff text", TextStyleType::STAFF }, { "System text", TextStyleType::SYSTEM },
                                        { "Tempo", TextStyleType::TEMPO }, { "Expression", TextStyleType::EXPRESSION },
                                        { "Repeat, left (Segno)", TextStyleType::REPEAT_LEFT },
                                        { "Repeat, right (Fine, D.S.)", TextStyleType::REPEAT_RIGHT },
                                        { "Measure number", TextStyleType::MEASURE_NUMBER } });
    addTextStyle(list, "Text: Header and Footer", { { "Header", TextStyleType::HEADER }, { "Footer", TextStyleType::FOOTER },
                                                    { "Copyright", TextStyleType::COPYRIGHT }, { "Page number", TextStyleType::PAGE_NUMBER } });
    return list;
}

std::string pieceName(Piece p)
{
    switch (p) {
    case Piece::X: return ":x";
    case Piece::Y: return ":y";
    case Piece::Bold: return ":bold";
    case Piece::Italic: return ":italic";
    case Piece::Underline: return ":underline";
    default: break;
    }
    return std::string();
}

std::string idOf(const Row& r)
{
    return r.special.empty() ? std::string(MStyle::valueName(r.sid)) + pieceName(r.piece) : "*" + r.special;
}

int fontBit(Piece p)
{
    return static_cast<int>(p == Piece::Bold ? FontStyle::Bold : p == Piece::Italic ? FontStyle::Italic : FontStyle::Underline);
}

bool isFontSid(Sid sid)
{
    return MStyle::valueType(sid) == P_TYPE::STRING && endsWith(MStyle::valueName(sid), "FontFace");
}

//! A text font, for "All text" (not the crowded lyrics font: that one is empty when unused)
bool isTextFontSid(Sid sid)
{
    return sid != Sid::lyricsCrowdedFontFace && isFontSid(sid);
}

// --- The page: values made from several styles -------------------------------------

struct PageGeometry {
    double width, height, left, right, top, bottom, evenTop, evenBottom;
    bool twoSided;

    explicit PageGeometry(const MStyle& s)
        : width(s.styleD(Sid::pageWidth)), height(s.styleD(Sid::pageHeight)), left(s.styleD(Sid::pageOddLeftMargin)),
        right(width - s.styleD(Sid::pagePrintableWidth) - left), top(s.styleD(Sid::pageOddTopMargin)),
        bottom(s.styleD(Sid::pageOddBottomMargin)), evenTop(s.styleD(Sid::pageEvenTopMargin)),
        evenBottom(s.styleD(Sid::pageEvenBottomMargin)), twoSided(s.styleB(Sid::pageTwosided)) {}

    void addTo(Values& v) const
    {
        // as MuseScore's Page Settings: even pages mirror odd ones if two-sided
        v[Sid::pageWidth] = width;
        v[Sid::pageHeight] = height;
        v[Sid::pagePrintableWidth] = std::max(0.5, width - left - right);
        v[Sid::pageOddLeftMargin] = left;
        v[Sid::pageEvenLeftMargin] = twoSided ? right : left;
        v[Sid::pageOddTopMargin] = top;
        v[Sid::pageOddBottomMargin] = bottom;
        v[Sid::pageEvenTopMargin] = twoSided ? evenTop : top;
        v[Sid::pageEvenBottomMargin] = twoSided ? evenBottom : bottom;
        v[Sid::pageTwosided] = twoSided;
    }
};

double* pageLength(PageGeometry& g, const std::string& id)
{
    if (id == "page-width") {
        return &g.width;
    } else if (id == "page-height") {
        return &g.height;
    } else if (id == "margin-top") {
        return &g.top;
    } else if (id == "margin-bottom") {
        return &g.bottom;
    } else if (id == "margin-left") {
        return &g.left;
    } else if (id == "margin-right") {
        return &g.right;
    } else if (id == "margin-even-top") {
        return &g.evenTop;
    } else if (id == "margin-even-bottom") {
        return &g.evenBottom;
    }
    return nullptr;
}

bool isDefaultValue(const MStyle& style, Sid sid)
{
    return style.value(sid) == DefaultStyle::defaultStyle().value(sid);
}

double factorOf(const Row& r)
{
    return r.unit == "%" ? 100.0 : 1.0;
}

//! A row's value as a property; false if there is nothing to show (now)
bool toProperty(const MasterScore* score, const Row& r, Property& p)
{
    const MStyle& style = score->style();
    p.id = idOf(r);
    p.section = r.section;
    p.label = r.label;
    for (const Choice& c : r.choices) {
        p.choices.push_back(c.name);
    }
    auto choose = [&](int value) {
        p.kind = Kind::Choice;
        p.choice = -1;
        for (size_t i = 0; i < r.choices.size(); ++i) {
            if (r.choices[i].value == value) {
                p.choice = static_cast<int>(i);
            }
        }
    };
    auto number = [&](double value, double min, double max, double step, int decimals, const std::string& unit) {
        p.kind = Kind::Number;
        p.number = value;
        p.min = min;
        p.max = max;
        p.step = step;
        p.decimals = decimals;
        p.unit = unit;
    };

    // (even lines of lyrics as the odd ones: theirs aren't shown)
    if (r.special.empty() && (isEvenLyricsSid(r.sid) || r.section == "Lyrics, even lines") && lyricsLinesLinked(score)) {
        return false;
    }
    if (!r.special.empty()) {
        PageGeometry g(style);
        const std::string& id = r.special;
        if (double* length = pageLength(g, id)) {
            if (!g.twoSided && (id == "margin-even-top" || id == "margin-even-bottom")) {
                return false;
            }
            number(*length, 0, 100, id == "page-width" || id == "page-height" ? 0.25 : 0.05, 3, "in");
        } else if (id == "paper") {
            const double w = std::min(g.width, g.height), h = std::max(g.width, g.height);
            int paper = -1;
            for (size_t i = 0; i < sizeof(PAPER) / sizeof(PAPER[0]); ++i) {
                if (std::fabs(std::min(PAPER[i][0], PAPER[i][1]) - w) < 0.011 && std::fabs(std::max(PAPER[i][0], PAPER[i][1]) - h) < 0.011) {
                    paper = static_cast<int>(i);
                }
            }
            choose(paper);
        } else if (id == "orientation") {
            choose(g.width > g.height ? 1 : 0);
        } else if (id == "lyrics-even-as-odd") {
            p.kind = Kind::Toggle;
            p.on = lyricsLinesLinked(score);
            p.isDefault = p.on;
        } else if (id == "two-sided") {
            p.kind = Kind::Toggle;
            p.on = g.twoSided;
        } else if (id == "spatium") {
            number(style.spatium() / DPMM, 0.5, 10, 0.02, 4, "mm");
            p.isDefault = isDefaultValue(style, Sid::spatium);
        } else if (id == "first-page") {
            number(score->pageNumberOffset() + 1, -999, 9999, 1, 0, "");
            p.isDefault = score->pageNumberOffset() == 0;
        } else if (id == "music-font") {
            p.kind = Kind::Choice;
            p.choice = -1;
            const std::string font = style.styleSt(Sid::musicalSymbolFont).toStdString();
            for (size_t i = 0; i < p.choices.size(); ++i) {
                if (p.choices[i] == font) {
                    p.choice = static_cast<int>(i);
                }
            }
            p.isDefault = isDefaultValue(style, Sid::musicalSymbolFont);
        } else if (id == "all-text-fonts") {
            p.kind = Kind::Font;
            bool first = true;
            for (int i = 0; i < static_cast<int>(Sid::STYLES); ++i) {
                const Sid sid = static_cast<Sid>(i);
                if (!isTextFontSid(sid)) {
                    continue;
                }
                const std::string font = style.styleSt(sid).toStdString();
                if (first) {
                    p.text = font;
                    first = false;
                } else if (p.text != font) {
                    p.mixed = true;
                }
                p.isDefault = p.isDefault && isDefaultValue(style, sid);
            }
        }
        return true;
    }

    const PropertyValue& v = style.value(r.sid);
    p.isDefault = isDefaultValue(style, r.sid);
    if (r.piece == Piece::Bold || r.piece == Piece::Italic || r.piece == Piece::Underline) {
        p.kind = Kind::Toggle;
        p.on = (v.toInt() & fontBit(r.piece)) != 0;
        p.isDefault = p.on == ((DefaultStyle::defaultStyle().value(r.sid).toInt() & fontBit(r.piece)) != 0);
        return true;
    }
    switch (MStyle::valueType(r.sid)) {
    case P_TYPE::BOOL:
        p.kind = Kind::Toggle;
        p.on = v.toBool();
        return true;
    case P_TYPE::SPATIUM:
        number(v.value<Spatium>().val(), -500, 500, 0.1, 3, "sp");
        return true;
    case P_TYPE::REAL:
        if (endsWith(MStyle::valueName(r.sid), "FontSize")) {
            number(v.toReal(), 1, 200, 0.5, 2, "pt");
        } else {
            number(v.toReal() * factorOf(r), -10000, 10000, r.unit == "%" ? 5 : 0.1, r.unit == "%" ? 1 : 4, r.unit);
        }
        return true;
    case P_TYPE::INT:
        if (r.choices.empty()) {
            number(v.toInt(), -10000, 10000, 1, 0, "");
        } else {
            choose(v.toInt());
        }
        return true;
    case P_TYPE::POINT: {
        const PointF pt = v.value<PointF>();
        number(r.piece == Piece::X ? pt.x() : pt.y(), -500, 500, 0.1, 3, "");
        const PointF def = DefaultStyle::defaultStyle().value(r.sid).value<PointF>();
        p.isDefault = std::fabs(p.number - (r.piece == Piece::X ? def.x() : def.y())) < 1e-6;
        return true;
    }
    case P_TYPE::ALIGN:
        choose(static_cast<int>(v.value<Align>().horizontal));
        return true;
    case P_TYPE::ALIGN_H:
    case P_TYPE::PLACEMENT_V:
    case P_TYPE::DIRECTION_V:
    case P_TYPE::TIE_PLACEMENT:
        choose(v.toInt());
        return true;
    case P_TYPE::STRING:
        p.kind = isFontSid(r.sid) ? Kind::Font : Kind::Text;
        p.text = v.value<String>().toStdString();
        return true;
    case P_TYPE::COLOR:
        p.kind = Kind::Colour;
        p.text = v.value<Color>().toString();
        return true;
    default:
        break;
    }
    return false;
}

//! The style values that give a row a property's value
Values fromProperty(const MasterScore* score, const Row& r, const Property& p)
{
    const MStyle& style = score->style();
    Values values;
    const int choice = p.choice >= 0 && p.choice < static_cast<int>(r.choices.size()) ? r.choices[static_cast<size_t>(p.choice)].value : -1;

    if (!r.special.empty()) {
        PageGeometry g(style);
        const std::string& id = r.special;
        if (double* length = pageLength(g, id)) {
            *length = std::max(p.number, id == "page-width" || id == "page-height" ? 1.0 : 0.0);
            g.addTo(values);
        } else if (id == "paper" && choice >= 0) {
            double w = PAPER[choice][0], h = PAPER[choice][1];
            const bool slide = w > h;
            if (!slide && g.width > g.height) {
                std::swap(w, h); // as it lies now
            }
            g.width = w;
            g.height = h;
            g.addTo(values);
        } else if (id == "orientation" && choice >= 0) {
            if ((choice == 1) != (g.width > g.height)) {
                std::swap(g.width, g.height);
                g.addTo(values);
            }
        } else if (id == "two-sided") {
            g.twoSided = p.on;
            g.addTo(values);
        } else if (id == "spatium") {
            values[Sid::spatium] = std::min(std::max(p.number, p.min), p.max) * DPMM;
        } else if (id == "music-font" && p.choice >= 0) {
            const std::string font = r.choices[static_cast<size_t>(p.choice)].name;
            values[Sid::musicalSymbolFont] = String::fromStdString(font);
            values[Sid::musicalTextFont] = String::fromStdString(font + " Text");
        } else if (id == "all-text-fonts") {
            for (int i = 0; i < static_cast<int>(Sid::STYLES); ++i) {
                const Sid sid = static_cast<Sid>(i);
                if (isTextFontSid(sid)) {
                    values[sid] = String::fromUtf8(p.text.c_str());
                }
            }
        }
        return values;
    }

    const PropertyValue& old = style.value(r.sid);
    if (r.piece == Piece::Bold || r.piece == Piece::Italic || r.piece == Piece::Underline) {
        const int bits = std::max(0, old.toInt());
        values[r.sid] = p.on ? bits | fontBit(r.piece) : bits & ~fontBit(r.piece);
        return values;
    }
    const double n = std::min(std::max(p.number, p.min), p.max);
    switch (MStyle::valueType(r.sid)) {
    case P_TYPE::BOOL: values[r.sid] = p.on;
        break;
    case P_TYPE::SPATIUM: values[r.sid] = Spatium(n);
        break;
    case P_TYPE::REAL: values[r.sid] = n / factorOf(r);
        break;
    case P_TYPE::INT:
        if (r.choices.empty()) {
            values[r.sid] = static_cast<int>(std::lround(n));
        } else if (choice != -1) {
            values[r.sid] = choice;
        }
        break;
    case P_TYPE::POINT: {
        PointF pt = old.value<PointF>();
        (r.piece == Piece::X ? pt.rx() : pt.ry()) = n;
        values[r.sid] = pt;
        break;
    }
    case P_TYPE::ALIGN: {
        Align a = old.value<Align>();
        a.horizontal = static_cast<AlignH>(choice);
        values[r.sid] = a;
        break;
    }
    case P_TYPE::ALIGN_H: values[r.sid] = static_cast<AlignH>(choice);
        break;
    case P_TYPE::PLACEMENT_V: values[r.sid] = static_cast<PlacementV>(choice);
        break;
    case P_TYPE::DIRECTION_V: values[r.sid] = static_cast<DirectionV>(choice);
        break;
    case P_TYPE::TIE_PLACEMENT: values[r.sid] = static_cast<TiePlacement>(choice);
        break;
    case P_TYPE::STRING: values[r.sid] = String::fromUtf8(p.text.c_str());
        break;
    case P_TYPE::COLOR: values[r.sid] = PropertyValue::fromValue(Color(p.text.c_str()));
        break;
    default: break;
    }
    return values;
}

const Row* findRow(const std::string& id, Row& made)
{
    for (const StylePage& page : pages()) {
        for (const Row& r : page.rows) {
            if (idOf(r) == id) {
                return &r;
            }
        }
    }
    // found by a search: any style value
    for (int i = 0; i < static_cast<int>(Sid::STYLES); ++i) {
        std::vector<Row> rows;
        addGeneric(rows, std::string(), readableName(static_cast<Sid>(i)), static_cast<Sid>(i));
        for (const Row& r : rows) {
            if (idOf(r) == id) {
                made = r;
                return &made;
            }
        }
    }
    return nullptr;
}

std::string lower(std::string s)
{
    for (char& c : s) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return s;
}

//! Settings that are about instruments this editor is not for
bool outOfScope(const std::string& name)
{
    for (const char* word : { "chord", "harmony", "fret", "tab", "figuredBass", "guitar", "bend", "pedal", "harp", "capo", "dive", "string",
                              "barre", "nashville", "romanNumeral", "palmMute", "letRing", "vibrato", "tremoloBar", "ottava", "dummy",
                              "fingering", "lhTapping", "rhTapping", "sticking", "ornament", "trill", "gliss", "arpeggio", "mmRest",
                              "whammy", "hammerOn", "pullOff", "diagram", "kerning" }) {
        if (name.find(word) == 0) {
            return true;
        }
    }
    return false;
}
}

std::vector<std::string> noqt::stylePages()
{
    std::vector<std::string> names;
    for (const StylePage& p : pages()) {
        names.push_back(p.name);
    }
    return names;
}

std::vector<noqt::Property> noqt::Document::styleProperties(const std::string& pageName) const
{
    std::vector<Property> result;
    for (const StylePage& page : pages()) {
        if (page.name != pageName) {
            continue;
        }
        for (const Row& r : page.rows) {
            Property p;
            if (toProperty(m->score, r, p)) {
                result.push_back(p);
            }
        }
    }
    return result;
}

std::vector<noqt::Property> noqt::Document::searchStyles(const std::string& words, size_t limit) const
{
    std::vector<Property> result;
    std::vector<std::string> wanted;
    std::string word;
    for (char c : lower(words) + " ") {
        if (c != ' ') {
            word += c;
        } else if (!word.empty()) {
            wanted.push_back(word);
            word.clear();
        }
    }
    if (wanted.empty()) {
        return result;
    }
    auto matches = [&wanted](const std::string& text) {
        const std::string t = lower(text);
        return std::all_of(wanted.begin(), wanted.end(), [&t](const std::string& w) { return t.find(w) != std::string::npos; });
    };
    std::set<std::string> have;
    auto add = [&](const Row& r, const std::string& section) {
        Property p;
        if (result.size() < limit && have.insert(idOf(r)).second && toProperty(m->score, r, p)) {
            p.section = section;
            result.push_back(p);
        }
    };
    for (const StylePage& page : pages()) {
        for (const Row& r : page.rows) {
            if (matches(page.name + " " + r.section + " " + r.label)) {
                add(r, page.name + (r.section.empty() ? std::string() : ": " + r.section));
            }
        }
    }
    for (int i = 0; i < static_cast<int>(Sid::STYLES); ++i) {
        const Sid sid = static_cast<Sid>(i);
        const std::string name = MStyle::valueName(sid);
        if (outOfScope(name) || name.empty()) {
            continue;
        }
        const std::string readable = readableName(sid);
        if (matches(readable) || matches(name)) {
            std::vector<Row> rows;
            addGeneric(rows, std::string(), readable, sid);
            for (const Row& r : rows) {
                add(r, "Other settings");
            }
        }
    }
    return result;
}

bool noqt::Document::setStyleProperty(const Property& p)
{
    m->endEditText();
    Row made;
    const Row* r = findRow(p.id, made);
    if (!r) {
        return false;
    }
    MasterScore* score = m->score;
    const bool own = !score->undoStack()->hasActiveCommand();
    if (own) {
        score->startCmd(TranslatableString("undoableAction", "Edit style"));
    }
    if (r->special == "lyrics-even-as-odd") {
        // on: the even lines become as the odd ones; off: they are set apart (and shown)
        Values values;
        if (p.on) {
            separateLyricsLines().erase(score);
            for (const auto& pair : lyricsLinePairs()) {
                if (!(score->style().value(pair.second) == score->style().value(pair.first))) {
                    values[pair.second] = score->style().value(pair.first);
                }
            }
        } else {
            separateLyricsLines().insert(score);
        }
        if (!values.empty()) {
            score->undoChangeStyleValues(std::move(values));
        }
        m->styleChanged(own);
        return true;
    }
    if (r->special == "first-page") {
        score->undoChangePageNumberOffset(static_cast<int>(std::lround(p.number)) - 1);
    } else {
        Values values = fromProperty(score, *r, p);
        mirrorLyricsLines(score, values);
        for (auto it = values.begin(); it != values.end();) {
            it = score->style().value(it->first) == it->second ? values.erase(it) : std::next(it);
        }
        if (!values.empty()) {
            score->undoChangeStyleValues(std::move(values));
        }
    }
    m->styleChanged(own);
    return true;
}

bool noqt::Document::resetStyleProperty(const std::string& id)
{
    m->endEditText();
    Row made;
    const Row* r = findRow(id, made);
    if (!r) {
        return false;
    }
    MasterScore* score = m->score;
    const MStyle& def = DefaultStyle::defaultStyle();
    const bool own = !score->undoStack()->hasActiveCommand();
    if (own) {
        score->startCmd(TranslatableString("undoableAction", "Reset style"));
    }
    if (r->special == "first-page") {
        score->undoChangePageNumberOffset(0);
    } else {
        Values values;
        if (r->special == "spatium") {
            values[Sid::spatium] = def.value(Sid::spatium);
        } else if (r->special == "music-font") {
            values[Sid::musicalSymbolFont] = def.value(Sid::musicalSymbolFont);
            values[Sid::musicalTextFont] = def.value(Sid::musicalTextFont);
        } else if (r->special == "all-text-fonts") {
            for (int i = 0; i < static_cast<int>(Sid::STYLES); ++i) {
                if (isTextFontSid(static_cast<Sid>(i))) {
                    values[static_cast<Sid>(i)] = def.value(static_cast<Sid>(i));
                }
            }
        } else if (r->piece != Piece::Whole) {
            Property p;
            toProperty(score, *r, p);
            const PropertyValue& d = def.value(r->sid);
            if (r->piece == Piece::X || r->piece == Piece::Y) {
                p.number = r->piece == Piece::X ? d.value<PointF>().x() : d.value<PointF>().y();
            } else {
                p.on = (d.toInt() & fontBit(r->piece)) != 0;
            }
            values = fromProperty(score, *r, p);
        } else if (r->special.empty()) {
            values[r->sid] = def.value(r->sid);
        }
        mirrorLyricsLines(score, values);
        if (!values.empty()) {
            score->undoChangeStyleValues(std::move(values));
        }
    }
    m->styleChanged(own);
    return true;
}

void noqt::Document::Impl::styleChanged(bool endCommand)
{
    score->setLayoutAll();
    if (endCommand) {
        score->endCmd();
    } else {
        score->update(); // shown while the dialog is open
    }
    repaint();
}

void noqt::Document::beginStyleEdit()
{
    m->endEditText();
    m->score->startCmd(TranslatableString("undoableAction", "Edit style"));
}

void noqt::Document::endStyleEdit(bool keep)
{
    if (!m->score->undoStack()->hasActiveCommand()) {
        return;
    }
    if (!keep) {
        m->score->setLayoutAll();
    }
    m->score->endCmd(!keep);
    if (!keep) {
        m->score->setLayoutAll();
        m->score->update();
    }
    m->repaint();
}

bool noqt::Document::loadStyle(const std::string& path, std::string& error)
{
    m->endEditText();
    io::File file { io::path_t(path) };
    m->score->startCmd(TranslatableString("undoableAction", "Load style"));
    const bool ok = m->score->loadStyle(file, /*ign*/ true);
    m->score->setLayoutAll();
    m->score->endCmd(!ok);
    if (!ok) {
        error = "not a style file this version can read";
        return false;
    }
    m->repaint();
    return true;
}

bool noqt::Document::saveStyle(const std::string& path, std::string& error) const
{
    ByteArray data;
    io::Buffer buffer(&data);
    buffer.open(io::IODevice::WriteOnly);
    if (!m->score->style().write(&buffer)) {
        error = "can't write the style";
        return false;
    }
    const Ret ret = io::File::writeFile(io::path_t(path), buffer.data());
    if (!ret) {
        error = ret.toString();
    }
    return bool(ret);
}

// --- Score properties ----------------------------------------------------------------

namespace {
struct Meta {
    const char* tag;
    const char* label;
};

const Meta METAS[] = { { "workTitle", "Title" }, { "subtitle", "Subtitle" }, { "composer", "Composer" }, { "lyricist", "Lyricist" },
                       { "arranger", "Arranger" }, { "translator", "Translator" }, { "copyright", "Copyright" },
                       { "workNumber", "Work number" }, { "movementTitle", "Movement title" }, { "movementNumber", "Movement number" },
                       { "source", "Source" }, { "creationDate", "Creation date" } };
}

std::vector<noqt::Property> noqt::Document::scoreProperties() const
{
    std::vector<Property> result;
    for (const Meta& meta : METAS) {
        Property p;
        p.id = meta.tag;
        p.label = meta.label;
        p.kind = Kind::Text;
        p.text = m->score->metaTag(String::fromUtf8(meta.tag)).toStdString();
        result.push_back(p);
    }
    return result;
}

bool noqt::Document::setScoreProperties(const std::vector<Property>& properties, bool fillTitleFrame)
{
    m->endEditText();
    MasterScore* score = m->score;
    std::map<String, String> tags = score->metaTags();
    for (const Property& p : properties) {
        tags[String::fromUtf8(p.id.c_str())] = String::fromUtf8(p.text.c_str());
    }
    score->startCmd(TranslatableString("undoableAction", "Edit score properties"));
    if (tags != score->metaTags()) {
        score->undo(new ChangeMetaTags(score, tags));
    }
    if (fillTitleFrame) {
        hymnal::fillTitleFrameFromProperties(score);
    }
    score->setLayoutAll(); // headers and footers may show them
    score->endCmd();
    m->repaint();
    return true;
}

void noqt::detail::forgetStyleState(const MasterScore* score)
{
    separateLyricsLines().erase(score);
}

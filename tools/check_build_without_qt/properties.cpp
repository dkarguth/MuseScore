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

//! The properties panel's data for noqt::Document: which properties the selected
//! elements have, their values, changing and resetting them. Which elements a
//! property belongs to, and its units, follow MuseScore's inspector (src/inspector).

#include "documentimpl.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>
#include <set>

#include "engraving/dom/accidental.h"
#include "engraving/dom/barline.h"
#include "engraving/dom/beam.h"
#include "engraving/dom/box.h"
#include "engraving/dom/chord.h"
#include "engraving/dom/chordrest.h"
#include "engraving/dom/measure.h"
#include "engraving/dom/note.h"
#include "engraving/dom/property.h"
#include "engraving/dom/rest.h"
#include "engraving/dom/segment.h"
#include "engraving/dom/slurtie.h"
#include "engraving/dom/stem.h"
#include "engraving/dom/mscore.h"
#include "engraving/editing/editstaff.h"
#include "engraving/editing/undo.h"
#include "engraving/types/typesconv.h"
#include "global/types/translatablestring.h"

using namespace muse;
using namespace muse::draw;
using namespace mu::engraving;

namespace {
using Items = std::vector<EngravingItem*>;
using Kind = noqt::Property::Kind;

//! The items without repeats and nulls, in the same order
Items unique(const Items& items)
{
    Items result;
    std::set<EngravingItem*> seen;
    for (EngravingItem* e : items) {
        if (e && seen.insert(e).second) {
            result.push_back(e);
        }
    }
    return result;
}

Items selected(const Score* score)
{
    Items items;
    for (EngravingItem* e : score->selection().elements()) {
        if (!e->isInstrumentName() && !e->isBracket() && !e->isLayoutBreak()) {
            items.push_back(e);
        }
    }
    return items;
}

Items ofType(const Items& items, std::initializer_list<ElementType> types)
{
    Items result;
    for (EngravingItem* e : items) {
        if (std::find(types.begin(), types.end(), e->type()) != types.end()) {
            result.push_back(e);
        }
    }
    return result;
}

Items chords(const Items& items)
{
    Items result;
    for (EngravingItem* e : items) {
        if (e->isBeam()) {
            for (ChordRest* cr : toBeam(e)->elements()) {
                if (cr->isChord()) {
                    result.push_back(cr);
                }
            }
        } else if (e->isChord()) {
            result.push_back(e);
        } else if (e->isNote() || e->isStem() || e->isHook()) {
            result.push_back(e->findAncestor(ElementType::CHORD));
        }
    }
    return unique(result);
}

Items beamable(const Items& items)
{
    Items result;
    for (EngravingItem* e : chords(items)) {
        if (toChord(e)->durationType().hooks() > 0) {
            result.push_back(e);
        }
    }
    for (EngravingItem* e : items) {
        if (e->isRest() && toRest(e)->durationType().hooks() > 0) {
            result.push_back(e);
        }
    }
    return unique(result);
}

Items stems(const Items& items)
{
    Items result;
    for (EngravingItem* e : chords(items)) {
        if (Stem* stem = toChord(e)->stem()) {
            result.push_back(stem);
        }
    }
    return result;
}

Items dottedNotes(const Items& items)
{
    Items result;
    for (EngravingItem* e : items) {
        if (e->isNote() && toNote(e)->chord()->dots() > 0) {
            result.push_back(e);
        }
    }
    return result;
}

Items texts(const Items& items)
{
    Items result;
    for (EngravingItem* e : items) {
        if (e->isTextBase() && !(e->explicitParent() && e->explicitParent()->isTextLineBaseSegment())) {
            result.push_back(e);
        }
    }
    return result;
}

Items slurTies(const Items& items)
{
    Items result;
    for (EngravingItem* e : items) {
        if (e->isSlurTieSegment()) {
            result.push_back(toSlurTieSegment(e)->slurTie());
        } else if (e->isSlur() || e->isTie()) {
            result.push_back(e);
        }
    }
    return unique(result);
}

Items ties(const Items& items)
{
    return ofType(slurTies(items), { ElementType::TIE });
}

//! What to move with an offset: a note's whole chord
Items movable(const Items& items)
{
    Items result;
    for (EngravingItem* e : items) {
        if (e->isSpacer()) {
            continue;
        }
        const bool ofChord = e->isNote() || e->isStem() || e->isHook();
        result.push_back(ofChord ? e->findAncestor(ElementType::CHORD) : e);
    }
    return unique(result);
}

//! What can be of cue size: chords (for their notes), rests, accidentals
Items small(const Items& items)
{
    Items result;
    for (EngravingItem* e : items) {
        if (e->isNote() || e->isStem() || e->isHook() || e->isBeam()) {
            continue;
        }
        if (e->isRest() || e->isAccidental()) {
            result.push_back(e);
        }
    }
    for (EngravingItem* e : chords(items)) {
        result.push_back(e);
    }
    return unique(result);
}

Items segments(const Items& items)
{
    Items result;
    for (EngravingItem* e : items) {
        result.push_back(e->findAncestor(ElementType::SEGMENT));
    }
    return unique(result);
}

Items measures(const Items& items)
{
    Items result;
    for (EngravingItem* e : items) {
        result.push_back(e->findMeasure());
    }
    return unique(result);
}

//! Measures that end a repeat
Items repeatEnds(const Items& items)
{
    Items result;
    for (EngravingItem* e : measures(items)) {
        if (toMeasure(e)->repeatEnd()) {
            result.push_back(e);
        }
    }
    return result;
}

//! What AUTOPLACE means something for
Items placed(const Items& items)
{
    Items result;
    for (EngravingItem* e : items) {
        if (e->isTextBase() || e->isFermata() || e->isArticulation() || e->isSpannerSegment()) {
            result.push_back(e);
        }
    }
    return result;
}

struct Choice {
    int value;
    const char* name;
};

using Targets = std::function<Items(const Items&)>;

Targets typed(std::initializer_list<ElementType> list)
{
    const std::vector<ElementType> types(list);
    return [types](const Items& items) {
        Items result;
        for (EngravingItem* e : items) {
            if (std::find(types.begin(), types.end(), e->type()) != types.end()) {
                result.push_back(e);
            }
        }
        return result;
    };
}

//! Parts of a compound property
enum class Piece { Whole, X, Y, HAlign, Bold, Italic, Underline, Length, StaffVisible, Stemless, StaffHide };

struct Def {
    const char* id;
    const char* section;
    const char* label;
    Pid pid;
    Kind kind;
    Targets targets;
    std::vector<Choice> choices;
    double min = 0.0;
    double max = 0.0;
    double step = 1.0;
    int decimals = 0;
    const char* unit = "";
    Piece part = Piece::Whole;
    double factor = 1.0;    // shown value = factor * value + add
    double add = 0.0;
};

Def toggle(const char* id, const char* section, const char* label, Pid pid, Targets t)
{
    return Def { id, section, label, pid, Kind::Toggle, std::move(t), {} };
}

Def choice(const char* id, const char* section, const char* label, Pid pid, Targets t, std::vector<Choice> choices)
{
    return Def { id, section, label, pid, Kind::Choice, std::move(t), std::move(choices) };
}

Def number(const char* id, const char* section, const char* label, Pid pid, Targets t, double min, double max, double step,
           int decimals, const char* unit)
{
    return Def { id, section, label, pid, Kind::Number, std::move(t), {}, min, max, step, decimals, unit };
}

Def part(Def d, Piece p)
{
    d.part = p;
    return d;
}

Def scaled(Def d, double factor, double add = 0.0)
{
    d.factor = factor;
    d.add = add;
    return d;
}

std::vector<Choice> noteheads()
{
    static std::vector<std::string> names; // stay for the Choices' pointers
    std::vector<Choice> result;
    const int count = static_cast<int>(NoteHeadGroup::HEAD_TI) + 1;
    if (names.empty()) {
        for (int i = 0; i < count; ++i) {
            names.push_back(TConv::userName(static_cast<NoteHeadGroup>(i)).str.toStdString());
        }
    }
    for (int i = 0; i < count; ++i) {
        result.push_back({ i, names[static_cast<size_t>(i)].c_str() });
    }
    return result;
}

const std::vector<Def>& definitions()
{
    using E = ElementType;
    static const std::vector<Choice> UP_DOWN = { { 0, "Automatic" }, { 1, "Up" }, { 2, "Down" } };
    static const std::vector<Choice> PLACE = { { 0, "Above" }, { 1, "Below" } };
    static const Targets all = [](const Items& items) {
        Items result;
        for (EngravingItem* e : items) {
            if (!e->isSpacer()) {
                result.push_back(e);
            }
        }
        return result;
    };
    static const Targets notes = typed({ E::NOTE });
    static const Targets lyrics = typed({ E::LYRICS });
    static const Targets barlines = typed({ E::BAR_LINE });
    static const Targets frames = typed({ E::VBOX, E::TBOX });
    static const Targets vframes = typed({ E::VBOX });
    static const Targets marks = typed({ E::FERMATA, E::ARTICULATION, E::MARKER, E::JUMP, E::STAFF_TEXT, E::SYSTEM_TEXT, E::TEMPO_TEXT,
                                         E::REHEARSAL_MARK, E::EXPRESSION, E::DYNAMIC });
    static const Targets signatures = typed({ E::CLEF, E::KEYSIG, E::TIMESIG });
    static const Targets jumps = typed({ E::JUMP });

    static const std::vector<Def> defs = {
        toggle("visible", "General", "Visible", Pid::VISIBLE, all),
        toggle("small", "General", "Cue size", Pid::SMALL, small),
        toggle("autoplace", "General", "Auto placement", Pid::AUTOPLACE, placed),
        Def { "color", "General", "Color", Pid::COLOR, Kind::Colour, all, {} },

        choice("head-group", "Notehead", "Notehead", Pid::HEAD_GROUP, notes, noteheads()),
        choice("head-scheme", "Notehead", "Scheme", Pid::HEAD_SCHEME, notes,
               { { -1, "Automatic" }, { 0, "Normal" }, { 5, "Four-shape" }, { 6, "Seven-shape (Aikin)" },
                 { 7, "Seven-shape (Funk)" }, { 8, "Seven-shape (Walker)" }, { 1, "Pitch names" }, { 3, "Solfege" } }),
        choice("head-type", "Notehead", "Looks like", Pid::HEAD_TYPE, notes,
               { { -1, "Automatic" }, { 0, "Whole" }, { 1, "Half" }, { 2, "Quarter" }, { 3, "Breve" } }),
        choice("mirror-head", "Notehead", "Side of stem", Pid::MIRROR_HEAD, notes, { { 0, "Automatic" }, { 1, "Left" }, { 2, "Right" } }),
        choice("dot-position", "Notehead", "Dot position", Pid::DOT_POSITION, dottedNotes, UP_DOWN),

        choice("stem-direction", "Stem and beam", "Stem direction", Pid::STEM_DIRECTION, chords, UP_DOWN),
        toggle("no-stem", "Stem and beam", "No stem", Pid::NO_STEM, chords),
        number("stem-length", "Stem and beam", "Stem length +", Pid::USER_LEN, stems, -20, 20, 0.5, 2, "sp"),
        choice("beam", "Stem and beam", "Beam", Pid::BEAM_MODE, beamable,
               { { 0, "Automatic" }, { 1, "No beam" }, { 2, "Break left" }, { 3, "Break inner 8th" }, { 4, "Break inner 16th" },
                 { 5, "Join both sides" } }),

        toggle("align-rests", "Rest", "Align with rests", Pid::ALIGN_WITH_OTHER_RESTS, typed({ E::REST })),

        scaled(number("verse", "Lyrics", "Verse (line)", Pid::VERSE, lyrics, 1, 99, 1, 0, ""), 1.0, 1.0),
        choice("syllabic", "Lyrics", "Syllable", Pid::SYLLABIC, lyrics,
               { { 0, "Whole word" }, { 1, "Start of word" }, { 3, "Middle of word" }, { 2, "End of word" } }),
        choice("lyrics-placement", "Lyrics", "Placement", Pid::PLACEMENT, lyrics, PLACE),

        Def { "font", "Text", "Font", Pid::FONT_FACE, Kind::Font, texts, {} },
        number("font-size", "Text", "Size", Pid::FONT_SIZE, texts, 1, 200, 0.5, 1, "pt"),
        part(toggle("bold", "Text", "Bold", Pid::FONT_STYLE, texts), Piece::Bold),
        part(toggle("italic", "Text", "Italic", Pid::FONT_STYLE, texts), Piece::Italic),
        part(toggle("underline", "Text", "Underline", Pid::FONT_STYLE, texts), Piece::Underline),
        part(choice("align", "Text", "Alignment", Pid::ALIGN, texts, { { 0, "Left" }, { 2, "Center" }, { 1, "Right" } }), Piece::HAlign),
        number("line-spacing", "Text", "Line spacing", Pid::TEXT_LINE_SPACING, texts, 0.1, 10, 0.1, 2, "li"),
        choice("frame", "Text", "Frame", Pid::FRAME_TYPE, texts, { { 0, "None" }, { 1, "Rectangle" }, { 2, "Circle" } }),

        choice("slur-direction", "Slur or tie", "Direction", Pid::SLUR_DIRECTION, slurTies, UP_DOWN),
        choice("slur-style", "Slur or tie", "Line", Pid::SLUR_STYLE_TYPE, slurTies,
               { { 0, "Solid" }, { 1, "Dotted" }, { 2, "Dashed" }, { 3, "Wide dashes" } }),
        choice("tie-placement", "Slur or tie", "Tie placement", Pid::TIE_PLACEMENT, ties,
               { { 0, "Automatic" }, { 1, "Inside" }, { 2, "Outside" } }),

        choice("barline", "Barline", "Type", Pid::BARLINE_TYPE, barlines,
               { { int(BarLineType::NORMAL), "Normal" }, { int(BarLineType::DOUBLE), "Double" }, { int(BarLineType::END), "Final" },
                 { int(BarLineType::START_REPEAT), "Start repeat" }, { int(BarLineType::END_REPEAT), "End repeat" },
                 { int(BarLineType::END_START_REPEAT), "End and start repeat" }, { int(BarLineType::BROKEN), "Dashed" },
                 { int(BarLineType::DOTTED), "Dotted" }, { int(BarLineType::REVERSE_END), "Reverse final" },
                 { int(BarLineType::HEAVY), "Heavy" }, { int(BarLineType::DOUBLE_HEAVY), "Heavy double" },
                 { int(BarLineType::BLANK), "Invisible" } }),
        toggle("barline-span", "Barline", "To next staff", Pid::BARLINE_SPAN, barlines),
        number("barline-from", "Barline", "Starts at", Pid::BARLINE_SPAN_FROM, barlines, -20, 20, 1, 0, "half sp"),
        number("barline-to", "Barline", "Ends at", Pid::BARLINE_SPAN_TO, barlines, -20, 20, 1, 0, "half sp"),

        choice("accidental-bracket", "Accidental", "Brackets", Pid::ACCIDENTAL_BRACKET, typed({ E::ACCIDENTAL }),
               { { 0, "None" }, { 1, "Parentheses" }, { 2, "Brackets" } }),

        choice("placement", "Mark", "Placement", Pid::PLACEMENT, marks, PLACE),
        scaled(number("time-stretch", "Mark", "Fermata held", Pid::TIME_STRETCH, typed({ E::FERMATA }), 100, 1000, 10, 0, "%"), 100.0),
        Def { "jump-to", "Mark", "Jump to", Pid::JUMP_TO, Kind::Text, jumps, {} },
        Def { "play-until", "Mark", "Play until", Pid::PLAY_UNTIL, Kind::Text, jumps, {} },
        Def { "continue-at", "Mark", "Continue at", Pid::CONTINUE_AT, Kind::Text, jumps, {} },
        toggle("play-repeats", "Mark", "Play repeats", Pid::PLAY_REPEATS, jumps),

        toggle("courtesy", "Signature", "Courtesy sign", Pid::SHOW_COURTESY, signatures),

        toggle("frame-autosize", "Frame", "Auto height", Pid::BOX_AUTOSIZE, vframes),
        number("frame-height", "Frame", "Height", Pid::BOX_HEIGHT, vframes, 0, 300, 0.5, 2, "sp"),
        number("frame-gap-above", "Frame", "Gap above", Pid::TOP_GAP, frames, -50, 100, 0.5, 2, "sp"),
        number("frame-gap-below", "Frame", "Gap below", Pid::BOTTOM_GAP, frames, -50, 100, 0.5, 2, "sp"),
        number("frame-pad-above", "Frame", "To music above", Pid::PADDING_TO_NOTATION_ABOVE, frames, -50, 100, 0.5, 2, "sp"),
        number("frame-pad-below", "Frame", "To music below", Pid::PADDING_TO_NOTATION_BELOW, frames, -50, 100, 0.5, 2, "sp"),
        number("frame-left", "Frame", "Left margin", Pid::LEFT_MARGIN, frames, 0, 200, 1, 1, "mm"),
        number("frame-right", "Frame", "Right margin", Pid::RIGHT_MARGIN, frames, 0, 200, 1, 1, "mm"),
        number("frame-top", "Frame", "Top margin", Pid::TOP_MARGIN, frames, 0, 200, 1, 1, "mm"),
        number("frame-bottom", "Frame", "Bottom margin", Pid::BOTTOM_MARGIN, frames, 0, 200, 1, 1, "mm"),

        number("spacer", "Spacer", "Height", Pid::SPACE, typed({ E::SPACER }), 0, 100, 0.5, 2, "sp"),

        part(number("offset-x", "Position", "Right", Pid::OFFSET, movable, -500, 500, 0.1, 2, "sp"), Piece::X),
        part(number("offset-y", "Position", "Down", Pid::OFFSET, movable, -500, 500, 0.1, 2, "sp"), Piece::Y),
        number("min-distance", "Position", "Min. distance", Pid::MIN_DISTANCE, marks, -50, 50, 0.1, 2, "sp"),
        number("leading-space", "Position", "Space before", Pid::LEADING_SPACE, segments, -50, 50, 0.1, 2, "sp"),

        part(Def { "measure-length", "Measure", "Actual length", Pid::TIMESIG_ACTUAL, Kind::Fraction, measures, {} }, Piece::Length),
        scaled(number("measure-width", "Measure", "Width", Pid::USER_STRETCH, measures, 10, 1000, 5, 0, "%"), 100.0),
        toggle("measure-irregular", "Measure", "Not counted", Pid::IRREGULAR, measures),
        number("measure-offset", "Measure", "Add to number", Pid::NO_OFFSET, measures, -9999, 9999, 1, 0, ""),
        choice("measure-number", "Measure", "Number shown", Pid::MEASURE_NUMBER_MODE, measures,
               { { 0, "Automatic" }, { 1, "Always" }, { 2, "Never" } }),
        number("measure-repeats", "Measure", "Times played", Pid::REPEAT_COUNT, repeatEnds, 1, 99, 1, 0, ""),
        toggle("measure-break-mmrest", "Measure", "Break rests here", Pid::BREAK_MMR, measures),
        part(toggle("measure-visible", "Measure", "Staff visible", Pid::IRREGULAR, measures), Piece::StaffVisible),
        part(toggle("measure-stemless", "Measure", "Stemless", Pid::IRREGULAR, measures), Piece::Stemless),
        // the selected staves (not only these measures): left out of systems where they're empty
        // if Automatic and the style says so (Style > Score > Hide empty staves), or Always
        part(choice("staff-hide-empty", "Staff", "Hide when empty", Pid::HIDE_WHEN_EMPTY, measures,
                    { { int(AutoOnOff::AUTO), "Automatic" }, { int(AutoOnOff::ON), "Always" }, { int(AutoOnOff::OFF), "Never" } }),
             Piece::StaffHide),
    };
    return defs;
}

// --- Values ------------------------------------------------------------------------

double pointUnit(const EngravingItem* e, Pid pid)
{
    return (pid == Pid::OFFSET ? e->offsetIsSpatiumDependent() : e->sizeIsSpatiumDependent()) ? e->spatium() : DPMM;
}

double toNumber(const Def& d, const EngravingItem* e, const PropertyValue& v)
{
    double x = 0.0;
    switch (v.type()) {
    case P_TYPE::POINT: {
        const PointF p = v.value<PointF>();
        x = (d.part == Piece::X ? p.x() : p.y()) / pointUnit(e, d.pid);
        break;
    }
    case P_TYPE::MILLIMETRE:
        x = Spatium::fromMM(v.toReal(), e->spatium()).val();
        break;
    case P_TYPE::INT:
        x = v.toInt();
        break;
    default:
        x = v.toDouble();
        break;
    }
    return x * d.factor + d.add;
}

PropertyValue fromNumber(const Def& d, const EngravingItem* e, double shown)
{
    const double x = (shown - d.add) / d.factor;
    switch (propertyType(d.pid)) {
    case P_TYPE::POINT: {
        PointF p = e->getProperty(d.pid).value<PointF>();
        (d.part == Piece::X ? p.rx() : p.ry()) = x * pointUnit(e, d.pid);
        return p;
    }
    case P_TYPE::MILLIMETRE:
        return Spatium(x).toMM(e->spatium());
    case P_TYPE::SPATIUM:
        return Spatium(x);
    case P_TYPE::INT:
        return static_cast<int>(std::lround(x));
    default:
        return x;
    }
}

int toChoice(const Def& d, const PropertyValue& v)
{
    if (d.part == Piece::HAlign) {
        return static_cast<int>(v.value<Align>().horizontal);
    }
    return v.toInt();
}

PropertyValue fromChoice(const Def& d, const EngravingItem* e, int x)
{
    switch (propertyType(d.pid)) {
    case P_TYPE::ALIGN: {
        Align a = e->getProperty(d.pid).value<Align>();
        a.horizontal = static_cast<AlignH>(x);
        return a;
    }
    case P_TYPE::DIRECTION_V: return static_cast<DirectionV>(x);
    case P_TYPE::DIRECTION_H: return static_cast<DirectionH>(x);
    case P_TYPE::PLACEMENT_V: return static_cast<PlacementV>(x);
    case P_TYPE::BEAM_MODE: return static_cast<BeamMode>(x);
    case P_TYPE::NOTEHEAD_GROUP: return static_cast<NoteHeadGroup>(x);
    case P_TYPE::NOTEHEAD_SCHEME: return static_cast<NoteHeadScheme>(x);
    case P_TYPE::NOTEHEAD_TYPE: return static_cast<NoteHeadType>(x);
    case P_TYPE::BARLINE_TYPE: return static_cast<BarLineType>(x);
    case P_TYPE::SLUR_STYLE_TYPE: return static_cast<SlurStyleType>(x);
    case P_TYPE::TIE_PLACEMENT: return static_cast<TiePlacement>(x);
    default: break;
    }
    return x;
}

int fontBit(Piece p)
{
    return static_cast<int>(p == Piece::Bold ? FontStyle::Bold : p == Piece::Italic ? FontStyle::Italic : FontStyle::Underline);
}

//! The staves the selection is on, from first to before last
std::pair<staff_idx_t, staff_idx_t> selectedStaves(const Score* score)
{
    const Selection& sel = score->selection();
    if (sel.isRange()) {
        return { sel.staffStart(), sel.staffEnd() };
    }
    const staff_idx_t staff = sel.elements().empty() ? muse::nidx : sel.elements().front()->staffIdx();
    return staff < score->nstaves() ? std::make_pair(staff, staff + 1) : std::make_pair(staff_idx_t(0), score->nstaves());
}

//! On for the measure's selected staves: all of them
bool measureStaffToggle(const Def& d, const EngravingItem* e)
{
    const Measure* measure = toMeasure(e);
    const auto staves = selectedStaves(e->score());
    for (staff_idx_t i = staves.first; i < staves.second; ++i) {
        if (!(d.part == Piece::Stemless ? measure->stemless(i) : measure->visible(i))) {
            return false;
        }
    }
    return true;
}

//! The selected staves' "hide when empty"; `mixed`: they differ
int staffHide(const Score* score, bool* mixed = nullptr)
{
    const auto staves = selectedStaves(score);
    int value = int(AutoOnOff::AUTO);
    for (staff_idx_t i = staves.first; i < staves.second; ++i) {
        const int v = int(score->staff(i)->hideWhenEmpty());
        if (i == staves.first) {
            value = v;
        } else if (v != value && mixed) {
            *mixed = true;
        }
    }
    return value;
}

void setStaffHide(Score* score, AutoOnOff value)
{
    const auto staves = selectedStaves(score);
    for (staff_idx_t i = staves.first; i < staves.second; ++i) {
        Staff* staff = score->staff(i);
        if (staff->hideWhenEmpty() != value) {
            staff->undoChangeProperty(Pid::HIDE_WHEN_EMPTY, PropertyValue::fromValue(value));
        }
    }
    score->setLayoutAll();
}

bool ofMeasureStaves(const Def& d)
{
    return d.part == Piece::StaffVisible || d.part == Piece::Stemless;
}

//! "3/4"; an invalid fraction if it isn't one a measure can have
Fraction parseLength(const std::string& text)
{
    int n = 0, d = 0;
    char rest = 0;
    if (std::sscanf(text.c_str(), " %d / %d %c", &n, &d, &rest) != 2 || n < 1 || d < 1 || d > 128 || (d & (d - 1)) != 0 || n > 16 * d) {
        return Fraction(0, 1);
    }
    return Fraction(n, d);
}

bool toToggle(const Def& d, const PropertyValue& v)
{
    return d.part == Piece::Whole ? v.toBool() : (v.toInt() & fontBit(d.part)) != 0;
}

PropertyValue fromToggle(const Def& d, const EngravingItem* e, bool on)
{
    if (d.part == Piece::Whole) {
        return on;
    }
    int style = std::max(0, e->getProperty(d.pid).toInt());
    style = on ? style | fontBit(d.part) : style & ~fontBit(d.part);
    return style;
}

std::string toText(const Def& d, const PropertyValue& v)
{
    if (d.kind == Kind::Colour) {
        return v.value<Color>().toString();
    }
    if (d.part == Piece::Length) {
        const Fraction f = v.value<Fraction>();
        return std::to_string(f.numerator()) + "/" + std::to_string(f.denominator());
    }
    return v.value<String>().toStdString();
}

PropertyValue fromText(const Def& d, const std::string& text)
{
    if (d.kind == Kind::Colour) {
        return PropertyValue::fromValue(Color(text.c_str()));
    }
    return String::fromUtf8(text.c_str());
}

//! As set by the style, or (if not styled) as MuseScore makes it
bool isDefault(const Def& d, const EngravingItem* e)
{
    if (ofMeasureStaves(d)) {
        return measureStaffToggle(d, e) == (d.part == Piece::StaffVisible);
    }
    if (d.part == Piece::Length) {
        return toMeasure(e)->ticks() == toMeasure(e)->timesig();
    }
    if (d.part == Piece::StaffHide) {
        bool mixed = false;
        return staffHide(e->score(), &mixed) == int(AutoOnOff::AUTO) && !mixed;
    }
    switch (e->propertyFlags(d.pid)) {
    case PropertyFlags::STYLED: return true;
    case PropertyFlags::UNSTYLED: return false;
    default: break;
    }
    const PropertyValue def = e->propertyDefault(d.pid);
    if (!def.isValid()) {
        return true;
    }
    const PropertyValue v = e->getProperty(d.pid);
    switch (d.kind) {
    case Kind::Number: return std::fabs(toNumber(d, e, v) - toNumber(d, e, def)) < 1e-4;
    case Kind::Choice: return toChoice(d, v) == toChoice(d, def);
    case Kind::Toggle: return toToggle(d, v) == toToggle(d, def);
    default: break;
    }
    return toText(d, v) == toText(d, def);
}

Items targetsOf(const Def& d, const Items& items)
{
    Items targets = d.targets(items);
    if (d.part == Piece::StaffHide) {
        return targets; // (a property of the staves, not of the measures)
    }
    targets.erase(std::remove_if(targets.begin(), targets.end(), [&d](EngravingItem* e) { return !e->getProperty(d.pid).isValid(); }),
                  targets.end());
    return targets;
}

void setMeasureStaves(const Def& d, Measure* measure, bool on)
{
    // as MeasurePropertiesDialog::applyToMeasure
    const auto staves = selectedStaves(measure->score());
    for (staff_idx_t i = staves.first; i < staves.second; ++i) {
        const bool visible = d.part == Piece::StaffVisible ? on : measure->visible(i);
        const bool stemless = d.part == Piece::Stemless ? on : measure->stemless(i);
        if (measure->visible(i) != visible || measure->stemless(i) != stemless) {
            measure->score()->undo(new ChangeMStaffProperties(measure, static_cast<int>(i), visible, stemless));
            measure->triggerLayout();
        }
    }
}

const Def* find(const std::string& id)
{
    for (const Def& d : definitions()) {
        if (id == d.id) {
            return &d;
        }
    }
    return nullptr;
}
}

std::vector<noqt::Property> noqt::Document::selectionProperties() const
{
    std::vector<Property> result;
    const Items items = selected(m->score);
    if (items.empty()) {
        return result;
    }
    for (const Def& d : definitions()) {
        const Items targets = targetsOf(d, items);
        if (targets.empty()) {
            continue;
        }
        Property p;
        p.id = d.id;
        p.section = d.section;
        p.label = d.label;
        p.kind = d.kind;
        p.min = d.min;
        p.max = d.max;
        p.step = d.step;
        p.decimals = d.decimals;
        p.unit = d.unit;
        if (d.part == Piece::X || d.part == Piece::Y) {
            p.unit = targets.front()->offsetIsSpatiumDependent() ? "sp" : "mm";
        }
        for (const Choice& c : d.choices) {
            p.choices.push_back(c.name);
        }
        bool first = true;
        for (const EngravingItem* e : targets) {
            bool staffMixed = false;
            const PropertyValue v = d.part == Piece::StaffHide ? PropertyValue(staffHide(e->score(), &staffMixed)) : e->getProperty(d.pid);
            p.mixed = p.mixed || staffMixed;
            Property q;
            switch (d.kind) {
            case Kind::Toggle:
                q.on = ofMeasureStaves(d) ? measureStaffToggle(d, e) : toToggle(d, v);
                break;
            case Kind::Number:
                q.number = toNumber(d, e, v);
                break;
            case Kind::Choice: {
                const int x = toChoice(d, v);
                q.choice = -1;
                for (size_t i = 0; i < d.choices.size(); ++i) {
                    if (d.choices[i].value == x) {
                        q.choice = static_cast<int>(i);
                    }
                }
                break;
            }
            default:
                q.text = toText(d, v);
                break;
            }
            if (first) {
                p.on = q.on;
                p.number = q.number;
                p.choice = q.choice;
                p.text = q.text;
                first = false;
            } else if (p.on != q.on || std::fabs(p.number - q.number) > 1e-4 || p.choice != q.choice || p.text != q.text) {
                p.mixed = true;
            }
            p.isDefault = p.isDefault && isDefault(d, e);
        }
        result.push_back(p);
    }
    return result;
}

bool noqt::Document::setSelectionProperty(const Property& p)
{
    m->endEditText();
    const Def* d = find(p.id);
    if (!d) {
        return false;
    }
    MasterScore* score = m->score;
    const Items targets = targetsOf(*d, selected(score));
    if (targets.empty()) {
        return false;
    }
    if (d->kind == Kind::Choice && (p.choice < 0 || p.choice >= static_cast<int>(d->choices.size()))) {
        return false;
    }
    if (d->part == Piece::Length) {
        return m->setMeasureLengths(targets, parseLength(p.text));
    }
    const size_t before = score->undoStack()->currentIndex();
    if (d->part == Piece::StaffHide) {
        score->startCmd(TranslatableString("undoableAction", "Edit staff properties"));
        setStaffHide(score, AutoOnOff(d->choices[static_cast<size_t>(p.choice)].value));
        score->endCmd();
        if (score->undoStack()->currentIndex() != before) {
            m->repaint();
        }
        return true;
    }
    score->startCmd(TranslatableString("undoableAction", "Edit properties"));
    for (EngravingItem* e : targets) {
        if (d->pid == Pid::VISIBLE) {
            score->undoChangeVisible(e, p.on);
            continue;
        }
        if (ofMeasureStaves(*d)) {
            setMeasureStaves(*d, toMeasure(e), p.on);
            continue;
        }
        if (d->pid == Pid::BOX_HEIGHT) {
            e->undoChangeProperty(Pid::BOX_AUTOSIZE, false); // as MuseScore: a height set is kept
        }
        PropertyValue v;
        switch (d->kind) {
        case Kind::Toggle: v = fromToggle(*d, e, p.on);
            break;
        case Kind::Number: v = fromNumber(*d, e, std::min(std::max(p.number, d->min), d->max));
            break;
        case Kind::Choice: v = fromChoice(*d, e, d->choices[static_cast<size_t>(p.choice)].value);
            break;
        default: v = fromText(*d, p.text);
            break;
        }
        PropertyFlags flags = e->propertyFlags(d->pid);
        if (flags == PropertyFlags::STYLED) {
            flags = PropertyFlags::UNSTYLED;
        }
        e->undoChangeProperty(d->pid, v, flags);
    }
    score->endCmd();
    if (score->undoStack()->currentIndex() != before) {
        m->repaint();
    }
    return true;
}

bool noqt::Document::resetSelectionProperty(const std::string& id)
{
    m->endEditText();
    const Def* d = find(id);
    if (!d) {
        return false;
    }
    MasterScore* score = m->score;
    const Items targets = targetsOf(*d, selected(score));
    if (targets.empty()) {
        return false;
    }
    if (d->part == Piece::Length) {
        return m->setMeasureLengths(targets, Fraction(0, 1), true);
    }
    const size_t before = score->undoStack()->currentIndex();
    score->startCmd(TranslatableString("undoableAction", "Reset properties"));
    if (d->part == Piece::StaffHide) {
        setStaffHide(score, AutoOnOff::AUTO);
    }
    for (EngravingItem* e : d->part == Piece::StaffHide ? Items() : targets) {
        if (d->pid == Pid::VISIBLE) {
            score->undoChangeVisible(e, true);
        } else if (ofMeasureStaves(*d)) {
            setMeasureStaves(*d, toMeasure(e), d->part == Piece::StaffVisible);
        } else {
            e->undoResetProperty(d->pid);
        }
    }
    score->endCmd();
    if (score->undoStack()->currentIndex() != before) {
        m->repaint();
    }
    return true;
}

bool noqt::Document::Impl::setMeasureLengths(const std::vector<EngravingItem*>& items, Fraction length, bool nominal)
{
    if (!nominal && length.isZero()) {
        message = "A measure's length is a fraction like 3/4";
        return false;
    }
    std::vector<Measure*> list;
    for (EngravingItem* e : items) {
        Measure* measure = toMeasure(e);
        if (measure->ticks() != (nominal ? measure->timesig() : length)) {
            list.push_back(measure);
        }
    }
    if (list.empty()) {
        return true;
    }
    // notes may go: the measures are selected instead
    Measure* first = toMeasure(items.front());
    Measure* last = toMeasure(items.back());
    const auto staves = selectedStaves(score);
    score->deselectAll();
    score->startCmd(TranslatableString("undoableAction", "Edit measure properties"));
    for (Measure* measure : list) {
        measure->adjustToLen(nominal ? measure->timesig() : length);
    }
    score->endCmd();
    score->select(first, SelectType::RANGE, staves.first);
    score->select(last, SelectType::RANGE, staves.second - 1);
    score->update();
    repaint();
    return true;
}

size_t noqt::Document::selectionSignature() const
{
    size_t h = m->revision;
    for (const EngravingItem* e : m->score->selection().elements()) {
        h = h * 1000003u + (reinterpret_cast<uintptr_t>(e) >> 4);
    }
    return h;
}

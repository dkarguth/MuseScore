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

//! Adding notation to the selection for noqt::Document: fermatas, key and time
//! signatures, barlines, repeat marks, texts... The elements are made as MuseScore's
//! palettes make them (palette/internal/palettecreator.cpp) and applied as a click in a
//! palette applies them (NotationInteraction::applyPaletteElement), whose code this follows.

#include "documentimpl.h"

#include <cstdio>

#include "engraving/dom/accidental.h"
#include "engraving/dom/articulation.h"
#include "engraving/dom/barline.h"
#include "engraving/dom/box.h"
#include "engraving/dom/breath.h"
#include "engraving/dom/chord.h"
#include "engraving/dom/clef.h"
#include "engraving/dom/dynamic.h"
#include "engraving/dom/factory.h"
#include "engraving/dom/fermata.h"
#include "engraving/dom/hairpin.h"
#include "engraving/dom/input.h"
#include "engraving/dom/jump.h"
#include "engraving/dom/keysig.h"
#include "engraving/dom/marker.h"
#include "engraving/dom/measure.h"
#include "engraving/dom/note.h"
#include "engraving/dom/rest.h"
#include "engraving/dom/segment.h"
#include "engraving/dom/spacer.h"
#include "engraving/dom/staff.h"
#include "engraving/dom/symbol.h"
#include "engraving/dom/system.h"
#include "engraving/dom/tempotext.h"
#include "engraving/dom/timesig.h"
#include "engraving/dom/utils.h"
#include "engraving/dom/volta.h"
#include "engraving/editing/undo.h"
#include "engraving/rw/rwregister.h"
#include "engraving/rw/xmlreader.h"
#include "engraving/types/symnames.h"
#include "engraving/types/typesconv.h"
#include "global/types/translatablestring.h"

using namespace muse;
using namespace mu::engraving;

namespace {
using Item = std::unique_ptr<EngravingItem>;

struct Entry {
    std::string id;
    std::string menu;
    std::string label;
    std::function<EngravingItem*(Score*)> make;                 // what a palette would apply
    TextStyleType text = TextStyleType::DEFAULT;                // or a text to type (make is null)
};

EngravingItem* makeArticulation(Score* score, SymId id)
{
    Articulation* a = Factory::createArticulation(score->dummy()->chord());
    a->setSymId(id);
    return a;
}

EngravingItem* makeFermata(Score* score, SymId id)
{
    Fermata* f = Factory::createFermata(score->dummy()->segment());
    f->setSymIdAndTimeStretch(id);
    return f;
}

EngravingItem* makeVolta(Score* score, Volta::Type type, const char16_t* text, std::vector<int> endings)
{
    Volta* v = Factory::createVolta(score->dummy());
    v->setVoltaType(type);
    v->setText(text);
    v->setEndings(endings);
    return v;
}

std::vector<Entry> makeEntries()
{
    std::vector<Entry> list;
    auto add = [&list](const std::string& id, const char* menu, const std::string& label, std::function<EngravingItem*(Score*)> make) {
        Entry e;
        e.id = id;
        e.menu = menu;
        e.label = label;
        e.make = std::move(make);
        list.push_back(e);
    };
    auto text = [&list](const char* id, const char* menu, const char* label, TextStyleType type) {
        Entry e;
        e.id = id;
        e.menu = menu;
        e.label = label;
        e.text = type;
        list.push_back(e);
    };

    text("staff-text", "Text", "&Staff Text", TextStyleType::STAFF);
    text("system-text", "Text", "S&ystem Text", TextStyleType::SYSTEM);
    text("tempo", "Text", "&Tempo", TextStyleType::TEMPO);
    text("expression", "Text", "&Expression", TextStyleType::EXPRESSION);
    text("rehearsal-mark", "Text", "&Rehearsal Mark", TextStyleType::REHEARSAL_MARK);
    text("title", "Text", "T&itle", TextStyleType::TITLE);
    text("subtitle", "Text", "S&ubtitle", TextStyleType::SUBTITLE);
    text("composer", "Text", "&Composer", TextStyleType::COMPOSER);
    text("lyricist", "Text", "&Lyricist", TextStyleType::LYRICIST);
    text("frame-text", "Text", "Text in &Frame", TextStyleType::FRAME);

    add("fermata", "Fermatas and Breaths", "&Fermata", [](Score* s) { return makeFermata(s, SymId::fermataAbove); });
    add("fermata-short", "Fermatas and Breaths", "&Short Fermata", [](Score* s) { return makeFermata(s, SymId::fermataShortAbove); });
    add("fermata-long", "Fermatas and Breaths", "&Long Fermata", [](Score* s) { return makeFermata(s, SymId::fermataLongAbove); });
    auto breath = [&add](const char* id, const char* label, SymId sym, double pause) {
        add(id, "Fermatas and Breaths", label, [sym, pause](Score* s) -> EngravingItem* {
            Breath* b = Factory::createBreath(s->dummy()->segment());
            b->setSymId(sym);
            b->setPause(pause);
            return b;
        });
    };
    breath("breath-comma", "&Breath (Comma)", SymId::breathMarkComma, 0.0);
    breath("breath-tick", "Breath (&Tick)", SymId::breathMarkTick, 0.0);
    breath("caesura", "&Caesura", SymId::caesura, 2.0);

    const struct {
        const char* id;
        const char* label;
        SymId sym;
    } articulations[] = {
        { "staccato", "&Staccato", SymId::articStaccatoAbove }, { "tenuto", "&Tenuto", SymId::articTenutoAbove },
        { "accent", "&Accent", SymId::articAccentAbove }, { "marcato", "&Marcato", SymId::articMarcatoAbove },
        { "staccatissimo", "Sta&ccatissimo", SymId::articStaccatissimoAbove },
        { "portato", "&Portato (Tenuto-Staccato)", SymId::articTenutoStaccatoAbove },
    };
    for (const auto& a : articulations) {
        const SymId sym = a.sym;
        add(a.id, "Articulations", a.label, [sym](Score* s) { return makeArticulation(s, sym); });
    }

    const struct {
        const char* id;
        const char* label;
        BarLineType type;
    } barlines[] = {
        { "barline-normal", "&Normal", BarLineType::NORMAL }, { "barline-double", "&Double", BarLineType::DOUBLE },
        { "barline-final", "&Final", BarLineType::END }, { "barline-start-repeat", "&Start Repeat", BarLineType::START_REPEAT },
        { "barline-end-repeat", "&End Repeat", BarLineType::END_REPEAT },
        { "barline-end-start-repeat", "End and Start &Repeat", BarLineType::END_START_REPEAT },
        { "barline-heavy", "&Heavy", BarLineType::HEAVY }, { "barline-dashed", "D&ashed", BarLineType::BROKEN },
        { "barline-dotted", "D&otted", BarLineType::DOTTED }, { "barline-invisible", "&Invisible", BarLineType::BLANK },
    };
    for (const auto& b : barlines) {
        const BarLineType type = b.type;
        add(b.id, "Barlines", b.label, [type](Score* s) -> EngravingItem* {
            BarLine* barline = Factory::createBarLine(s->dummy()->segment());
            barline->setBarLineType(type);
            return barline;
        });
    }

    static const char* const KEYS[] = { "Cb major (7 flats)", "Gb major (6 flats)", "Db major (5 flats)", "Ab major (4 flats)",
                                        "Eb major (3 flats)", "Bb major (2 flats)", "F major (1 flat)", "C major (none)",
                                        "G major (1 sharp)", "D major (2 sharps)", "A major (3 sharps)", "E major (4 sharps)",
                                        "B major (5 sharps)", "F# major (6 sharps)", "C# major (7 sharps)" };
    for (int k = -7; k <= 7; ++k) {
        add("key-" + std::to_string(k), "Key Signature", KEYS[k + 7], [k](Score* s) -> EngravingItem* {
            KeySig* key = Factory::createKeySig(s->dummy()->segment());
            key->setKey(Key(k));
            return key;
        });
    }

    auto time = [&add](int n, int d, TimeSigType type, const std::string& id, const std::string& label) {
        add(id, "Time Signature", label, [n, d, type](Score* s) -> EngravingItem* {
            TimeSig* t = Factory::createTimeSig(s->dummy()->segment());
            t->setSig(Fraction(n, d), type);
            return t;
        });
    };
    static const int TIMES[][2] = { { 2, 4 }, { 3, 4 }, { 4, 4 }, { 5, 4 }, { 6, 4 }, { 9, 4 }, { 2, 2 }, { 3, 2 }, { 3, 8 }, { 6, 8 },
                                    { 9, 8 }, { 12, 8 } };
    for (const auto& t : TIMES) {
        const std::string n = std::to_string(t[0]), d = std::to_string(t[1]);
        time(t[0], t[1], TimeSigType::NORMAL, "time-" + n + "-" + d, n + "/" + d);
    }
    time(4, 4, TimeSigType::FOUR_FOUR, "time-common", "Common Time");
    time(2, 2, TimeSigType::ALLA_BREVE, "time-cut", "Cut Time");

    const struct {
        const char* id;
        const char* label;
        ClefType type;
    } clefs[] = { { "clef-treble", "&Treble", ClefType::G }, { "clef-bass", "&Bass", ClefType::F },
                  { "clef-treble-8vb", "Treble &8vb (Tenor Voice)", ClefType::G8_VB } };
    for (const auto& c : clefs) {
        const ClefType type = c.type;
        add(c.id, "Clef", c.label, [type](Score* s) -> EngravingItem* {
            Clef* clef = Factory::createClef(s->dummy()->segment());
            clef->setClefType(ClefTypeList(type, type));
            return clef;
        });
    }

    const struct {
        const char* id;
        const char* label;
        MarkerType type;
    } markers[] = { { "segno", "&Segno", MarkerType::SEGNO }, { "coda", "&Coda", MarkerType::CODA }, { "fine", "&Fine", MarkerType::FINE },
                    { "to-coda", "&To Coda", MarkerType::TOCODA } };
    for (const auto& m : markers) {
        const MarkerType type = m.type;
        add(m.id, "Repeats", m.label, [type](Score* s) -> EngravingItem* {
            Marker* marker = Factory::createMarker(s->dummy()->measure());
            marker->setMarkerType(type);
            marker->styleChanged();
            return marker;
        });
    }
    const struct {
        const char* id;
        const char* label;
        JumpType type;
    } jumps[] = { { "dc", "D.C.", JumpType::DC }, { "dc-al-fine", "D.C. al Fine", JumpType::DC_AL_FINE },
                  { "dc-al-coda", "D.C. al Coda", JumpType::DC_AL_CODA }, { "ds", "D.S.", JumpType::DS },
                  { "ds-al-fine", "D.S. al Fine", JumpType::DS_AL_FINE }, { "ds-al-coda", "D.S. al Coda", JumpType::DS_AL_CODA } };
    for (const auto& j : jumps) {
        const JumpType type = j.type;
        add(j.id, "Repeats", j.label, [type](Score* s) -> EngravingItem* {
            Jump* jump = Factory::createJump(s->dummy()->measure());
            jump->setJumpType(type);
            return jump;
        });
    }
    add("volta-1", "Repeats", "&1st Ending", [](Score* s) { return makeVolta(s, Volta::Type::CLOSED, u"1.", { 1 }); });
    add("volta-2", "Repeats", "&2nd Ending", [](Score* s) { return makeVolta(s, Volta::Type::CLOSED, u"2.", { 2 }); });
    add("volta-2-open", "Repeats", "2nd Ending, &Open", [](Score* s) { return makeVolta(s, Volta::Type::OPEN, u"2.", { 2 }); });
    add("volta-3", "Repeats", "&3rd Ending", [](Score* s) { return makeVolta(s, Volta::Type::CLOSED, u"3.", { 3 }); });

    for (const char* d : { "pp", "p", "mp", "mf", "f", "ff", "sf" }) {
        const String type = String::fromAscii(d);
        add(std::string("dynamic-") + d, "Dynamics", d, [type](Score* s) -> EngravingItem* {
            Dynamic* dynamic = Factory::createDynamic(s->dummy()->segment());
            dynamic->setDynamicType(type);
            return dynamic;
        });
    }
    const struct {
        const char* id;
        const char* label;
        HairpinType type;
    } hairpins[] = { { "crescendo", "&Crescendo", HairpinType::CRESC_HAIRPIN }, { "diminuendo", "&Diminuendo", HairpinType::DIM_HAIRPIN } };
    for (const auto& h : hairpins) {
        const HairpinType type = h.type;
        add(h.id, "Dynamics", h.label, [type](Score* s) -> EngravingItem* {
            Hairpin* hairpin = Factory::createHairpin(s->dummy());
            hairpin->setHairpinType(type);
            return hairpin;
        });
    }

    const struct {
        const char* id;
        const char* label;
        SpacerType type;
    } spacers[] = { { "spacer-down", "Space &Below Staff", SpacerType::DOWN }, { "spacer-up", "Space &Above Staff", SpacerType::UP },
                    { "spacer-fixed", "&Fixed Distance to Next Staff", SpacerType::FIXED } };
    for (const auto& sp : spacers) {
        const SpacerType type = sp.type;
        add(sp.id, "Spacers and Frames", sp.label, [type](Score* s) -> EngravingItem* {
            Spacer* spacer = Factory::createSpacer(s->dummy()->measure());
            spacer->setSpacerType(type);
            spacer->setGap(Spatium(3.0));
            return spacer;
        });
    }
    Entry frame;
    frame.id = "vertical-frame";
    frame.menu = "Spacers and Frames";
    frame.label = "&Vertical Frame Before Measure";
    list.push_back(frame);
    add("symbol-rest-z", "Symbols", "Old Quarter Rest (Z)", [](Score* s) -> EngravingItem* {
        Symbol* symbol = Factory::createSymbol(s->dummy());
        symbol->setSym(SymId::restQuarterZ);
        return symbol;
    });
    return list;
}

const std::vector<Entry>& entries()
{
    static const std::vector<Entry> list = makeEntries();
    return list;
}

const Entry* findEntry(const std::string& id)
{
    for (const Entry& e : entries()) {
        if (e.id == id) {
            return &e;
        }
    }
    return nullptr;
}

// --- Applying, as NotationInteraction ----------------------------------------------

class Applier
{
public:
    Applier(MasterScore* score)
        : m_score(score) {}

    EngravingItem* added = nullptr;     // the last element added
    bool any = false;

    void apply(EngravingItem* element, const Selection& sel)
    {
        if (sel.isRange()) {
            toRange(element, sel);
        } else {
            toList(element, sel);
        }
    }

private:
    void drop(EngravingItem* target, EngravingItem* element, track_idx_t track = muse::nidx)
    {
        // applyDropPaletteElement
        if (!target) {
            return;
        }
        EditData data;
        data.dropElement = element;
        data.track = track == muse::nidx ? target->track() : track;
        if (!target->acceptDrop(data)) {
            return;
        }
        XmlReader reader(element->mimeData());
        Fraction duration;
        PointF dragOffset;
        const ElementType type = EngravingItem::readType(reader, &dragOffset, &duration);
        data.dropElement = Factory::createItem(type, m_score->dummy());
        rw::RWRegister::reader()->readItem(data.dropElement, reader);
        data.dropElement->styleChanged();
        EngravingItem* e = target->drop(data);
        if (e && e->hasVoiceAssignmentProperties() && !target->hasVoiceAssignmentProperties()) {
            e->setInitialTrackAndVoiceAssignment(target->track(), false);
        }
        any = true;
        if (e) {
            added = e;
        }
    }

    void addLine(EngravingItem* element, staff_idx_t staff, Segment* start, Segment* end, track_idx_t track)
    {
        Spanner* spanner = toSpanner(element->clone());
        spanner->setScore(m_score);
        spanner->styleChanged();
        m_score->cmdAddSpanner(spanner, staff, start, end, false);
        if (spanner->hasVoiceAssignmentProperties()) {
            spanner->setInitialTrackAndVoiceAssignment(track, false);
        }
        any = true;
        added = spanner;
    }

    void toList(EngravingItem* element, const Selection& sel)
    {
        // applyPaletteElementToList
        ChordRest* cr1 = sel.firstChordRest();
        ChordRest* cr2 = sel.lastChordRest();
        const bool addSingle = cr1 && cr2 && (cr1 == cr2 || (sel.elements().size() == 2 && cr1->staffIdx() == cr2->staffIdx()));
        if (element->isSLine()) {
            if (!addSingle) {
                return;
            }
            if (element->isHairpin()) {
                Hairpin* hairpin = toHairpin(element->clone());
                hairpin->setScore(m_score);
                hairpin->styleChanged();
                m_score->addHairpin(hairpin, cr1, cr2);
                hairpin->setInitialTrackAndVoiceAssignment(cr1->track(), false);
                any = true;
                added = hairpin;
                return;
            }
            addLine(element, cr1->staffIdx(), cr1->segment(), cr2->nextSegmentAfterCR(SegmentType::ChordRest | SegmentType::EndBarLine
                                                                                    | SegmentType::Clef), cr1->track());
            return;
        }
        if (element->isArticulationFamily() && sel.elements().size() == 1) {
            // an articulation on an articulation: on its chord
            EngravingItem* e = sel.elements().front();
            if (e->isArticulationFamily()) {
                EngravingItem* chord = e->findAncestor(ElementType::CHORD);
                e = chord ? toChord(chord)->notes().front() : nullptr;
            }
            drop(e, element);
            return;
        }
        if ((element->isClef() || element->isTimeSig() || element->isKeySig()) && m_score->noteEntryMode()) {
            EngravingItem* e = m_score->inputState().cr();
            if (!e) {
                e = sel.elements().front();
            } else if (e->isChord()) {
                e = toChord(e)->notes().front();
            }
            drop(e, element);
            return;
        }
        bool unique = false;
        for (EngravingItem* target : filterTargetElements(sel, element, unique)) {
            drop(target, element);
        }
    }

    void toRange(EngravingItem* element, const Selection& sel)
    {
        // applyPaletteElementToRange
        bool measureAnchored = false;
        const std::vector<EngravingItem*> targets = filterTargetElements(sel, element, measureAnchored);
        if (measureAnchored) {
            for (EngravingItem* target : targets) {
                if (element->isBarLine()) {
                    drop(target->findMeasure(), element, target->track());
                } else {
                    drop(target, element);
                }
            }
            return;
        }
        if (element->isClef() || element->isKeySig() || element->isTimeSig()) {
            signatureToRange(element, sel);
            return;
        }
        if (element->isSLine()) {
            for (staff_idx_t i = sel.staffStart(); i < sel.staffEnd(); ++i) {
                addLine(element, i, sel.startSegment(), sel.endSegment(), staff2track(i));
                if (element->isVolta()) {
                    break; // for the whole system
                }
            }
            return;
        }
        if (element->isTextBase()) {
            // once, at the start of the selection
            Segment* first = sel.startSegment();
            if (element->systemFlag()) {
                drop(first->firstElementForNavigation(0), element);
            } else {
                for (staff_idx_t i = sel.staffStart(); i < sel.staffEnd(); ++i) {
                    drop(first->firstElementForNavigation(i), element);
                }
            }
            return;
        }
        Segment* end = sel.endSegment();
        const track_idx_t track2 = staff2track(sel.staffEnd());
        const track_idx_t track1 = staff2track(sel.staffStart());
        for (Segment* s = sel.startSegment(); s && s != end; s = s->next1()) {
            for (track_idx_t track = track1; track < track2; ++track) {
                EngravingItem* e = s->element(track);
                if (!e) {
                    continue;
                }
                if (e->isChord()) {
                    drop(toChord(e)->notes().front(), element);
                } else if (!e->isBarLine() || !(element->isArticulationOrFermata() || element->isSymbol())) {
                    drop(e, element);
                }
            }
            if (!element->placeMultiple()) {
                break;
            }
        }
    }

    void signatureToRange(EngravingItem* element, const Selection& sel)
    {
        Measure* m1 = sel.startSegment()->measure();
        Measure* m2 = sel.endSegment() ? sel.endSegment()->measure() : nullptr;
        if (m2 == m1 && sel.startSegment()->rtick().isZero()) {
            m2 = nullptr; // one whole measure: not restored after it
        } else if (m2) {
            m2 = m2->nextMeasureMM();
        }
        const staff_idx_t staff1 = sel.staffStart();
        const staff_idx_t staff2 = element->isClef() ? sel.staffEnd() : staff1 + 1;
        auto chordRestOrNote = [](Segment* segment, staff_idx_t staff) -> EngravingItem* {
            ChordRest* cr = toChordRest(segment->nextChordRest(staff2track(staff)));
            return cr && cr->isChord() ? static_cast<EngravingItem*>(toChord(cr)->upNote()) : cr;
        };
        for (staff_idx_t i = staff1; i < staff2; ++i) {
            EngravingItem* e1 = nullptr;
            EngravingItem* e2 = nullptr;
            if (element->isClef()) {
                if (sel.startSegment()->isChordRestType() && sel.startSegment()->rtick().isNotZero()) {
                    e1 = chordRestOrNote(sel.startSegment(), i);
                }
                if (sel.endSegment() && sel.endSegment()->segmentType() == SegmentType::ChordRest) {
                    e2 = chordRestOrNote(sel.endSegment(), i);
                }
            }
            // what was in effect at the end of the selection goes on after it
            if (m2 || e2) {
                const Staff* staff = m_score->staff(i);
                const Fraction tick2 = sel.endSegment()->tick();
                Item old;
                if (element->isClef()) {
                    Clef* clef = Factory::createClef(m_score->dummy()->segment());
                    clef->setClefType(staff->clef(tick2));
                    old.reset(clef);
                } else if (element->isKeySig()) {
                    KeySig* key = Factory::createKeySig(m_score->dummy()->segment());
                    key->setKeySigEvent(staff->keySigEvent(tick2));
                    key->setKey(key->concertKey());
                    old.reset(key);
                } else if (staff->timeSig(tick2)) {
                    TimeSig* time = Factory::createTimeSig(m_score->dummy()->segment());
                    time->setFrom(staff->timeSig(tick2));
                    old.reset(time);
                }
                if (old && e2) {
                    drop(e2, old.get());
                } else if (old) {
                    drop(m2, old.get(), staff2track(i));
                }
            }
            if (e1) {
                drop(e1, element);
            } else {
                drop(m1, element, staff2track(i));
            }
        }
    }

    MasterScore* m_score;
};

//! The note, rest or frame a text is for
EngravingItem* textTarget(const MasterScore* score)
{
    const Selection& sel = score->selection();
    if (sel.isRange()) {
        return sel.startSegment() ? sel.startSegment()->firstElementForNavigation(sel.staffStart()) : nullptr;
    }
    EngravingItem* e = sel.element();
    if (e && !e->isNote() && !e->isRest() && !e->isBox()) {
        if (EngravingItem* chord = e->findAncestor(ElementType::CHORD)) {
            return chord;
        }
        if (EngravingItem* box = e->findAncestor(ElementType::VBOX)) {
            return box;
        }
    }
    return e;
}

bool isTitleText(TextStyleType t)
{
    return t == TextStyleType::TITLE || t == TextStyleType::SUBTITLE || t == TextStyleType::COMPOSER || t == TextStyleType::LYRICIST;
}
}

std::vector<noqt::Addable> noqt::addables()
{
    std::vector<Addable> list;
    for (const Entry& e : entries()) {
        list.push_back({ e.id, e.menu, e.label });
    }
    return list;
}

bool noqt::Document::canAdd(const std::string& id) const
{
    const Entry* entry = findEntry(id);
    return entry && (isTitleText(entry->text) || hasSelection());
}

bool noqt::Document::addTimeSignature(int numerator, int denominator)
{
    if (numerator < 1 || numerator > 63 || denominator < 1 || denominator > 64 || (denominator & (denominator - 1)) != 0) {
        m->message = "A time signature is a fraction like 5/4";
        return false;
    }
    Item item(Factory::createTimeSig(m->score->dummy()->segment()));
    toTimeSig(item.get())->setSig(Fraction(numerator, denominator), TimeSigType::NORMAL);
    return m->applyElement(item.get());
}

bool noqt::Document::add(const std::string& id)
{
    const Entry* entry = findEntry(id);
    if (!entry) {
        return false;
    }
    m->endEditText();
    MasterScore* score = m->score;
    if (!canAdd(id)) {
        m->message = "Select where to add it first";
        return false;
    }
    if (entry->make) {
        Item item(entry->make(score));
        return m->applyElement(item.get());
    }
    if (entry->id == "vertical-frame") {
        EngravingItem* e = score->selection().isRange() ? nullptr : score->selection().element();
        MeasureBase* before = e && e->isBox() ? toMeasureBase(e) : nullptr;
        if (!before) {
            Measure* first = nullptr;
            Measure* last = nullptr;
            if (score->selection().isRange()) {
                score->selection().measureRange(&first, &last);
            } else if (e) {
                first = e->findMeasure();
            }
            before = first;
        }
        if (!before) {
            m->message = "Select a measure first";
            return false;
        }
        score->startCmd(TranslatableString("undoableAction", "Insert frame"));
        MeasureBase* frame = score->insertBox(ElementType::VBOX, before);
        score->endCmd();
        if (frame) {
            score->select(frame);
        }
        m->repaint();
        return frame != nullptr;
    }

    // a text (NotationInteraction::addText)
    EngravingItem* target = textTarget(score);
    const bool frameText = isTitleText(entry->text) || entry->text == TextStyleType::FRAME;
    if (frameText ? (entry->text == TextStyleType::FRAME && !(target && target->isBox()))
        : !(target && (target->isNote() || target->isRest() || target->isChord()))) {
        m->message = frameText ? "Select a frame first" : "Select a note or rest first";
        return false;
    }
    if (target && target->isChord()) {
        target = toChord(target)->upNote();
    }
    InputState& is = score->inputState();
    if (is.noteEntryMode()) {
        is.setNoteEntryMode(false);
        is.setSlur(nullptr);
    }
    score->startCmd(TranslatableString("undoableAction", "Add text"));
    TextBase* text = score->addText(entry->text, target);
    score->endCmd(!text);
    if (!text) {
        return false;
    }
    if (text->hasVoiceAssignmentProperties() && target) {
        text->setInitialTrackAndVoiceAssignment(target->track(), false);
    }
    m->startEditText(text);
    if (!text->xmlText().empty()) {
        text->selectAll(text->cursor()); // a tempo, a rehearsal mark: typing replaces it
    }
    m->repaint();
    return true;
}

bool noqt::Document::Impl::applyElement(EngravingItem* element)
{
    endEditText();
    MScore::setError(MsError::MS_NO_ERROR);
    const Selection sel = score->selection(); // as it is before
    if (sel.isNone()) {
        return false;
    }
    Applier applier(score);
    const size_t before = score->undoStack()->currentIndex();
    score->startCmd(TranslatableString("undoableAction", "Add notation"));
    applier.apply(element, sel);
    score->endCmd(!applier.any);
    if (MScore::_error != MsError::MS_NO_ERROR || !applier.any) {
        message = "That can't be added here";
        MScore::setError(MsError::MS_NO_ERROR);
    }
    if (score->undoStack()->currentIndex() == before) {
        return false;
    }
    if (applier.added && !score->noteEntryMode() && !sel.isRange() && applier.any) {
        EngravingItem* e = applier.added;
        if (e->isSpanner() && !toSpanner(e)->segmentsEmpty()) {
            e = toSpanner(e)->frontSegment();
        }
        if (!e->isSpanner() && e->explicitParent() && !e->explicitParent()->isType(ElementType::DUMMY)) {
            score->select(e, SelectType::SINGLE, 0);
        }
    }
    if (!score->inputState().noteEntryMode()) {
        score->inputState().update(score->selection());
    }
    repaint();
    return true;
}

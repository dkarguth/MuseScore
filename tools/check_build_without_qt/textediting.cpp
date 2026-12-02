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

//! Text editing for noqt::Document: lyrics, as MuseScore's NotationInteraction
//! (startEditText, editElement, navigateToLyrics, navigateToNextSyllable,
//! navigateToLyricsVerse, addMelisma, addLyricsVerse), whose code this follows.

#include "documentimpl.h"

#include <algorithm>

#include "engraving/dom/chord.h"
#include "engraving/dom/chordrest.h"
#include "engraving/dom/factory.h"
#include "engraving/dom/marker.h"
#include "engraving/dom/lyrics.h"
#include "engraving/dom/measure.h"
#include "engraving/dom/note.h"
#include "engraving/dom/page.h"
#include "engraving/dom/segment.h"
#include "engraving/dom/spanner.h"
#include "engraving/dom/utils.h"
#include "engraving/editing/textedit.h"
#include "global/types/translatablestring.h"

using namespace muse;
using namespace mu::engraving;
using noqt::detail::pageIndex;
using noqt::detail::pageOf;

// --- Editing state --------------------------------------------------------------

TextBase* noqt::Document::Impl::editedText() const
{
    EngravingItem* e = editData.element;
    if (e && e->isTextBase() && toTextBase(e)->cursor() && toTextBase(e)->cursor()->editing()) {
        return toTextBase(e);
    }
    return nullptr;
}

void noqt::Document::Impl::startEditText(TextBase* text)
{
    endEditText();
    score->select(text, SelectType::SINGLE, 0);
    editData.clear();
    editData.element = text;
    text->startEdit(editData);
    text->cursor()->moveCursorToEnd();
    verseNumber = text->isLyrics() ? newVerseNumber(toLyrics(text)) : String();
    if (!verseNumber.empty()) {
        score->startCmd(TranslatableString("undoableAction", "Add verse number"));
        text->insertText(editData, verseNumber);
        score->endCmd();
    }
}

String noqt::Document::Impl::newVerseNumber(const Lyrics* lyrics) const
{
    if (!autoVerseNumbers || !lyrics->xmlText().empty()) {
        return String();
    }
    const ChordRest* cr = lyrics->chordRest();
    for (Segment* s = score->firstSegment(SegmentType::ChordRest); s; s = s->next1(SegmentType::ChordRest)) {
        const EngravingItem* e = s->element(cr->track());
        if (e && e->isChord()) {
            if (e != cr) {
                return String(); // not the first note of the song
            }
            break;
        }
    }
    const int linesPerVerse = std::max(1, score->style().styleI(Sid::lyricsLinesPerVerse));
    if (lyrics->verse() % linesPerVerse != 0) {
        return String(); // another line of the same verse
    }
    if (lyrics->verse() == 0 && cr->lastVerse(lyrics->placement()) < linesPerVerse) {
        return String(); // the only verse, so far: numbered when there is a second
    }
    return String::number(lyrics->verse() / linesPerVerse + 1) + u". ";
}

//! Verse 1 gets its number when there is a second verse
static void numberFirstVerse(Score* score, const ChordRest* cr, PlacementV placement)
{
    Lyrics* first = cr->lyrics(0, placement);
    if (!first) {
        return;
    }
    const String plain = first->plainText();
    if (plain.empty() || plain.at(0).isDigit()) {
        return;
    }
    const String xml = first->xmlText();
    size_t pos = 0; // after the formatting the text starts with
    while (pos < xml.size() && xml.at(pos) == u'<') {
        const size_t end = xml.indexOf(u'>', pos);
        if (end == muse::nidx) {
            break;
        }
        pos = end + 1;
    }
    score->startCmd(TranslatableString("undoableAction", "Add verse number"));
    first->undoChangeProperty(Pid::TEXT, xml.left(pos) + u"1. " + xml.mid(pos));
    score->endCmd();
}

void noqt::Document::setAutoVerseNumbers(bool on)
{
    m->autoVerseNumbers = on;
}

void noqt::Document::Impl::endEditText()
{
    // as NotationInteraction::endEditText / doEndEditElement
    if (editData.element) {
        const bool editing = editedText() != nullptr;
        const String number = verseNumber;
        verseNumber.clear();
        if (editing) {
            TextBase* text = toTextBase(editData.element);
            ChordRest* cr = text->isLyrics() ? toLyrics(text)->chordRest() : nullptr;
            const PlacementV placement = text->placement();
            const bool onlyNumber = !number.empty() && text->plainText().trimmed() == number.trimmed();
            const bool laterVerse = !number.empty() && !onlyNumber && toLyrics(text)->verse() > 0;
            if (onlyNumber) {
                // nothing typed after the number: as an empty lyric
                score->startCmd(TranslatableString("undoableAction", "Keystroke edit"));
                text->selectAll(text->cursor());
                text->deleteSelectedText(editData);
                score->endCmd();
            }
            editData.element->endEdit(editData);
            if (laterVerse) {
                numberFirstVerse(score, cr, placement);
            }
        }
        editData.clear();
        if (editing) {
            score->update();
            repaint();
        }
    }
}

namespace {
//! Lyrics' look and place, carried over to new lyrics on other notes
struct LyricsStyle {
    track_idx_t track = 0;
    int verse = 0;
    PlacementV placement = PlacementV::BELOW;
    PropertyFlags placementFlags = PropertyFlags::STYLED;
    FontStyle fontStyle = FontStyle::Normal;
    PropertyFlags fontFlags = PropertyFlags::STYLED;
    TextStyleType styleType = TextStyleType::LYRICS_ODD;

    explicit LyricsStyle(const Lyrics* l)
        : track(l->track()), verse(l->verse()), placement(l->placement()), placementFlags(l->propertyFlags(Pid::PLACEMENT)),
        fontStyle(l->fontStyle()), fontFlags(l->propertyFlags(Pid::FONT_STYLE)), styleType(l->textStyleType()) {}

    Lyrics* create(ChordRest* cr, LyricsSyllabic syllabic, bool styleFromVerse = false) const
    {
        Lyrics* l = Factory::createLyrics(cr);
        l->setTrack(track);
        l->setParent(cr);
        l->setVerse(verse);
        l->setTextStyleType(styleFromVerse ? (l->isEven() ? TextStyleType::LYRICS_EVEN : TextStyleType::LYRICS_ODD) : styleType);
        l->setPlacement(placement);
        l->setPropertyFlags(Pid::PLACEMENT, placementFlags);
        l->setSyllabic(syllabic);
        l->setFontStyle(fontStyle);
        l->setPropertyFlags(Pid::FONT_STYLE, fontFlags);
        return l;
    }
};

//! Where a lyric is, taken before its edit ends (ending it removes an empty lyric,
//! as MuseScore: the pointer is then only good for comparing)
struct LyricsAt {
    LyricsStyle st;
    const Lyrics* lyrics;
    ChordRest* cr;
    Segment* segment;
    bool empty;
    PartialLyricsLine* prevPartialDash;

    explicit LyricsAt(Lyrics* l)
        : st(l), lyrics(l), cr(l->chordRest()), segment(l->segment()), empty(l->xmlText().empty()),
        prevPartialDash(findPrevPartialLyricsLineDash(l)) {}
};

void startCmd(Score* score, const char* name)
{
    score->startCmd(TranslatableString("undoableAction", name));
}

PartialLyricsLine* createPartialLine(Score* score, bool melisma, const LyricsStyle& st, const ChordRest* cr, Fraction ticks)
{
    PartialLyricsLine* line = Factory::createPartialLyricsLine(score->dummy());
    line->setIsEndMelisma(melisma);
    line->setVerse(st.verse);
    line->setPlacement(st.placement);
    line->setTick(cr->tick());
    line->setTicks(ticks);
    line->setTrack(cr->track());
    line->setTrack2(cr->track());
    return line;
}
}

// --- Starting and ending --------------------------------------------------------

//! startLyrics(), and startDSWords() (dsWords: in italics, with a segno where they begin)
bool noqt::Document::Impl::startLyricsIn(bool dsWords)
{
    Impl* m = this;
    // as NotationActionController::addText(LYRICS_ODD) and NotationInteraction::addText
    MasterScore* score = m->score;
    m->endEditText();
    const Selection& sel = score->selection();
    EngravingItem* item = nullptr;
    if (sel.isRange()) {
        item = sel.startSegment() ? sel.startSegment()->firstElementForNavigation(sel.staffStart()) : nullptr;
    } else {
        item = sel.element();
    }
    if (item && !(item->isNote() || item->isRest() || item->isChord() || item->isLyrics())) {
        // a stem, flag, accidental...: its chord
        item = item->findAncestor(ElementType::CHORD);
    }
    if (item && item->isChord()) {
        item = toChord(item)->upNote(); // Score::addText takes a note, rest or lyric
    }
    if (!item || !(item->isNote() || item->isRest() || item->isChord() || item->isLyrics())) {
        return false;
    }
    InputState& is = score->inputState();
    if (is.noteEntryMode()) {
        is.setNoteEntryMode(false);
        is.setSlur(nullptr);
        is.update(score->selection());
    }
    startCmd(score, "Add text");
    TextBase* text = score->addText(TextStyleType::LYRICS_ODD, item);
    if (!text) {
        score->endCmd(true);
        return false;
    }
    if (dsWords) {
        // "D.S. ", the whole lyric in italics as its own style (not only its characters'): the
        // syllables typed after it take it
        text->undoChangeProperty(Pid::TEXT, PropertyValue(String(u"D.S. ")));
        // below the staff, as hymnals print them (even where new lyrics go between the staves)
        if (text->placement() != PlacementV::BELOW) {
            text->undoChangeProperty(Pid::PLACEMENT, PropertyValue(PlacementV::BELOW), PropertyFlags::UNSTYLED);
        }
        int style = text->getProperty(Pid::FONT_STYLE).toInt();
        if (style == static_cast<int>(FontStyle::Undefined)) {
            style = 0;
        }
        text->undoChangeProperty(Pid::FONT_STYLE, PropertyValue(style | static_cast<int>(FontStyle::Italic)), PropertyFlags::UNSTYLED);
        bool hasSegno = false;
        for (const MeasureBase* mb = score->first(); mb && !hasSegno; mb = mb->next()) {
            for (const EngravingItem* e : mb->el()) {
                hasSegno = hasSegno || (e->isMarker() && toMarker(e)->markerType() == MarkerType::SEGNO);
            }
        }
        if (!hasSegno) {
            Measure* measure = toLyrics(text)->chordRest()->measure();
            Marker* segno = Factory::createMarker(measure);
            segno->setTrack(0);
            segno->setParent(measure);
            segno->setMarkerType(MarkerType::SEGNO);
            score->undoAddElement(segno);
        }
    }
    score->endCmd();
    m->startEditText(text);
    m->repaint();
    return true;
}

bool noqt::Document::startLyrics()
{
    return m->startLyricsIn(false);
}

bool noqt::Document::editTextAt(size_t page, double x, double y)
{
    if (!selectAt(page, x, y)) {
        return false;
    }
    EngravingItem* e = m->score->selection().element();
    if (!e || !e->isTextBase()) {
        return false;
    }
    m->startEditText(toTextBase(e));
    return true;
}

bool noqt::Document::isEditingText() const
{
    return m->editedText() != nullptr;
}

bool noqt::Document::isEditingLyrics() const
{
    const TextBase* t = m->editedText();
    return t && t->isLyrics();
}

void noqt::Document::endEditText()
{
    m->endEditText();
}

// --- Typing ------------------------------------------------------------------------

bool noqt::Document::textKey(TextKey key, bool shift, bool ctrl)
{
    // as NotationInteraction::editElement / doTextEdit
    TextBase* text = m->editedText();
    if (!text) {
        return false;
    }
    static const std::map<TextKey, int> KEYS = {
        { TextKey::Left, Key_Left }, { TextKey::Right, Key_Right }, { TextKey::Up, Key_Up }, { TextKey::Down, Key_Down },
        { TextKey::Home, Key_Home }, { TextKey::End, Key_End }, { TextKey::Backspace, Key_Backspace },
        { TextKey::Delete, Key_Delete }, { TextKey::Enter, Key_Return },
    };
    EditData& ed = m->editData;
    ed.key = KEYS.at(key);
    ed.modifiers = KeyboardModifiers();
    if (shift) {
        ed.modifiers |= ShiftModifier;
    }
    if (ctrl) {
        ed.modifiers |= ControlModifier;
    }
    ed.s.clear();
    const int before = m->score->undoStack()->currentIndex();
    startCmd(m->score, "Keystroke edit");
    if (!text->edit(ed)) {
        m->score->endCmd(true);
        return false;
    }
    m->score->endCmd();
    if (m->score->undoStack()->currentIndex() != before) {
        m->repaint();
    }
    return true;
}

bool noqt::Document::insertText(const std::string& utf8)
{
    // as NotationInteraction::editText (the committed string)
    TextBase* text = m->editedText();
    if (!text || utf8.empty()) {
        return false;
    }
    startCmd(m->score, "Edit text");
    // typing replaces the selected part, as TextBase::edit does (e.g. a lyric gone back to with
    // Backspace is all selected)
    if (text->cursor()->hasSelection()) {
        text->deleteSelectedText(m->editData);
    }
    text->insertText(m->editData, String::fromUtf8(utf8.c_str()));
    m->score->endCmd();
    m->repaint();
    return true;
}

bool noqt::Document::textCursorRect(PageRect& rect) const
{
    const TextBase* text = m->editedText();
    if (!text) {
        return false;
    }
    const size_t pi = pageIndex(m->score, pageOf(text));
    if (pi == SIZE_MAX) {
        return false;
    }
    // as EditModeRenderer::drawTextBase: the cursor rect is relative to the text
    const RectF r = text->cursor()->cursorRect().translated(text->pagePos());
    rect = { pi, r.x(), r.y(), r.width(), r.height() };
    return true;
}

// --- The mouse in the text ------------------------------------------------------------

static void moveTextCursor(MasterScore* score, TextBase* text, size_t pageIdx, double x, double y, bool extend)
{
    const PointF page = score->pages().at(pageIdx)->pos();
    // TextCursor::set() wants a point in the text, not under the last line's baseline
    const RectF box = text->ldata()->bbox();
    const PointF origin = text->canvasPos();
    const double e = 0.01;
    const double bottom = text->ldata()->blocks.empty() ? box.bottom() : text->ldata()->blocks.back().y();
    const double px = std::min(std::max(page.x() + x - origin.x(), box.left() + e), box.right() - e);
    const double py = std::max(std::min(page.y() + y - origin.y(), std::min(bottom, box.bottom()) - e), box.top() + e);
    text->cursor()->set(origin + PointF(px, py), extend ? TextCursor::MoveMode::KeepAnchor : TextCursor::MoveMode::MoveAnchor);
}

bool noqt::Document::textClick(size_t page, double x, double y, bool extend)
{
    TextBase* text = m->editedText();
    if (!text || page != pageIndex(m->score, pageOf(text))) {
        return false;
    }
    const double margin = m->score->style().spatium() * 0.5;
    if (!text->pageBoundingRect().adjusted(-margin, -margin, margin, margin).contains(PointF(x, y))) {
        return false;
    }
    moveTextCursor(m->score, text, page, x, y, extend);
    return true;
}

void noqt::Document::textDrag(size_t page, double x, double y)
{
    TextBase* text = m->editedText();
    if (text && page == pageIndex(m->score, pageOf(text))) {
        moveTextCursor(m->score, text, page, x, y, true);
    }
}

void noqt::Document::textSelectWord()
{
    if (TextBase* text = m->editedText()) {
        text->cursor()->selectWord();
        text->cursor()->updateCursorFormat();
    }
}

void noqt::Document::textSelectAll()
{
    if (TextBase* text = m->editedText()) {
        text->selectAll(text->cursor());
    }
}

std::vector<noqt::PageRect> noqt::Document::textSelectionRects() const
{
    // as EditModeRenderer::drawTextBase
    std::vector<PageRect> rects;
    const TextBase* text = m->editedText();
    const size_t page = text ? pageIndex(m->score, pageOf(text)) : SIZE_MAX;
    if (page == SIZE_MAX || !text->cursor()->hasSelection()) {
        return rects;
    }
    const TextCursor* cursor = text->cursor();
    size_t r1 = cursor->selectLine(), r2 = cursor->row(), c1 = cursor->selectColumn(), c2 = cursor->column();
    TextBase::sort(r1, c1, r2, c2);
    const std::vector<TextBlock>& blocks = text->ldata()->blocks;
    for (size_t row = r1; row <= r2 && row < blocks.size(); ++row) {
        const TextBlock& t = blocks[row];
        const int from = row == r1 ? static_cast<int>(c1) : 0;
        const int to = row == r2 ? static_cast<int>(c2) : static_cast<int>(t.columns());
        const RectF r = t.boundingRect(from, to, text).translated(0.0, t.y()).translated(text->pagePos());
        rects.push_back({ page, r.x(), r.y(), r.width(), r.height() });
    }
    return rects;
}

// --- Lyrics navigation ------------------------------------------------------------

namespace {
//! NotationInteraction::navigateToLyrics (from ScoreView::lyricsTab)
Lyrics* navigateToLyrics(Score* score, const LyricsAt& at, bool back, bool moveOnly, bool& selectAll)
{
    const LyricsStyle& st = at.st;
    Segment* segment = at.segment;

    Segment* nextSegment = segment;
    while ((nextSegment = back ? nextSegment->prev1(SegmentType::ChordRest) : nextSegment->next1(SegmentType::ChordRest))) {
        EngravingItem* el = nextSegment->element(st.track);
        if (!el) {
            continue;
        }
        if (el->isChord() || (el->isRest() && toChordRest(el)->lyrics(st.verse, st.placement))) {
            break;
        }
    }
    if (!nextSegment) {
        return nullptr;
    }

    // the lyrics we are moving from: this one, or one before it if spaces skipped chords
    Lyrics* fromLyrics = nullptr;
    if (!back) {
        for (; segment; segment = segment->prev1(SegmentType::ChordRest)) {
            ChordRest* cr = toChordRest(segment->element(st.track));
            if (cr && (fromLyrics = cr->lyrics(st.verse, st.placement))) {
                break;
            }
        }
    }

    ChordRest* cr = toChordRest(nextSegment->element(st.track));
    Lyrics* nextLyrics = cr->lyrics(st.verse, st.placement);
    const bool newLyrics = !nextLyrics;
    if (newLyrics) {
        nextLyrics = st.create(cr, LyricsSyllabic::SINGLE);
    }

    startCmd(score, "Navigate to lyrics");
    if (fromLyrics && !moveOnly) {
        // arrived by a space: it can begin a word, but has no hyphen before
        switch (nextLyrics->syllabic()) {
        case LyricsSyllabic::END:
            nextLyrics->undoChangeProperty(Pid::SYLLABIC, int(LyricsSyllabic::SINGLE));
            break;
        case LyricsSyllabic::MIDDLE:
            nextLyrics->undoChangeProperty(Pid::SYLLABIC, int(LyricsSyllabic::BEGIN));
            break;
        default:
            break;
        }
        // left by a space: it can end a word, but has no hyphen (or melisma) after
        switch (fromLyrics->syllabic()) {
        case LyricsSyllabic::BEGIN:
            fromLyrics->undoChangeProperty(Pid::SYLLABIC, int(LyricsSyllabic::SINGLE));
            break;
        case LyricsSyllabic::MIDDLE:
            fromLyrics->undoChangeProperty(Pid::SYLLABIC, int(LyricsSyllabic::END));
            break;
        default:
            break;
        }
        if (fromLyrics->separator() && !fromLyrics->separator()->isEndMelisma()) {
            fromLyrics->undoChangeProperty(Pid::LYRIC_TICKS, Fraction::fromTicks(0));
        }
    }
    if (newLyrics) {
        score->undoAddElement(nextLyrics);
    }
    score->endCmd();
    selectAll = !newLyrics; // an existing lyric: typing replaces it
    return nextLyrics;
}

//! NotationInteraction::navigateToNextSyllable
Lyrics* navigateToNextSyllable(Score* score, const LyricsAt& at)
{
    const LyricsStyle& st = at.st;
    ChordRest* initialCR = at.cr;
    const bool hasPrecedingRepeat = initialCR->hasPrecedingJumpItem();
    const bool hasFollowingRepeat = initialCR->hasFollowingJumpItem();
    track_idx_t toLyricTrack = st.track;
    Segment* segment = at.segment;

    // the next chord (or one in another voice of the staff that has a lyric of this verse)
    Segment* nextSegment = segment;
    while ((nextSegment = nextSegment->next1(SegmentType::ChordRest))) {
        EngravingItem* el = nextSegment->element(st.track);
        if (!el || !el->isChord()) {
            const track_idx_t strack = trackZeroVoice(st.track);
            for (track_idx_t t = strack; t < strack + VOICES; ++t) {
                el = nextSegment->element(t);
                if (el && el->isChord() && toChord(el)->lyrics(st.verse, st.placement)) {
                    toLyricTrack = t;
                    break;
                }
            }
        }
        if (el && el->isChord()) {
            break;
        }
    }
    if (!segmentsAreAdjacent(segment, nextSegment)) {
        nextSegment = nullptr;
    }
    if (!nextSegment && !hasFollowingRepeat && !hasPrecedingRepeat) {
        return nullptr;
    }

    PartialLyricsLine* prevPartialLyricsLine = at.prevPartialDash;

    // the lyrics we are moving from (this one, or an earlier one extended by several hyphens)
    Lyrics* fromLyrics = nullptr;
    Segment* curSeg = segment;
    while (segment && segmentsAreAdjacent(segment, curSeg)) {
        ChordRest* cr = toChordRest(segment->element(st.track));
        if (cr && (fromLyrics = cr->lyrics(st.verse, st.placement))) {
            break;
        }
        segment = segment->prev1(SegmentType::ChordRest);
    }

    if (!nextSegment) {
        startCmd(score, "Navigate to next syllable");
        if (fromLyrics && hasFollowingRepeat) {
            // a hyphen with no syllable after it, before a repeat
            switch (fromLyrics->syllabic()) {
            case LyricsSyllabic::SINGLE:
                fromLyrics->undoChangeProperty(Pid::SYLLABIC, int(LyricsSyllabic::BEGIN));
                break;
            case LyricsSyllabic::END:
                fromLyrics->undoChangeProperty(Pid::SYLLABIC, int(LyricsSyllabic::MIDDLE));
                break;
            default:
                break;
            }
            fromLyrics->undoChangeProperty(Pid::LYRIC_TICKS, Fraction(0, 1));
            score->setLayoutAll();
            score->endCmd();
            return nullptr; // stays on this lyric
        }
        score->endCmd();
        if (hasPrecedingRepeat) {
            // no lyrics before (after a repeat): an incoming partial hyphen
            startCmd(score, "Add partial lyrics dash");
            score->undoAddElement(createPartialLine(score, false, st, initialCR, Fraction(0, 1)));
            Lyrics* toLyrics = st.create(initialCR, LyricsSyllabic::END);
            score->undoAddElement(toLyrics);
            score->endCmd();
            return toLyrics;
        }
        return nullptr;
    }

    startCmd(score, "Navigate to next syllable");
    ChordRest* cr = toChordRest(nextSegment->element(toLyricTrack));
    Lyrics* toLyrics = cr ? cr->lyrics(st.verse, st.placement) : nullptr;
    if (!toLyrics && !cr) {
        score->endCmd();
        return nullptr;
    }
    if (!toLyrics) {
        const track_idx_t strack = trackZeroVoice(st.track);
        for (track_idx_t t = strack; t < strack + VOICES; ++t) {
            if (t == st.track) {
                continue;
            }
            cr = toChordRest(nextSegment->element(t));
            if (cr && (toLyrics = cr->lyrics(st.verse, st.placement))) {
                break;
            }
        }
    }
    // a partial hyphen at the start of a measure after a repeat: no lyrics to go to
    toLyrics = hasPrecedingRepeat && !fromLyrics ? nullptr : toLyrics;
    cr = !toLyrics ? toChordRest(nextSegment->element(st.track)) : cr;

    // no hyphens between repeat sections that don't follow each other (1st ending -> 2nd)
    if (cr && fromLyrics) {
        Measure* toMeasure = cr->measure();
        Measure* fromMeasure = fromLyrics->measure();
        if (toMeasure != fromMeasure && fromMeasure->lastChordRest(st.track)->hasFollowingJumpItem()) {
            const std::vector<Measure*> previousRepeats = findPreviousRepeatMeasures(toMeasure);
            if (!previousRepeats.empty() && !muse::contains(previousRepeats, fromMeasure)) {
                fromLyrics = nullptr;
            }
        }
    }

    const bool newLyrics = !toLyrics;
    if (!toLyrics || hasPrecedingRepeat) {
        ChordRest* target = hasPrecedingRepeat && !prevPartialLyricsLine && at.empty ? initialCR : cr;
        toLyrics = st.create(target, LyricsSyllabic::END);
    } else if (toLyrics->syllabic() == LyricsSyllabic::BEGIN) {
        // arrived by a hyphen: neither the first nor a lone syllable
        toLyrics->undoChangeProperty(Pid::SYLLABIC, int(LyricsSyllabic::MIDDLE));
    } else if (toLyrics->syllabic() == LyricsSyllabic::SINGLE) {
        toLyrics->undoChangeProperty(Pid::SYLLABIC, int(LyricsSyllabic::END));
    }

    if (fromLyrics) {
        // left by a hyphen: neither the last nor a lone syllable, and no melisma
        switch (fromLyrics->syllabic()) {
        case LyricsSyllabic::SINGLE:
            fromLyrics->undoChangeProperty(Pid::SYLLABIC, int(LyricsSyllabic::BEGIN));
            break;
        case LyricsSyllabic::END:
            fromLyrics->undoChangeProperty(Pid::SYLLABIC, int(LyricsSyllabic::MIDDLE));
            break;
        default:
            break;
        }
        fromLyrics->undoChangeProperty(Pid::LYRIC_TICKS, Fraction(0, 1));
    } else if (hasPrecedingRepeat && !prevPartialLyricsLine) {
        score->undoAddElement(createPartialLine(score, false, st, initialCR, Fraction(0, 1)));
    } else if (prevPartialLyricsLine) {
        prevPartialLyricsLine->undoMoveEnd(cr->tick() - prevPartialLyricsLine->tick2());
        score->undoAddElement(prevPartialLyricsLine);
        prevPartialLyricsLine->triggerLayout();
    }
    if (newLyrics || hasPrecedingRepeat) {
        score->undoAddElement(toLyrics);
    }
    score->endCmd();
    return toLyrics;
}

//! NotationInteraction::navigateToLyricsVerse (from ScoreView::lyricsUpDown)
Lyrics* navigateToLyricsVerse(Score* score, const LyricsAt& at, bool up)
{
    LyricsStyle st = at.st;
    ChordRest* cr = at.cr;
    if (up) {
        if (st.verse == 0) {
            return nullptr;
        }
        --st.verse;
    } else if (++st.verse > cr->lastVerse(st.placement)) {
        return nullptr;
    }
    Lyrics* target = cr->lyrics(st.verse, st.placement);
    if (!target) {
        target = st.create(cr, LyricsSyllabic::SINGLE);
        startCmd(score, "Navigate to verse");
        score->undoAddElement(target);
        score->endCmd();
    }
    return target;
}

//! Return, as on a typewriter: the next verse, at the first note of this one's lyrics in
//! this voice (the first chord there, if they have none)
Lyrics* navigateToNextVerseStart(Score* score, const LyricsAt& at)
{
    LyricsStyle st = at.st;
    ChordRest* first = nullptr;
    ChordRest* firstChord = nullptr;
    for (Segment* s = score->firstSegment(SegmentType::ChordRest); s && !first; s = s->next1(SegmentType::ChordRest)) {
        EngravingItem* e = s->element(st.track);
        if (!e || !e->isChord()) {
            continue;
        }
        ChordRest* cr = toChordRest(e);
        if (!firstChord) {
            firstChord = cr;
        }
        if (cr->lyrics(st.verse, st.placement)) {
            first = cr;
        }
    }
    if (!first) {
        first = firstChord;
    }
    if (!first) {
        return nullptr;
    }
    ++st.verse;
    Lyrics* target = first->lyrics(st.verse, st.placement);
    if (!target) {
        target = st.create(first, LyricsSyllabic::SINGLE, true);
        startCmd(score, "Add lyrics verse");
        score->undoAddElement(target);
        score->endCmd();
    }
    return target;
}

//! NotationInteraction::addLyricsVerse (from ScoreView::lyricsReturn)
Lyrics* addLyricsVerse(Score* score, const LyricsAt& at)
{
    LyricsStyle st = at.st;
    ++st.verse;
    startCmd(score, "Add lyrics verse");
    Lyrics* added = st.create(at.cr, LyricsSyllabic::SINGLE, true);
    score->undoAddElement(added);
    score->endCmd();
    return added;
}

//! NotationInteraction::addMelisma (from ScoreView::lyricsUnderscore). Returns the
//! lyrics to edit next; the current one again if the melisma ends here.
Lyrics* addMelisma(Score* score, const LyricsAt& at)
{
    const LyricsStyle& st = at.st;
    ChordRest* initialCR = at.cr;
    const bool hasPrecedingRepeat = initialCR->hasPrecedingJumpItem();
    Segment* segment = at.segment;
    const Fraction endTick = segment->tick(); // a previous melisma cannot extend beyond this

    Segment* nextSegment = segment;
    while ((nextSegment = nextSegment->next1(SegmentType::ChordRest))) {
        EngravingItem* el = nextSegment->element(st.track);
        if (el && el->isChord()) {
            break;
        }
    }
    if (!segmentsAreAdjacent(segment, nextSegment)) {
        nextSegment = nullptr;
    }

    // the lyrics we are moving from (this one, or an earlier one extended by several underscores)
    Segment* curSeg = segment;
    Lyrics* fromLyrics = nullptr;
    PartialLyricsLine* prevPartialLyricsLine = nullptr;
    while (segment && segmentsAreAdjacent(segment, curSeg)) {
        ChordRest* cr = toChordRest(segment->element(st.track));
        if (cr) {
            fromLyrics = cr->lyrics(st.verse, st.placement);
            if (fromLyrics) {
                break;
            }
            // a partial melisma to extend
            for (auto& sp : score->spannerMap().findOverlapping(cr->tick().ticks(), cr->endTick().ticks())) {
                if (!sp.value->isPartialLyricsLine() || sp.value->staffIdx() != cr->staffIdx()) {
                    continue;
                }
                PartialLyricsLine* line = toPartialLyricsLine(sp.value);
                if (line->verse() == st.verse && line->placement() == st.placement && line->isEndMelisma()) {
                    prevPartialLyricsLine = line;
                    break;
                }
            }
            if (prevPartialLyricsLine) {
                break;
            }
        }
        segment = segment->prev1(SegmentType::ChordRest);
        EngravingItem* e = segment ? segment->element(st.track) : nullptr;
        if (e && !e->isChord()) {
            break; // a rest stops the melisma
        }
    }

    // a one-chord melisma so far: a temporary length, until the next chord is reached
    if (fromLyrics && fromLyrics == at.lyrics && nextSegment) {
        startCmd(score, "Enter lyrics extension line");
        fromLyrics->undoChangeProperty(Pid::LYRIC_TICKS, Lyrics::TEMP_MELISMA_TICKS);
        score->setLayoutAll();
        score->endCmd();
    }

    auto partialLineEnd = [&]() -> Fraction {
        Segment* endSegment = segment;
        while (endSegment && endSegment->tick() < endTick) {
            endSegment = endSegment->nextCR(st.track, true);
        }
        EngravingItem* el = endSegment ? endSegment->element(st.track) : nullptr;
        if (endSegment && endSegment->tick() == endTick && el && el->isChord()) {
            Segment* chordSeg = endSegment;
            Chord* chord = toChord(el);
            endSegment = chordSeg->nextCR(st.track, false);
            if (!endSegment || endSegment->tick() > chord->endTick()) {
                endSegment = chordSeg;
                while (endSegment && endSegment->tick() < chord->endTick()) {
                    endSegment = endSegment->nextCR(muse::nidx, true);
                }
            }
        }
        return endSegment ? endSegment->tick() : score->endTick();
    };

    if (!nextSegment) {
        // the end of the melisma (no chord follows)
        startCmd(score, "Enter lyrics extension line");
        if (fromLyrics) {
            if (fromLyrics->syllabic() != LyricsSyllabic::SINGLE && fromLyrics->syllabic() != LyricsSyllabic::END) {
                fromLyrics->undoChangeProperty(Pid::SYLLABIC, int(LyricsSyllabic::END));
            }
            if (fromLyrics->segment()->tick() < endTick
                || (endTick + initialCR->actualTicks() == segment->measure()->endTick() && initialCR->hasFollowingJumpItem())) {
                const Fraction ticks = std::max(endTick - fromLyrics->segment()->tick(), Lyrics::TEMP_MELISMA_TICKS);
                fromLyrics->undoChangeProperty(Pid::LYRIC_TICKS, ticks);
            }
        }
        if (hasPrecedingRepeat && !prevPartialLyricsLine) {
            score->undoAddElement(createPartialLine(score, true, st, initialCR, initialCR->ticks()));
        } else if (prevPartialLyricsLine) {
            prevPartialLyricsLine->undoMoveEnd(partialLineEnd() - prevPartialLyricsLine->tick2());
        }
        score->setLayoutAll();
        score->endCmd();
        return nullptr;
    }

    ChordRest* nextCR = toChordRest(nextSegment->element(st.track));
    // no melisma lines between repeat sections that don't follow each other
    if (nextCR && fromLyrics) {
        Measure* toMeasure = nextCR->measure();
        Measure* fromMeasure = fromLyrics->measure();
        if (toMeasure != fromMeasure && fromMeasure->lastChordRest(st.track)->hasFollowingJumpItem()) {
            const std::vector<Measure*> previousRepeats = findPreviousRepeatMeasures(toMeasure);
            if (!previousRepeats.empty() && !muse::contains(previousRepeats, fromMeasure)) {
                fromLyrics = nullptr;
            }
        }
    }

    startCmd(score, "Enter lyrics extension line");
    Lyrics* toLyrics = nextCR->lyrics(st.verse, st.placement);
    const bool newLyrics = !toLyrics;
    if (!toLyrics) {
        toLyrics = st.create(nextCR, LyricsSyllabic::SINGLE, true);
    } else if (toLyrics->syllabic() == LyricsSyllabic::MIDDLE) {
        // arrived by an underscore: no hyphen before
        toLyrics->undoChangeProperty(Pid::SYLLABIC, int(LyricsSyllabic::BEGIN));
    } else if (toLyrics->syllabic() == LyricsSyllabic::END) {
        toLyrics->undoChangeProperty(Pid::SYLLABIC, int(LyricsSyllabic::SINGLE));
    }
    if (fromLyrics) {
        // left by an underscore: no hyphen after, and its melisma ends before toLyrics
        if (fromLyrics->syllabic() != LyricsSyllabic::SINGLE && fromLyrics->syllabic() != LyricsSyllabic::END) {
            fromLyrics->undoChangeProperty(Pid::SYLLABIC, int(LyricsSyllabic::END));
        }
        if (fromLyrics->segment()->tick() < endTick) {
            fromLyrics->undoChangeProperty(Pid::LYRIC_TICKS, endTick - fromLyrics->segment()->tick());
        }
    } else if (hasPrecedingRepeat && !prevPartialLyricsLine) {
        score->undoAddElement(createPartialLine(score, true, st, initialCR, initialCR->ticks()));
    } else if (prevPartialLyricsLine) {
        prevPartialLyricsLine->undoMoveEnd(partialLineEnd() - prevPartialLyricsLine->tick2());
        prevPartialLyricsLine->triggerLayout();
    }
    score->endCmd();

    startCmd(score, "Enter lyrics extension line");
    if (newLyrics) {
        score->undoAddElement(toLyrics);
    }
    score->endCmd();
    return toLyrics;
}
}

bool noqt::Document::lyricsMove(LyricsMove move)
{
    TextBase* text = m->editedText();
    if (!text || !text->isLyrics()) {
        return false;
    }
    const LyricsAt at(toLyrics(text)); // before the edit ends: that removes an empty lyric
    MasterScore* score = m->score;
    m->endEditText(); // as MuseScore: the edit ends before moving

    Lyrics* target = nullptr;
    bool selectAll = true;
    switch (move) {
    case LyricsMove::NextWord:
    case LyricsMove::PrevWord:
    case LyricsMove::Next:
    case LyricsMove::Prev: {
        const bool back = move == LyricsMove::PrevWord || move == LyricsMove::Prev;
        const bool moveOnly = move != LyricsMove::NextWord;
        target = navigateToLyrics(score, at, back, moveOnly, selectAll);
        break;
    }
    case LyricsMove::NextSyllable:
        target = navigateToNextSyllable(score, at);
        break;
    case LyricsMove::Melisma:
        target = addMelisma(score, at);
        break;
    case LyricsMove::VerseUp:
    case LyricsMove::VerseDown:
        target = navigateToLyricsVerse(score, at, move == LyricsMove::VerseUp);
        break;
    case LyricsMove::AddVerse:
        target = addLyricsVerse(score, at);
        selectAll = false;
        break;
    case LyricsMove::NextVerse:
        target = navigateToNextVerseStart(score, at);
        break;
    }
    score->setLayoutAll();
    score->update();
    if (!target) {
        // nowhere to go (e.g. the end of the score): keep editing where we were,
        // if that lyric is still there
        if (Lyrics* still = at.cr->lyrics(at.st.verse, at.st.placement)) {
            m->startEditText(still);
        }
        m->repaint();
        return false;
    }
    m->startEditText(target);
    // a new syllable of a line in its own bold/italics (e.g. the D.S. words) is typed in them too
    const bool sameLine = move != LyricsMove::VerseUp && move != LyricsMove::VerseDown && move != LyricsMove::AddVerse
                          && move != LyricsMove::NextVerse;
    if (sameLine && target->xmlText().isEmpty() && at.st.fontFlags == PropertyFlags::UNSTYLED) {
        const int style = static_cast<int>(at.st.fontStyle);
        target->cursor()->setFormat(FormatId::Bold, (style & static_cast<int>(FontStyle::Bold)) != 0);
        target->cursor()->setFormat(FormatId::Italic, (style & static_cast<int>(FontStyle::Italic)) != 0);
        target->cursor()->setFormat(FormatId::Underline, (style & static_cast<int>(FontStyle::Underline)) != 0);
    }
    // (not a verse number just put in a new lyric: typing goes after it)
    if (selectAll && m->verseNumber.empty()) {
        target->selectAll(target->cursor());
    }
    m->repaint();
    return true;
}

bool noqt::Document::startDSWords()
{
    // a lyric for the words sung after the D.S., as hymnals print them: in italics, starting
    // with "D.S." (Convert to Slides finds them so), with a segno where they begin
    return m->startLyricsIn(true);
}

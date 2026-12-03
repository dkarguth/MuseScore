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

//! Runs editing commands on a score, as the composer's keys would, and prints
//! the notes that result: a check of the engine's editing without a UI.
//!
//!   noqt_edit_test [score.mscz | new] command... [--save out.mscz]
//!
//! Commands are the composer's action names (note-input, duration-8, triplet,
//! slur, c, shift+c, ...); "select:STAFF:N" selects the Nth chord or rest of a
//! staff (from 0). Lyrics: lyrics (Ctrl+L), type:TEXT, space, shift+space, hyphen,
//! underscore, up, down, enter, left, right, home, end, backspace, del, end-edit.
//! After each command the selection is printed.

#include <cstdio>
#include <cstdlib>
#include <map>
#include <string>

#include "noqtengine.h"

using noqt::Command;

static const std::map<std::string, Command> COMMANDS = {
    { "next-chord", Command::NextChord }, { "prev-chord", Command::PrevChord },
    { "next-measure", Command::NextMeasure }, { "prev-measure", Command::PrevMeasure },
    { "up-chord", Command::UpInChord }, { "down-chord", Command::DownInChord },
    { "next-staff", Command::NextStaff }, { "prev-staff", Command::PrevStaff },
    { "extend-next-chord", Command::ExtendNextChord }, { "extend-prev-chord", Command::ExtendPrevChord },
    { "extend-next-measure", Command::ExtendNextMeasure }, { "extend-prev-measure", Command::ExtendPrevMeasure },
    { "escape", Command::Escape },
    { "pitch-up", Command::PitchUp }, { "pitch-down", Command::PitchDown },
    { "octave-up", Command::OctaveUp }, { "octave-down", Command::OctaveDown },
    { "delete", Command::Delete },
    { "sharp", Command::Sharp }, { "flat", Command::Flat }, { "natural", Command::Natural },
    { "double-sharp", Command::DoubleSharp }, { "double-flat", Command::DoubleFlat },
    { "tie", Command::Tie }, { "dot", Command::Dot },
    { "voice-1", Command::Voice1 }, { "voice-2", Command::Voice2 }, { "voice-3", Command::Voice3 }, { "voice-4", Command::Voice4 },
    { "duration-64", Command::Duration64 }, { "duration-32", Command::Duration32 }, { "duration-16", Command::Duration16 },
    { "duration-8", Command::Duration8 }, { "duration-4", Command::Duration4 }, { "duration-2", Command::Duration2 },
    { "duration-1", Command::Duration1 }, { "duration-breve", Command::DurationBreve },
    { "note-input", Command::ToggleNoteInput }, { "rest", Command::Rest },
    { "c", Command::NoteC }, { "d", Command::NoteD }, { "e", Command::NoteE }, { "f", Command::NoteF },
    { "g", Command::NoteG }, { "a", Command::NoteA }, { "b", Command::NoteB },
    { "shift+c", Command::ChordC }, { "shift+d", Command::ChordD }, { "shift+e", Command::ChordE }, { "shift+f", Command::ChordF },
    { "shift+g", Command::ChordG }, { "shift+a", Command::ChordA }, { "shift+b", Command::ChordB },
    { "append-measure", Command::AppendMeasure }, { "insert-measure", Command::InsertMeasure },
    { "delete-measures", Command::DeleteMeasures },
    { "copy", Command::Copy }, { "cut", Command::Cut }, { "paste", Command::Paste }, { "select-all", Command::SelectAll },
    { "repeat-selection", Command::RepeatSelection },
    { "slur", Command::Slur }, { "flip", Command::Flip },
    { "duplet", Command::Tuplet2 }, { "triplet", Command::Tuplet3 }, { "quadruplet", Command::Tuplet4 },
    { "quintuplet", Command::Tuplet5 }, { "sextuplet", Command::Tuplet6 }, { "septuplet", Command::Tuplet7 },
    { "octuplet", Command::Tuplet8 }, { "nonuplet", Command::Tuplet9 },
    { "system-break", Command::SystemBreak }, { "page-break", Command::PageBreak }, { "split-measure", Command::SplitMeasure },
    { "split-measure-system-break", Command::SplitMeasureSystemBreak }, { "join-measures", Command::JoinMeasures },
    { "time-delete", Command::TimeDelete }, { "mark-chorus-start", Command::MarkChorusStart }, { "implode", Command::Implode },
    { "double-stem", Command::DoubleStem }, { "toggle-visible", Command::ToggleVisible }, { "break-beams", Command::BreakBeams },
    { "auto-beams", Command::AutoBeams }, { "select-similar", Command::SelectSimilar },
    { "select-similar-staff", Command::SelectSimilarStaff }, { "fill-title-frame", Command::FillTitleFrame },
    { "double-duration", Command::DoubleDuration }, { "halve-duration", Command::HalveDuration },
};

using LM = noqt::Document::LyricsMove;
static const std::map<std::string, LM> LYRICS_MOVES = {
    { "space", LM::NextWord }, { "shift+space", LM::PrevWord }, { "hyphen", LM::NextSyllable }, { "underscore", LM::Melisma },
    { "up", LM::VerseUp }, { "down", LM::VerseDown }, { "enter", LM::NextVerse }, { "add-verse", LM::AddVerse }, { "prev", LM::Prev }, { "next", LM::Next },
};
using TK = noqt::Document::TextKey;
static const std::map<std::string, TK> TEXT_KEYS = {
    { "left", TK::Left }, { "right", TK::Right }, { "home", TK::Home }, { "end", TK::End }, { "backspace", TK::Backspace },
    { "del", TK::Delete },
};

static const char* const NAMES[12] = { "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" };

int main(int argc, char** argv)
{
    if (argc < 2) {
        std::fprintf(stderr, "usage: %s score.mscz|new command... [--save out.mscz]\n", argv[0]);
        return 2;
    }
    std::string error;
    if (!noqt::initEngine(noqt::EngineOptions(), error)) {
        std::fprintf(stderr, "%s\n", error.c_str());
        return 2;
    }
    const std::string source = argv[1];
    std::unique_ptr<noqt::Document> doc = source == "new"
                                          ? noqt::Document::create(noqt::NewScoreOptions(), error)
                                          : noqt::Document::open(source, error);
    if (!doc) {
        std::fprintf(stderr, "can't open %s: %s\n", source.c_str(), error.c_str());
        return 1;
    }

    for (int i = 2; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--save" && i + 1 < argc) {
            if (!doc->save(argv[++i], error)) {
                std::fprintf(stderr, "can't save: %s\n", error.c_str());
                return 1;
            }
            continue;
        }
        bool ok = false;
        if (arg.rfind("select:", 0) == 0) {
            int staff = 0, n = 0;
            ok = std::sscanf(arg.c_str(), "select:%d:%d", &staff, &n) == 2 && doc->selectChordRest(static_cast<size_t>(staff),
                                                                                                    static_cast<size_t>(n));
        } else if (arg == "lyrics") {
            ok = doc->startLyrics();
        } else if (arg.rfind("type:", 0) == 0) {
            ok = doc->insertText(arg.substr(5));
        } else if (LYRICS_MOVES.count(arg)) {
            ok = doc->lyricsMove(LYRICS_MOVES.at(arg));
        } else if (TEXT_KEYS.count(arg)) {
            // as the composer: Left/Right past the ends of a lyric move to the next one
            ok = doc->textKey(TEXT_KEYS.at(arg), false, false);
            if (!ok && doc->isEditingLyrics() && (arg == "left" || arg == "right")) {
                ok = doc->lyricsMove(arg == "left" ? noqt::Document::LyricsMove::Prev : noqt::Document::LyricsMove::Next);
            }
        } else if (arg == "props") {
            // the selection's properties, as the panel would show them
            for (const noqt::Property& p : doc->selectionProperties()) {
                std::printf("  %-14s %-18s %s%s%s\n", p.section.c_str(), p.id.c_str(),
                            p.kind == noqt::Property::Kind::Toggle ? (p.on ? "on" : "off")
                            : p.kind == noqt::Property::Kind::Number ? std::to_string(p.number).c_str()
                            : p.kind == noqt::Property::Kind::Choice ? (p.choice < 0 ? "?" : p.choices[size_t(p.choice)].c_str())
                            : p.text.c_str(), p.mixed ? " (mixed)" : "", p.isDefault ? "" : " *");
            }
            ok = true;
        } else if (arg.rfind("set:", 0) == 0) {
            // set:ID=VALUE (a choice by its name)
            const size_t eq = arg.find('=');
            const std::string id = arg.substr(4, eq - 4), value = arg.substr(eq + 1);
            for (noqt::Property p : doc->selectionProperties()) {
                if (p.id == id) {
                    p.on = value == "on";
                    p.number = std::atof(value.c_str());
                    p.text = value;
                    for (size_t c = 0; c < p.choices.size(); ++c) {
                        if (p.choices[c] == value) {
                            p.choice = static_cast<int>(c);
                        }
                    }
                    ok = doc->setSelectionProperty(p);
                }
            }
        } else if (arg.rfind("reset:", 0) == 0) {
            ok = doc->resetSelectionProperty(arg.substr(6));
        } else if (arg.rfind("style:", 0) == 0) {
            // style:ID=VALUE
            const size_t eq = arg.find('=');
            const std::string id = arg.substr(6, eq - 6), value = arg.substr(eq + 1);
            std::vector<noqt::Property> all = doc->searchStyles(id, 5000);
            for (const std::string& page : noqt::stylePages()) {
                const std::vector<noqt::Property> list = doc->styleProperties(page);
                all.insert(all.end(), list.begin(), list.end());
            }
            for (noqt::Property p : all) {
                if (p.id == id && !ok) {
                    p.on = value == "on";
                    p.number = std::atof(value.c_str());
                    p.text = value;
                    for (size_t c = 0; c < p.choices.size(); ++c) {
                        if (p.choices[c] == value) {
                            p.choice = static_cast<int>(c);
                        }
                    }
                    ok = doc->setStyleProperty(p);
                }
            }
        } else if (arg.rfind("resetstyle:", 0) == 0) {
            ok = doc->resetStyleProperty(arg.substr(11));
        } else if (arg == "styles" || arg.rfind("find:", 0) == 0) {
            std::vector<noqt::Property> all;
            if (arg == "styles") {
                for (const std::string& page : noqt::stylePages()) {
                    const std::vector<noqt::Property> list = doc->styleProperties(page);
                    all.insert(all.end(), list.begin(), list.end());
                }
            } else {
                all = doc->searchStyles(arg.substr(5), 60);
            }
            for (const noqt::Property& p : all) {
                std::printf("S %s\t%s\t%s\t%d\t%d\t%s|%s\n", p.id.c_str(),
                            p.kind == noqt::Property::Kind::Toggle ? (p.on ? "on" : "off")
                            : p.kind == noqt::Property::Kind::Number ? std::to_string(p.number).c_str()
                            : p.kind == noqt::Property::Kind::Choice ? (p.choice < 0 ? "?" : p.choices[size_t(p.choice)].c_str())
                            : p.text.c_str(), p.mixed ? "mixed" : "", p.isDefault ? 1 : 0, int(p.kind), p.section.c_str(), p.label.c_str());
                for (const std::string& c : p.choices) {
                    std::printf("C %s\t%s\n", p.id.c_str(), c.c_str());
                }
            }
            ok = true;
        } else if (arg == "begin-style") {
            doc->beginStyleEdit();
            ok = true;
        } else if (arg == "cancel-style" || arg == "keep-style") {
            doc->endStyleEdit(arg == "keep-style");
            ok = true;
        } else if (arg == "fonts") {
            for (const std::string& f : noqt::fontFamilies()) {
                std::printf("F %s\n", f.c_str());
            }
            ok = true;
        } else if (arg.rfind("pdf:", 0) == 0) {
            ok = doc->exportPdf(arg.substr(4), 0, doc->pageCount() - 1, error);
        } else if (arg.rfind("png:", 0) == 0) {
            // png:DPI:t|o[g][m]:PATH
            noqt::PictureOptions o;
            const size_t c1 = arg.find(':', 4), c2 = arg.find(':', c1 + 1);
            o.dpi = std::atof(arg.c_str() + 4);
            const std::string flags = arg.substr(c1 + 1, c2 - c1 - 1);
            o.transparent = flags.find('t') != std::string::npos;
            o.grayscale = flags.find('g') != std::string::npos;
            o.trim = flags.find('m') != std::string::npos;
            o.trimMargin = 10;
            ok = doc->exportPng(arg.substr(c2 + 1), 0, o, error);
        } else if (arg.rfind("slides:", 0) == 0) {
            // slides:VERSES:PATH (0: as detected), other options as they are at first
            const noqt::SlidesInfo info = doc->slidesInfo();
            std::printf("lyric lines %d, lines per verse %d, chorus in measure %d, repeats %d\n", info.lyricLines, info.linesPerVerse,
                        info.chorusMeasure, info.hasRepeats);
            noqt::SlidesOptions o;
            const int verses = std::atoi(arg.c_str() + 7);
            o.linesPerVerse = info.linesPerVerse;
            o.verses = verses > 0 ? verses : (info.lyricLines + info.linesPerVerse - 1) / info.linesPerVerse;
            o.expandRepeats = info.hasRepeats;
            o.chorusOnNewSlide = info.chorusMeasure > 0;
            ok = doc->saveSlides(o, arg.substr(arg.find(':', 7) + 1), error);
        } else if (arg.rfind("present:", 0) == 0) {
            // present:FORMATS[,once]:FOLDER, e.g. present:pptx,ppt,pdf,png:/tmp/out
            const size_t c2 = arg.find(':', 8);
            const std::string formats = "," + arg.substr(8, c2 - 8) + ",";
            noqt::PresentationOptions o;
            o.pptx = formats.find(",pptx,") != std::string::npos;
            o.ppt = formats.find(",ppt,") != std::string::npos;
            o.pdf = formats.find(",pdf,") != std::string::npos;
            o.png = formats.find(",png,") != std::string::npos;
            o.chorusOnce = formats.find(",once,") != std::string::npos;
            o.dpi = 150;
            for (const std::string& f : { std::string("600"), std::string("300"), std::string("1200") }) {
                if (formats.find("," + f + ",") != std::string::npos) {
                    o.dpi = std::atof(f.c_str());
                }
            }
            std::vector<std::string> written;
            ok = doc->exportPresentation(o, arg.substr(c2 + 1), written, error);
            for (const std::string& w : written) {
                std::printf("wrote %s\n", w.c_str());
            }
        } else if (arg.rfind("add:", 0) == 0) {
            ok = doc->add(arg.substr(4));
        } else if (arg.rfind("drop:", 0) == 0) {
            // drop:ID:X:Y, on the first page
            char id[100];
            double x = 0, y = 0;
            ok = std::sscanf(arg.c_str(), "drop:%99[^:]:%lf:%lf", id, &x, &y) == 3 && doc->addAt(id, 0, x, y);
        } else if (arg == "format") {
            const noqt::TextFormat f = doc->textFormat();
            std::printf("T avail=%d font=%s size=%g b%d i%d u%d s%d sub%d sup%d align=%d frame=%d style=%s color=%s\n", f.available,
                        f.font.c_str(), f.size, f.bold, f.italic, f.underline, f.strike, f.subscript, f.superscript, f.align, f.frame,
                        f.style < 0 ? "?" : noqt::textStyles()[size_t(f.style)].c_str(), f.color.c_str());
            ok = true;
        } else if (arg.rfind("fmt:", 0) == 0) {
            using T = noqt::Document::TextToggle;
            static const std::map<std::string, T> TOGGLES = {
                { "bold", T::Bold }, { "italic", T::Italic }, { "underline", T::Underline }, { "strike", T::Strike },
                { "sub", T::Subscript }, { "sup", T::Superscript }, { "frame", T::Frame },
            };
            const std::string what = arg.substr(4), value = what.substr(what.find('=') + 1);
            ok = TOGGLES.count(what) ? doc->toggleTextFormat(TOGGLES.at(what))
                 : what.rfind("font=", 0) == 0 ? doc->setTextFont(value)
                 : what.rfind("size=", 0) == 0 ? doc->setTextSize(std::atof(value.c_str()))
                 : what.rfind("align=", 0) == 0 ? doc->setTextAlign(std::atoi(value.c_str()))
                 : what.rfind("color=", 0) == 0 ? doc->setTextColor(value)
                 : what.rfind("style=", 0) == 0 ? doc->setTextStyle(std::atoi(value.c_str()))
                 : what == "clear" ? doc->clearTextFormat() : false;
        } else if (arg == "text-all") {
            doc->textSelectAll();
            ok = !doc->textSelectionRects().empty();
        } else if (arg.rfind("tclick:", 0) == 0) {
            double x = 0, y = 0;
            ok = std::sscanf(arg.c_str(), "tclick:%lf:%lf", &x, &y) == 2 && doc->textClick(0, x, y, false);
        } else if (arg == "text-word") {
            doc->textSelectWord();
            ok = !doc->textSelectionRects().empty();
            for (const noqt::PageRect& r : doc->textSelectionRects()) {
                std::printf("R %zu %g %g %g %g\n", r.page, r.x, r.y, r.width, r.height);
            }
        } else if (arg.rfind("edit:", 0) == 0) {
            double x = 0, y = 0;
            ok = std::sscanf(arg.c_str(), "edit:%lf:%lf", &x, &y) == 2 && doc->editTextAt(0, x, y);
        } else if (arg == "shift+left" || arg == "shift+right") {
            ok = doc->textKey(arg == "shift+left" ? TK::Left : TK::Right, true, false);
        } else if (arg == "beats") {
            const noqt::Playback p = doc->playback();
            for (const noqt::PlayBeat& b : p.beats) {
                std::printf("B %.3f %d.%d\n", b.time, b.measure, b.beat);
            }
            std::printf("start %.3f end %.3f length %.3f\n", p.start, p.rangeEnd, p.length);
            ok = true;
        } else if (arg == "ds-words") {
            ok = doc->startDSWords();
        } else if (arg == "follow:on" || arg == "follow:off") {
            doc->setFollowSoprano(arg == "follow:on");
            ok = true;
        } else if (arg == "handles") {
            for (const noqt::Document::Handle& h : doc->handles()) {
                std::printf("H %zu %.2f %.2f%s\n", h.page, h.x, h.y, h.current ? " current" : "");
            }
            ok = !doc->handles().empty();
        } else if (arg.rfind("hdrag:", 0) == 0) {
            // hdrag:HANDLE:DX:DY (engraving units; HANDLE -1: the element itself, from its middle), in 4 moves
            int handle = 0;
            double dx = 0, dy = 0;
            ok = std::sscanf(arg.c_str(), "hdrag:%d:%lf:%lf", &handle, &dx, &dy) == 3;
            const std::vector<noqt::Document::Handle> hs = doc->handles();
            if (ok && !hs.empty()) {
                size_t page = hs[0].page;
                double x = 0, y = 0;
                if (handle >= 0 && size_t(handle) < hs.size()) {
                    x = hs[size_t(handle)].x;
                    y = hs[size_t(handle)].y;
                } else {
                    const noqt::PageRect r = doc->selectionRects().at(0);
                    x = r.x + r.width / 2;
                    y = r.y + r.height / 2;
                }
                ok = doc->handleAt(page, x, y, 1.0) == (handle >= 0 ? handle : doc->handleAt(page, x, y, 1.0))
                     && doc->startHandleDrag(page, x, y, handle);
                for (int i = 1; ok && i <= 4; ++i) {
                    doc->dragHandle(page, x + dx * i / 4, y + dy * i / 4);
                }
                doc->endHandleDrag();
            } else {
                ok = false;
            }
        } else if (arg.rfind("hkey:", 0) == 0) {
            using HK = noqt::Document::HandleKey;
            static const std::map<std::string, HK> KEYS = {
                { "left", HK::Left }, { "right", HK::Right }, { "up", HK::Up }, { "down", HK::Down },
                { "tab", HK::NextHandle }, { "backtab", HK::PrevHandle }, { "home", HK::Home },
            };
            const std::string rest = arg.substr(5), name = rest.substr(0, rest.find(':'));
            ok = KEYS.count(name) && doc->handleKey(KEYS.at(name), rest.find(":shift") != std::string::npos,
                                                     rest.find(":ctrl") != std::string::npos, rest.find(":alt") != std::string::npos);
        } else if (arg == "reset-shapes") {
            ok = doc->resetShapes();
        } else if (arg.rfind("prop:", 0) == 0) {
            for (const noqt::Property& p : doc->selectionProperties()) {
                if (p.id == arg.substr(5)) {
                    std::printf("P %s %g%s\n", p.id.c_str(), p.number, p.isDefault ? " (default)" : "");
                }
            }
            ok = true;
        } else if (arg == "rects") {
            for (const noqt::PageRect& r : doc->selectionRects()) {
                std::printf("R %zu %g %g %g %g\n", r.page, r.x, r.y, r.width, r.height);
            }
            ok = true;
        } else if (arg == "addables") {
            for (const noqt::Addable& a : noqt::addables()) {
                std::printf("A %s\n", a.id.c_str());
            }
            for (const noqt::PaletteSection& s : noqt::paletteSections()) {
                for (const std::string& id : s.cells) {
                    std::vector<uint8_t> coverage;
                    noqt::renderPaletteCell(s, id, s.cellWidth, s.cellHeight, coverage);
                    int ink = 0;
                    for (uint8_t c : coverage) {
                        ink += c > 128;
                    }
                    std::printf("P %s %s %d\n", s.name.c_str(), id.c_str(), ink);
                }
            }
            ok = true;
        } else if (arg.rfind("pick:", 0) == 0) {
            const size_t colon = arg.find(':', 5);
            ok = doc->selectElement(arg.substr(5, colon - 5), size_t(std::atoi(arg.c_str() + colon + 1)));
        } else if (arg.rfind("click:", 0) == 0) {
            double x = 0, y = 0;
            ok = std::sscanf(arg.c_str(), "click:%lf:%lf", &x, &y) == 2 && doc->selectAt(0, x, y);
        } else if (arg.rfind("svgs:", 0) == 0) {
            // every page, as PREFIX-N.svg
            ok = true;
            for (size_t p = 0; p < doc->pageCount(); ++p) {
                RenderStats stats;
                ok = doc->writeSvg(p, arg.substr(5) + "-" + std::to_string(p) + ".svg", stats) && ok;
            }
        } else if (arg.rfind("svg:", 0) == 0) {
            RenderStats stats;
            ok = doc->writeSvg(0, arg.substr(4), stats);
        } else if (arg == "end-edit") {
            doc->endEditText();
            ok = true;
        } else if (arg == "undo") {
            ok = doc->undo();
        } else if (arg == "redo") {
            ok = doc->redo();
        } else {
            auto it = COMMANDS.find(arg);
            if (it == COMMANDS.end()) {
                std::fprintf(stderr, "unknown command %s\n", arg.c_str());
                return 2;
            }
            ok = doc->execute(it->second);
        }
        std::printf("%-20s %s  [%s]%s%s\n", arg.c_str(), ok ? "ok    " : "FAILED", doc->selectionDescription().c_str(),
                    doc->isNoteInputMode() ? " (note input)" : "", doc->isEditingText() ? " (editing text)" : "");
    }

    // The notes, in time order, as played
    const noqt::Playback pb = doc->playback();
    std::printf("\n%zu notes:\n", pb.notes.size());
    for (const noqt::PlayNote& n : pb.notes) {
        std::printf("  %7.3fs %6.3fs  %-2s%d  staff %d voice %d\n", n.start, n.duration, NAMES[n.pitch % 12], n.pitch / 12 - 1,
                    n.staff, n.voice + 1);
    }
    return 0;
}

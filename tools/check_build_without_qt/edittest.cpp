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
    { "up", LM::VerseUp }, { "down", LM::VerseDown }, { "enter", LM::AddVerse },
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
        } else if (arg.rfind("add:", 0) == 0) {
            ok = doc->add(arg.substr(4));
        } else if (arg == "addables") {
            for (const noqt::Addable& a : noqt::addables()) {
                std::printf("A %s\n", a.id.c_str());
            }
            ok = true;
        } else if (arg.rfind("pick:", 0) == 0) {
            const size_t colon = arg.find(':', 5);
            ok = doc->selectElement(arg.substr(5, colon - 5), size_t(std::atoi(arg.c_str() + colon + 1)));
        } else if (arg.rfind("click:", 0) == 0) {
            double x = 0, y = 0;
            ok = std::sscanf(arg.c_str(), "click:%lf:%lf", &x, &y) == 2 && doc->selectAt(0, x, y);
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
    const noqt::Playback pb = doc->playback(true);
    std::printf("\n%zu notes:\n", pb.notes.size());
    for (const noqt::PlayNote& n : pb.notes) {
        std::printf("  %7.3fs %6.3fs  %-2s%d  staff %d voice %d\n", n.start, n.duration, NAMES[n.pitch % 12], n.pitch / 12 - 1,
                    n.staff, n.voice + 1);
    }
    return 0;
}

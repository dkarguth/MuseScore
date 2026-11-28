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
#pragma once

//! Simple sound for the composer: notes as plain tones, mixed into one buffer and
//! played by the system (waveOut on Windows, from Windows 2000 on; PulseAudio on
//! Linux). No instruments or voices: just enough to hear the parts.

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace audio {
const int SAMPLE_RATE = 22050;

struct Tone {
    double start = 0.0;    // seconds
    double duration = 0.0;
    int pitch = 60;        // MIDI pitch
    double cents = 0.0;    // tuning: away from equal temperament
    double volume = 1.0;   // 0-1
};

//! The tones mixed into 16-bit mono samples at SAMPLE_RATE: a soft organ-like
//! sound (a sine with a little of its octave), with short fades so repeated
//! notes are heard as separate notes
std::vector<int16_t> render(const std::vector<Tone>& tones);

//! Just intonation, chord by chord: at each onset the root of everything then
//! sounding is found (as a harmony textbook would: the note the others are a
//! third, fifth or seventh above, the bass deciding ties), and the new notes are
//! tuned pure against it: thirds 5:4 and 6:5, fifths 3:2, sixths 5:3 and 8:5.
//! The root stays in equal temperament unless it is held over from the previous
//! chord, so the music never drifts away from the written pitch. A note keeps its
//! tuning while it sounds; a new note in the pitch class of a held one takes its
//! tuning (unisons and octaves never beat).
void tuneJust(std::vector<Tone>& tones);

//! The sound output. One sound at a time: play() replaces what is playing.
class Output
{
public:
    //! The system's output; a silent one (with error() saying why) if there is none
    static std::unique_ptr<Output> create();
    virtual ~Output() = default;

    virtual bool play(std::vector<int16_t> samples) = 0;
    virtual void stop() = 0;
    virtual bool isPlaying() const = 0;
    //! Seconds played since play()
    virtual double position() const = 0;
    virtual std::string error() const { return std::string(); }
};
}

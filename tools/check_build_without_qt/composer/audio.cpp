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
#include "audio.h"

#include <algorithm>
#include <cmath>
#include <map>

#if defined(_WIN32)
#include <windows.h>
#include <mmsystem.h>
#elif defined(COMPOSER_HAVE_PULSE)
#include <atomic>
#include <chrono>
#include <mutex>
#include <thread>
#include <pulse/error.h>
#include <pulse/simple.h>
#endif

namespace audio {
// --- Synthesis ----------------------------------------------------------------

namespace {
const double PI = 3.14159265358979323846;
const double ATTACK = 0.012;   // seconds
const double RELEASE = 0.07;   // fade out after the note's end
const double GAP = 0.025;      // the fade starts this much before the end, so repeated notes are heard
const double DECAY = 0.35;     // per second: long notes soften a little, as an organ pipe doesn't but sounds better here
const int TABLE_SIZE = 4096;

//! One period: a sine with a little of the octave and twelfth (an organ flute)
const std::vector<float>& waveTable()
{
    static std::vector<float> table;
    if (table.empty()) {
        table.resize(TABLE_SIZE);
        for (int i = 0; i < TABLE_SIZE; ++i) {
            const double x = 2.0 * PI * i / TABLE_SIZE;
            table[static_cast<size_t>(i)] = static_cast<float>((std::sin(x) + 0.3 * std::sin(2 * x) + 0.08 * std::sin(3 * x)) / 1.38);
        }
    }
    return table;
}
}

std::vector<int16_t> render(const std::vector<Tone>& tones)
{
    double end = 0.0;
    for (const Tone& t : tones) {
        end = std::max(end, t.start + t.duration + RELEASE);
    }
    const size_t count = static_cast<size_t>(end * SAMPLE_RATE) + 1;
    std::vector<float> mix(count, 0.0f);
    const std::vector<float>& table = waveTable();

    // Tones of the same pitch that overlap (unisons between voices; a repeated
    // note's fade into the next attack) share one oscillator. Separate waves of
    // one frequency would add or cancel depending on when each started; here
    // their envelopes add as the powers of two singers do, and the phase runs on.
    // (keyed by pitch and tuning, in tenths of a cent)
    std::map<std::pair<int, long>, std::vector<const Tone*> > byPitch;
    for (const Tone& t : tones) {
        if (t.duration > 0.0) {
            byPitch[std::make_pair(t.pitch, std::lround(t.cents * 10.0))].push_back(&t);
        }
    }
    std::vector<float> power(count, 0.0f); // the summed squared envelopes, per sample

    for (auto& entry : byPitch) {
        std::vector<const Tone*>& group = entry.second;
        std::sort(group.begin(), group.end(), [](const Tone* a, const Tone* b) { return a->start < b->start; });
        const double freq = 440.0 * std::pow(2.0, (entry.first.first - 69 + entry.first.second / 1000.0) / 12.0);
        const double step = freq * TABLE_SIZE / SAMPLE_RATE;

        size_t g = 0;
        while (g < group.size()) {
            // a run of overlapping tones, [from, to) in samples
            const size_t from = std::min(count, static_cast<size_t>(group[g]->start * SAMPLE_RATE));
            size_t to = from;
            for (; g < group.size(); ++g) {
                const Tone& t = *group[g];
                const size_t first = static_cast<size_t>(t.start * SAMPLE_RATE);
                if (first > to) {
                    break;
                }
                const double releaseAt = std::max(ATTACK, t.duration - GAP);
                const size_t n = static_cast<size_t>((releaseAt + RELEASE) * SAMPLE_RATE);
                const double amplitude = 0.2 * t.volume;
                for (size_t i = 0; i < n && first + i < count; ++i) {
                    const double time = static_cast<double>(i) / SAMPLE_RATE;
                    double env = std::exp(-DECAY * time);
                    if (time < ATTACK) {
                        env *= time / ATTACK;
                    }
                    if (time > releaseAt) {
                        env *= std::max(0.0, 1.0 - (time - releaseAt) / RELEASE);
                    }
                    const double a = amplitude * env;
                    power[first + i] += static_cast<float>(a * a);
                }
                to = std::max(to, std::min(count, first + n));
            }
            // the phase as if the oscillator had run from time 0
            double phase = std::fmod(step * static_cast<double>(from), static_cast<double>(TABLE_SIZE));
            for (size_t i = from; i < to; ++i) {
                const size_t k = static_cast<size_t>(phase);
                const double frac = phase - static_cast<double>(k);
                const double wave = table[k] + frac * (table[(k + 1) % TABLE_SIZE] - table[k]);
                mix[i] += static_cast<float>(std::sqrt(power[i]) * wave);
                power[i] = 0.0f;
                phase += step;
                if (phase >= TABLE_SIZE) {
                    phase -= TABLE_SIZE;
                }
            }
        }
    }

    // Quieter only if the parts together would clip
    float peak = 0.0f;
    for (float v : mix) {
        peak = std::max(peak, std::fabs(v));
    }
    const float scale = peak > 0.9f ? 0.9f / peak : 1.0f;
    std::vector<int16_t> samples(count);
    for (size_t i = 0; i < count; ++i) {
        samples[i] = static_cast<int16_t>(std::lround(mix[i] * scale * 32767.0f));
    }
    return samples;
}

// --- Just intonation ----------------------------------------------------------------

namespace {
//! Pure intervals above a root, in cents away from equal temperament, by semitones:
//! 1:1, 16:15, 9:8, 6:5, 5:4, 4:3, 45:32, 3:2, 8:5, 5:3, 9:5, 15:8.
//! The minor seventh is 9:5, a pure minor third above the fifth (in Am7 the C-G
//! fifth is then pure); in a dominant seventh see DOMINANT_CENTS.
const double JUST_CENTS[12] = { 0.0, 11.73, 3.91, 15.64, -13.69, -1.96, -9.78, 1.96, 13.69, -15.64, 17.60, -11.73 };

//! Diminished chords: the triad 5:6:7 (the diminished fifth 7:5), as the upper
//! notes of a dominant seventh (B-D-F in G7); pure minor thirds, 25:30:36,
//! would repeat only every root/25 and pulse audibly. A diminished seventh, all
//! minor thirds up to the octave, can't be pure, and stays in equal temperament
//! (as does the augmented triad)
const double DIMINISHED_CENTS[12] = { 0.0, 11.73, 3.91, 15.64, -13.69, -1.96, -17.49, 1.96, 13.69, -15.64, 17.60, -11.73 };
const double EQUAL_CENTS[12] = {};
//! A dominant seventh (major third and minor seventh): the seventh 7:4, so the
//! chord is 4:5:6:7, as choirs (barbershop most of all) sing it. With 9:5 it would
//! be 20:25:30:36, a waveform repeating only every root/20 (about 9 Hz for an
//! F3 root), heard as a slow pulse although every pair of notes is pure.
const double DOMINANT_CENTS[12] = { 0.0, 11.73, 3.91, 15.64, -13.69, -1.96, -9.78, 1.96, 13.69, -15.64, -31.17, -11.73 };
//! A suspended chord (a fourth, no third): the seventh 16:9, a pure fourth above the fourth
const double SUSPENDED_CENTS[12] = { 0.0, 11.73, 3.91, 15.64, -13.69, -1.96, -9.78, 1.96, 13.69, -15.64, -3.91, -11.73 };

//! How strongly a note this many semitones above a candidate root makes it the root:
//! fifths and thirds most (a diminished fifth as much as a third, so B-D-F is
//! read as B diminished, even over D in the bass), sevenths and sixths a little; seconds and fourths
//! (which would be dissonances above that root) count against it
const double ROOT_WEIGHT[12] = { 0.0, -1.0, -0.5, 2.0, 2.5, -0.5, 2.0, 3.0, 0.5, 0.5, 1.0, 0.5 };

//! A held-over root keeps its tuning, but never further than this from equal temperament
const double MAX_ROOT_CENTS = 20.0;

int pitchClass(int pitch)
{
    return ((pitch % 12) + 12) % 12;
}

//! The pure intervals for this chord above its root
const double* chordTuning(const std::vector<int>& pitches, int root)
{
    bool has[12] = {};
    for (int p : pitches) {
        has[(pitchClass(p) - root + 12) % 12] = true;
    }
    if (has[3] && has[6] && !has[7]) {
        return has[9] ? EQUAL_CENTS : DIMINISHED_CENTS;
    }
    if (has[4] && has[8] && !has[7]) {
        return EQUAL_CENTS; // augmented: major thirds up to the octave, as the diminished seventh
    }
    if (has[4] && has[10]) {
        return DOMINANT_CENTS;
    }
    if (has[5] && has[10] && !has[3] && !has[4]) {
        return SUSPENDED_CENTS;
    }
    return JUST_CENTS;
}

int findRoot(const std::vector<int>& pitches)
{
    bool present[12] = {};
    int bass = pitches.front();
    for (int p : pitches) {
        present[pitchClass(p)] = true;
        bass = std::min(bass, p);
    }
    int best = pitchClass(bass);
    double bestScore = -1e9;
    for (int root = 0; root < 12; ++root) {
        if (!present[root]) {
            continue;
        }
        double score = root == pitchClass(bass) ? 1.0 : 0.0;
        for (int pc = 0; pc < 12; ++pc) {
            if (present[pc]) {
                score += ROOT_WEIGHT[(pc - root + 12) % 12];
            }
        }
        if (score > bestScore) {
            bestScore = score;
            best = root;
        }
    }
    return best;
}
}

void tuneJust(std::vector<Tone>& tones)
{
    std::vector<Tone*> order;
    for (Tone& t : tones) {
        t.cents = 0.0;
        order.push_back(&t);
    }
    std::stable_sort(order.begin(), order.end(), [](const Tone* a, const Tone* b) { return a->start < b->start; });

    const double EPSILON = 1e-4; // seconds: notes this close together start together
    std::vector<Tone*> held;     // tuned, still sounding
    size_t i = 0;
    while (i < order.size()) {
        const double now = order[i]->start;
        size_t j = i;
        while (j < order.size() && order[j]->start < now + EPSILON) {
            ++j;
        }
        held.erase(std::remove_if(held.begin(), held.end(),
                                  [now, EPSILON](const Tone* t) { return t->start + t->duration <= now + EPSILON; }),
                   held.end());

        // the chord now sounding, and its root
        std::vector<int> pitches;
        for (const Tone* t : held) {
            pitches.push_back(t->pitch);
        }
        for (size_t k = i; k < j; ++k) {
            pitches.push_back(order[k]->pitch);
        }
        const int root = findRoot(pitches);
        const double* just = chordTuning(pitches, root);
        // The root's tuning: where the held notes (which keep theirs) put it, so the
        // new notes are pure against them too; in equal temperament if none is held
        double rootCents = 0.0;
        if (!held.empty()) {
            for (const Tone* t : held) {
                rootCents += t->cents - just[(pitchClass(t->pitch) - root + 12) % 12];
            }
            rootCents = std::max(-MAX_ROOT_CENTS, std::min(MAX_ROOT_CENTS, rootCents / static_cast<double>(held.size())));
        }

        for (size_t k = i; k < j; ++k) {
            Tone* t = order[k];
            const int pc = pitchClass(t->pitch);
            const Tone* same = nullptr;
            for (const Tone* h : held) {
                if (pitchClass(h->pitch) == pc) {
                    same = h;
                    break;
                }
            }
            t->cents = same ? same->cents : rootCents + just[(pc - root + 12) % 12];
        }
        for (size_t k = i; k < j; ++k) {
            held.push_back(order[k]);
        }
        i = j;
    }
}

// --- Output -----------------------------------------------------------------------

namespace {
class SilentOutput : public Output
{
public:
    explicit SilentOutput(const std::string& error)
        : m_error(error) {}
    bool play(std::vector<int16_t>) override { return false; }
    void stop() override {}
    bool isPlaying() const override { return false; }
    double position() const override { return 0.0; }
    std::string error() const override { return m_error; }

private:
    std::string m_error;
};

#if defined(_WIN32)
//! waveOut: the whole buffer in one block (Windows 2000 and later)
class WaveOutput : public Output
{
public:
    ~WaveOutput() override { stop(); }

    bool play(std::vector<int16_t> samples) override
    {
        stop();
        if (samples.empty()) {
            return false;
        }
        m_samples = std::move(samples);
        WAVEFORMATEX format = {};
        format.wFormatTag = WAVE_FORMAT_PCM;
        format.nChannels = 1;
        format.nSamplesPerSec = SAMPLE_RATE;
        format.wBitsPerSample = 16;
        format.nBlockAlign = 2;
        format.nAvgBytesPerSec = SAMPLE_RATE * 2;
        const MMRESULT r = waveOutOpen(&m_device, WAVE_MAPPER, &format, 0, 0, CALLBACK_NULL);
        if (r != MMSYSERR_NOERROR) {
            m_device = nullptr;
            m_error = "The sound device can't be opened (waveOutOpen error " + std::to_string(r) + ").";
            return false;
        }
        m_header = WAVEHDR();
        m_header.lpData = reinterpret_cast<LPSTR>(m_samples.data());
        m_header.dwBufferLength = static_cast<DWORD>(m_samples.size() * sizeof(int16_t));
        waveOutPrepareHeader(m_device, &m_header, sizeof(m_header));
        waveOutWrite(m_device, &m_header, sizeof(m_header));
        return true;
    }

    void stop() override
    {
        if (!m_device) {
            return;
        }
        waveOutReset(m_device);
        waveOutUnprepareHeader(m_device, &m_header, sizeof(m_header));
        waveOutClose(m_device);
        m_device = nullptr;
    }

    bool isPlaying() const override { return m_device && !(m_header.dwFlags & WHDR_DONE); }

    double position() const override
    {
        if (!m_device) {
            return 0.0;
        }
        MMTIME t = {};
        t.wType = TIME_SAMPLES;
        waveOutGetPosition(m_device, &t, sizeof(t));
        if (t.wType == TIME_SAMPLES) {
            return static_cast<double>(t.u.sample) / SAMPLE_RATE;
        }
        if (t.wType == TIME_BYTES) {
            return static_cast<double>(t.u.cb) / (2.0 * SAMPLE_RATE);
        }
        return 0.0;
    }

    std::string error() const override { return m_error; }

private:
    HWAVEOUT m_device = nullptr;
    WAVEHDR m_header = {};
    std::vector<int16_t> m_samples;
    std::string m_error;
};
#elif defined(COMPOSER_HAVE_PULSE)
//! PulseAudio (simple API): a thread feeds the samples in small pieces
class PulseOutput : public Output
{
public:
    ~PulseOutput() override
    {
        stop();
        if (m_stream) {
            pa_simple_free(m_stream);
        }
    }

    bool open()
    {
        pa_sample_spec spec;
        spec.format = PA_SAMPLE_S16NE;
        spec.rate = SAMPLE_RATE;
        spec.channels = 1;
        pa_buffer_attr attr;
        attr.maxlength = static_cast<uint32_t>(-1);
        attr.tlength = SAMPLE_RATE * 2 / 10; // 0.1 s: Stop stops at once
        attr.prebuf = static_cast<uint32_t>(-1);
        attr.minreq = static_cast<uint32_t>(-1);
        attr.fragsize = static_cast<uint32_t>(-1);
        int error = 0;
        m_stream = pa_simple_new(nullptr, "Composer", PA_STREAM_PLAYBACK, nullptr, "Score", &spec, nullptr, &attr, &error);
        if (!m_stream) {
            m_error = std::string("No sound: ") + pa_strerror(error);
        }
        return m_stream != nullptr;
    }

    bool play(std::vector<int16_t> samples) override
    {
        stop();
        if (!m_stream || samples.empty()) {
            return false;
        }
        m_samples = std::move(samples);
        m_playing = true;
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_written = 0.0;
        }
        setPosition(0.0);
        m_thread = std::thread([this]() { feed(); });
        return true;
    }

    void stop() override
    {
        if (m_thread.joinable()) {
            m_stop = true;
            m_thread.join();
            int error = 0;
            pa_simple_flush(m_stream, &error);
        }
        m_stop = false;
        m_playing = false;
    }

    bool isPlaying() const override { return m_playing; }

    double position() const override
    {
        // the last measured position, moved on by the time since
        std::lock_guard<std::mutex> lock(m_mutex);
        const double since = std::chrono::duration<double>(std::chrono::steady_clock::now() - m_measuredAt).count();
        return std::min(m_position + since, m_written);
    }

    std::string error() const override { return m_error; }

private:
    void setPosition(double position)
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_position = position;
        m_measuredAt = std::chrono::steady_clock::now();
    }

    void feed()
    {
        const size_t CHUNK = 1024;
        int error = 0;
        size_t i = 0;
        while (!m_stop && i < m_samples.size()) {
            const size_t n = std::min(CHUNK, m_samples.size() - i);
            if (pa_simple_write(m_stream, m_samples.data() + i, n * sizeof(int16_t), &error) < 0) {
                break;
            }
            i += n;
            const double latency = pa_simple_get_latency(m_stream, &error) / 1e6;
            {
                std::lock_guard<std::mutex> lock(m_mutex);
                m_written = static_cast<double>(i) / SAMPLE_RATE;
            }
            setPosition(std::max(0.0, static_cast<double>(i) / SAMPLE_RATE - latency));
        }
        if (!m_stop) {
            pa_simple_drain(m_stream, &error);
        }
        m_playing = false;
    }

    pa_simple* m_stream = nullptr;
    std::vector<int16_t> m_samples;
    std::thread m_thread;
    std::atomic<bool> m_stop { false };
    std::atomic<bool> m_playing { false };
    mutable std::mutex m_mutex;
    double m_position = 0.0;
    double m_written = 0.0;
    std::chrono::steady_clock::time_point m_measuredAt;
    std::string m_error;
};
#endif
}

std::unique_ptr<Output> Output::create()
{
#if defined(_WIN32)
    return std::unique_ptr<Output>(new WaveOutput());
#elif defined(COMPOSER_HAVE_PULSE)
    std::unique_ptr<PulseOutput> out(new PulseOutput());
    if (!out->open()) {
        return std::unique_ptr<Output>(new SilentOutput(out->error()));
    }
    return std::unique_ptr<Output>(out.release());
#else
    return std::unique_ptr<Output>(new SilentOutput("This build has no sound output."));
#endif
}
}

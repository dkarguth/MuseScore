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

//! Export Presentation for noqt::Document: a score made with Convert to Slides as a
//! PowerPoint presentation (.pptx, and .ppt for PowerPoint 97-2003), a PDF or pictures, as
//! tools/hymnal/slides2ppt makes them: every slide is a page of the score with a header
//! ("1-2 - Title": verse 1, its second slide; "C-1 - Title": the chorus), the chorus after
//! every verse, and the lyricist and composer at the bottom of the first slide.

#include "documentimpl.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "global/io/buffer.h"
#include "global/io/file.h"
#include "global/serialization/zipwriter.h"

#include "engraving/editing/hymnaltools.h"

#include "pdfexport.h"
#include "pngexport.h"
#include "pptrecords.h"

using namespace muse;
using namespace muse::draw;
using namespace mu::engraving;

namespace {
struct Slide {
    std::string label;          // "1-2", "C-1"
    std::string header;         // "1-2 - Title"
    int verse = 0;              // 0: the chorus (or unknown)
    bool chorus = false;
    size_t page = 0;
};

std::string metaTag(const MasterScore* score, const char16_t* name)
{
    return score->metaTag(String(name)).toStdString();
}

std::vector<std::string> split(const std::string& s, char sep)
{
    std::vector<std::string> parts;
    size_t start = 0;
    while (start <= s.size()) {
        const size_t end = s.find(sep, start);
        parts.push_back(s.substr(start, end == std::string::npos ? std::string::npos : end - start));
        if (end == std::string::npos) {
            break;
        }
        start = end + 1;
    }
    return parts;
}

//! "Words: ...     Music: ...", "Words and Music: ..." when they're the same
std::string creditsText(const std::string& lyricist, const std::string& composer)
{
    if (!lyricist.empty() && lyricist == composer) {
        return "Words and Music: " + composer;
    }
    std::string s;
    if (!lyricist.empty()) {
        s = "Words: " + lyricist;
    }
    if (!composer.empty()) {
        s += (s.empty() ? "" : "     ") + std::string("Music: ") + composer;
    }
    return s;
}

//! "16x9", "4x3", or the ratio for other slide sizes (e.g. "1.50x1")
std::string aspectName(double width, double height)
{
    if (width <= 0 || height <= 0) {
        return "unknown";
    }
    const double ratio = width / height;
    if (std::fabs(ratio - 16.0 / 9.0) < 0.03) {
        return "16x9";
    }
    // slides made by older versions of the converter were 5 x 4 in for 4:3
    if (std::fabs(ratio - 4.0 / 3.0) < 0.03 || std::fabs(ratio - 5.0 / 4.0) < 0.03) {
        return "4x3";
    }
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%.2fx1", ratio);
    return buf;
}

std::string safeFilename(std::string name)
{
    for (char& c : name) {
        if (std::strchr("/\\:*?\"<>|", c) || (c >= 0 && c < 32)) {
            c = '_';
        }
    }
    return name;
}

std::string joinPath(const std::string& folder, const std::string& name)
{
    if (folder.empty()) {
        return name;
    }
    const char last = folder.back();
#ifdef _WIN32
    return folder + (last == '\\' || last == '/' ? "" : "\\") + name;
#else
    return folder + (last == '/' ? "" : "/") + name;
#endif
}

std::string escapeXml(const std::string& text)
{
    std::string s;
    for (char c : text) {
        switch (c) {
        case '&': s += "&amp;";
            break;
        case '<': s += "&lt;";
            break;
        case '>': s += "&gt;";
            break;
        case '"': s += "&quot;";
            break;
        default: s += c;
            break;
        }
    }
    return s;
}

std::u16string utf16(const std::string& utf8)
{
    return String::fromUtf8(utf8.c_str()).toStdU16String();
}

// --- Little-endian bytes ---------------------------------------------------------------

struct Bytes {
    std::string s;
    Bytes& u8(unsigned v) { s += static_cast<char>(v & 0xFF); return *this; }
    Bytes& u16(unsigned v) { return u8(v).u8(v >> 8); }
    Bytes& u32(uint32_t v) { return u16(v & 0xFFFF).u16(v >> 16); }
    Bytes& i16(int v) { return u16(static_cast<unsigned>(v) & 0xFFFF); }
    Bytes& i32(int32_t v) { return u32(static_cast<uint32_t>(v)); }
    Bytes& raw(const std::string& d) { s += d; return *this; }
    Bytes& text16(const std::u16string& t)
    {
        for (char16_t c : t) {
            u16(c);
        }
        return *this;
    }
};

std::string fromHex(const char* hex)
{
    std::string s;
    for (const char* p = hex; p[0] && p[1]; p += 2) {
        auto nibble = [](char c) { return c <= '9' ? c - '0' : (c | 0x20) - 'a' + 10; };
        s += static_cast<char>(nibble(p[0]) << 4 | nibble(p[1]));
    }
    return s;
}

//! A record of a PowerPoint file or of its drawings: version, instance, type, length
std::string record(unsigned ver, unsigned instance, unsigned type, const std::string& body)
{
    return Bytes().u16(ver | instance << 4).u16(type).u32(static_cast<uint32_t>(body.size())).raw(body).s;
}

std::string container(unsigned instance, unsigned type, const std::string& body)
{
    return record(0xF, instance, type, body);
}

//! 16 bytes that tell pictures apart (where PowerPoint keeps an MD4 sum)
std::string pictureId(const std::string& data, size_t index)
{
    uint64_t a = 1469598103934665603ULL ^ index;
    uint64_t b = 1099511628211ULL + index * 7919;
    for (unsigned char c : data) {
        a = (a ^ c) * 1099511628211ULL;
        b = (b + c) * 6364136223846793005ULL + 1442695040888963407ULL;
    }
    return Bytes().u32(static_cast<uint32_t>(a)).u32(static_cast<uint32_t>(a >> 32))
           .u32(static_cast<uint32_t>(b)).u32(static_cast<uint32_t>(b >> 32)).s;
}

// --- OLE compound file (the container of a .ppt) --------------------------------------

//! A compound file (version 3: 512-byte sectors) with these streams in its root storage.
//! Streams under 4096 bytes are kept in the mini stream, as the format requires.
std::string compoundFile(const std::vector<std::pair<std::string, std::string> >& streams, const std::string& rootClsid)
{
    const uint32_t FREE = 0xFFFFFFFF, END = 0xFFFFFFFE, FATSECT = 0xFFFFFFFD, DIFSECT = 0xFFFFFFFC, NOSTREAM = 0xFFFFFFFF;
    const size_t SECTOR = 512, MINI = 64, CUTOFF = 4096;

    std::vector<uint32_t> fat;
    std::string body;           // the sectors after the header
    auto addChain = [&](const std::string& data) {
        const uint32_t first = static_cast<uint32_t>(fat.size());
        const size_t count = (data.size() + SECTOR - 1) / SECTOR;
        for (size_t i = 0; i < count; ++i) {
            fat.push_back(i + 1 < count ? first + static_cast<uint32_t>(i) + 1 : END);
        }
        body += data;
        body.append(count * SECTOR - data.size(), '\0');
        return count ? first : END;
    };

    // the mini stream and its allocation table
    std::string mini;
    std::vector<uint32_t> miniFat;
    std::vector<uint32_t> starts;
    for (const auto& stream : streams) {
        const std::string& data = stream.second;
        if (data.size() >= CUTOFF) {
            starts.push_back(0); // later
            continue;
        }
        const uint32_t first = static_cast<uint32_t>(miniFat.size());
        const size_t count = (data.size() + MINI - 1) / MINI;
        for (size_t i = 0; i < count; ++i) {
            miniFat.push_back(i + 1 < count ? first + static_cast<uint32_t>(i) + 1 : END);
        }
        mini += data;
        mini.append(count * MINI - data.size(), '\0');
        starts.push_back(count ? first : END);
    }
    for (size_t i = 0; i < streams.size(); ++i) {
        if (streams[i].second.size() >= CUTOFF) {
            starts[i] = addChain(streams[i].second);
        }
    }
    const uint32_t miniStart = addChain(mini);
    Bytes miniFatBytes;
    for (uint32_t v : miniFat) {
        miniFatBytes.u32(v);
    }
    while (miniFatBytes.s.size() % SECTOR) {
        miniFatBytes.u32(FREE);
    }
    const uint32_t miniFatStart = miniFat.empty() ? END : addChain(miniFatBytes.s);
    const uint32_t miniFatSectors = static_cast<uint32_t>(miniFatBytes.s.size() / SECTOR);

    // the directory: the root, then the streams as a balanced tree (by length, then name)
    std::vector<size_t> order(streams.size());
    for (size_t i = 0; i < order.size(); ++i) {
        order[i] = i;
    }
    auto upper = [](std::string s) {
        for (char& c : s) {
            c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        }
        return s;
    };
    std::sort(order.begin(), order.end(), [&](size_t a, size_t b) {
        const std::string& x = streams[a].first;
        const std::string& y = streams[b].first;
        return x.size() != y.size() ? x.size() < y.size() : upper(x) < upper(y);
    });
    std::vector<uint32_t> left(streams.size(), NOSTREAM), right(streams.size(), NOSTREAM);
    std::function<uint32_t(int, int)> tree = [&](int lo, int hi) -> uint32_t {
        if (lo > hi) {
            return NOSTREAM;
        }
        const int mid = (lo + hi) / 2;
        const size_t i = order[static_cast<size_t>(mid)];
        left[i] = tree(lo, mid - 1);
        right[i] = tree(mid + 1, hi);
        return static_cast<uint32_t>(i + 1); // (entry 0 is the root)
    };
    const uint32_t top = tree(0, static_cast<int>(order.size()) - 1);
    auto entry = [](const std::string& name, unsigned type, uint32_t l, uint32_t r, uint32_t child, const std::string& clsid,
                    uint32_t start, uint32_t size) {
        Bytes e;
        for (char c : name) {
            e.u16(static_cast<unsigned char>(c));
        }
        e.u16(0);
        e.s.resize(64, '\0');
        e.u16(static_cast<unsigned>(name.size() + 1) * 2).u8(type).u8(1 /*black*/).u32(l).u32(r).u32(child);
        e.raw(clsid.size() == 16 ? clsid : std::string(16, '\0'));
        e.u32(0).raw(std::string(16, '\0')).u32(start).u32(size).u32(0);
        return e.s;
    };
    std::string dir = entry("Root Entry", 5, NOSTREAM, NOSTREAM, top, rootClsid, mini.empty() ? END : miniStart,
                            static_cast<uint32_t>(mini.size()));
    for (size_t i = 0; i < streams.size(); ++i) {
        dir += entry(streams[i].first, 2, left[i], right[i], NOSTREAM, std::string(), starts[i],
                     static_cast<uint32_t>(streams[i].second.size()));
    }
    while (dir.size() % SECTOR) {
        dir += entry(std::string(), 0, NOSTREAM, NOSTREAM, NOSTREAM, std::string(), 0, 0); // unused
        std::memset(&dir[dir.size() - 128], 0, 66); // (no name at all)
    }
    const uint32_t dirStart = addChain(dir);

    // the allocation table, in sectors at the end (and more of its list if it needs more than 109)
    size_t fatSectors = 0, difatSectors = 0;
    for (;;) {
        const size_t total = fat.size() + fatSectors + difatSectors;
        const size_t needFat = (total + 127) / 128;
        const size_t needDifat = needFat > 109 ? (needFat - 109 + 126) / 127 : 0;
        if (needFat == fatSectors && needDifat == difatSectors) {
            break;
        }
        fatSectors = needFat;
        difatSectors = needDifat;
    }
    const uint32_t fatStart = static_cast<uint32_t>(fat.size());
    for (size_t i = 0; i < fatSectors; ++i) {
        fat.push_back(FATSECT);
    }
    const uint32_t difatStart = static_cast<uint32_t>(fat.size());
    for (size_t i = 0; i < difatSectors; ++i) {
        fat.push_back(DIFSECT);
    }
    Bytes fatBytes;
    for (uint32_t v : fat) {
        fatBytes.u32(v);
    }
    while (fatBytes.s.size() < fatSectors * SECTOR) {
        fatBytes.u32(FREE);
    }
    body += fatBytes.s;
    Bytes difat;
    for (size_t d = 0; d < difatSectors; ++d) {
        // 127 more FAT sectors, then the next DIFAT sector
        for (size_t k = 0; k < 127; ++k) {
            const size_t i = 109 + d * 127 + k;
            difat.u32(i < fatSectors ? fatStart + static_cast<uint32_t>(i) : FREE);
        }
        difat.u32(d + 1 < difatSectors ? difatStart + static_cast<uint32_t>(d) + 1 : END);
    }
    body += difat.s;

    Bytes header;
    header.raw(fromHex("d0cf11e0a1b11ae1")).raw(std::string(16, '\0'));
    header.u16(0x3E).u16(3).u16(0xFFFE).u16(9).u16(6).raw(std::string(6, '\0'));
    header.u32(0).u32(static_cast<uint32_t>(fatSectors)).u32(dirStart).u32(0).u32(CUTOFF);
    header.u32(miniFatStart).u32(miniFatSectors);
    header.u32(difatSectors ? difatStart : END).u32(static_cast<uint32_t>(difatSectors));
    for (size_t i = 0; i < 109; ++i) {
        header.u32(i < fatSectors ? fatStart + static_cast<uint32_t>(i) : FREE);
    }
    return header.s + body;
}

// --- PowerPoint 97-2003 ----------------------------------------------------------------

struct PptSlide {
    size_t picture = 0;         // index into the pictures
    std::string header;
    std::string credits;        // empty: none
};

//! An OfficeArt property table (FOPT): (id, value) pairs
std::string properties(const std::vector<std::pair<unsigned, uint32_t> >& props)
{
    Bytes b;
    for (const auto& p : props) {
        b.u16(p.first).u32(p.second);
    }
    return record(3, static_cast<unsigned>(props.size()), 0xF00B, b.s);
}

std::string shape(unsigned type, uint32_t id, uint32_t flags)
{
    return record(2, type, 0xF00A, Bytes().u32(id).u32(flags).s);
}

std::string anchor(int left, int top, int right, int bottom)
{
    return record(0, 0, 0xF010, Bytes().i16(top).i16(left).i16(right).i16(bottom).s);
}

//! A text box: one paragraph in one font, size, black; align 0 left, 1 center
std::string textBox(uint32_t id, const std::string& text, int left, int top, int right, int bottom, bool wrap, unsigned align,
                    unsigned fontRef, double size)
{
    const std::u16string t = utf16(text);
    const uint32_t count = static_cast<uint32_t>(t.size() + 1); // (and the paragraph's end)
    Bytes style;
    style.u32(count).u16(0).u32(0x00027801).u16(0).u16(align).u16(100).u16(0).u16(0).u16(1); // paragraph
    style.u32(count).u32(0x000F0000).u16(fontRef).u16(static_cast<unsigned>(std::lround(size))).u32(0xFE000000).u16(0); // characters
    const std::string textbox = record(0, 0, 0x0F9F, Bytes().u32(4).s)
                                + record(0, 0, 0x0FA0, Bytes().text16(t).s)
                                + record(0, 0, 0x0FA1, style.s)
                                + record(0, 0, 0x0FAA, Bytes().u32(count).u32(7).u16(1).u16(0x0409).u16(0).s);
    return container(0, 0xF004,
                     shape(202, id, 0x0A00)
                     + properties({ { 0x0081, 0 }, { 0x0082, 0 }, { 0x0083, 0 }, { 0x0084, 0 }, { 0x0085, wrap ? 0u : 2u },
                                      { 0x0087, 0 }, { 0x01BF, 0x00100000 }, { 0x01FF, 0x00080000 } })
                     + anchor(left, top, right, bottom)
                     + container(0, 0xF00D, textbox));
}

//! The .ppt file. Sizes in master units (576 per inch).
std::string pptFile(const std::vector<PptSlide>& slides, const std::vector<std::string>& pictures, int width, int height,
                    const std::string& font, double headerSize, double creditsSize)
{
    // fonts: the masters' (Times New Roman, Arial, DejaVu Sans), then the header's if another
    std::vector<std::string> fonts = { "Times New Roman", "Arial", "DejaVu Sans" };
    unsigned fontRef = 0;
    for (; fontRef < fonts.size() && fonts[fontRef] != font; ++fontRef) {
    }
    if (fontRef == fonts.size()) {
        fonts.push_back(font);
    }
    std::string fontEntities;
    for (size_t i = 0; i < fonts.size(); ++i) {
        Bytes name;
        name.text16(utf16(fonts[i]).substr(0, 31));
        name.s.resize(64, '\0');
        const bool serif = fonts[i].find("Times") != std::string::npos || fonts[i].find("Serif") != std::string::npos
                           || fonts[i].find("Roman") != std::string::npos;
        fontEntities += record(0, static_cast<unsigned>(i), 0x0FB7, name.u8(0).u8(0).u8(0x06).u8(serif ? 0x10 : 0x20).s);
    }

    // the pictures stream, and the list of them in the drawing group
    std::string picturesStream, bstore;
    for (size_t i = 0; i < pictures.size(); ++i) {
        const std::string uid = pictureId(pictures[i], i);
        const std::string blip = record(0, 0x6E0, 0xF01E, uid + std::string(1, '\xFF') + pictures[i]);
        uint32_t uses = 0;
        for (const PptSlide& s : slides) {
            uses += s.picture == i;
        }
        bstore += record(2, 6, 0xF007, Bytes().u8(6).u8(6).raw(uid).u16(0).u32(static_cast<uint32_t>(blip.size())).u32(uses)
                         .u32(static_cast<uint32_t>(picturesStream.size())).u32(0).s);
        picturesStream += blip;
    }

    // the slides: drawing 1 is the master's, 2 the notes master's
    const int64_t emuPerUnit2 = 3175; // EMUs per master unit, times 2
    std::vector<std::string> slideRecords;
    std::vector<std::pair<uint32_t, uint32_t> > clusters = { { 1, 4 }, { 2, 8 } };
    uint32_t shapesSaved = 3 + 7, lastShape = 0;
    for (size_t i = 0; i < slides.size(); ++i) {
        const PptSlide& s = slides[i];
        const uint32_t dg = static_cast<uint32_t>(i) + 3;
        const uint32_t base = dg * 1024;
        uint32_t next = base + 1;
        std::string shapes = container(0, 0xF004, record(1, 0, 0xF009, std::string(16, '\0')) + shape(0, base, 0x0005));
        shapes += container(0, 0xF004,
                            shape(75, next++, 0x0A00)
                            + properties({ { 0x007F, 0x00800080 }, { 0x0085, 2 }, { 0x0087, 1 },
                                             { 0x4104, static_cast<uint32_t>(s.picture + 1) }, { 0x0180, 3 }, { 0x01BF, 0x00100000 },
                                             { 0x01FF, 0x00080000 } })
                            + anchor(0, 0, width, height));
        const int x = std::lround(0.15 * 576), y = std::lround(0.05 * 576);
        shapes += textBox(next++, s.header, x, y, width - x, y + static_cast<int>(std::lround(headerSize * 1.4 / 72 * 576)), false, 0,
                          fontRef, headerSize);
        if (!s.credits.empty()) {
            const int h = static_cast<int>(std::lround(creditsSize * 1.4 / 72 * 576));
            const int bottom = height - static_cast<int>(std::lround(0.04 * 576));
            shapes += textBox(next++, s.credits, 0, bottom - h, width, bottom, true, 1, fontRef, creditsSize);
        }
        const uint32_t background = next++;
        const std::string backgroundShape = container(0, 0xF004,
                                                      shape(1, background, 0x0C00)
                                                      + properties({ { 0x0193, static_cast<uint32_t>(width * emuPerUnit2 / 2) },
                                                                       { 0x0194, static_cast<uint32_t>(height * emuPerUnit2 / 2) },
                                                                       { 0x01BF, 0x00120012 }, { 0x01FF, 0x00080000 },
                                                                       { 0x0304, 9 }, { 0x033F, 0x00010001 } }));
        const uint32_t count = background - base; // (not the group)
        const std::string drawing = container(0, 0x040C, container(0, 0xF002,
                                                                   record(0, dg, 0xF008, Bytes().u32(count).u32(background).s)
                                                                   + container(0, 0xF003, shapes) + backgroundShape));
        const std::string slideAtom = record(2, 0, 0x03EF, Bytes().i32(0x10).raw(std::string(8, '\0')).u32(0x80000000).u32(0)
                                             .u16(7).u16(0).s);
        const std::string colors = record(0, 1, 0x07F0, fromHex("ffffff00000000008080800000000000" "00cc99003333cc00ccccff00b2b2b200"));
        slideRecords.push_back(container(0, 0x03EE, slideAtom + drawing + colors));
        clusters.push_back({ dg, count + 1 });
        shapesSaved += count;
        lastShape = background;
    }

    Bytes dgg;
    dgg.u32(lastShape).u32(static_cast<uint32_t>(clusters.size() + 1)).u32(shapesSaved).u32(static_cast<uint32_t>(clusters.size()));
    for (const auto& c : clusters) {
        dgg.u32(c.first).u32(c.second);
    }
    const std::string drawingGroup = container(0, 0x040B, container(0, 0xF000,
                                                                    record(0, 0, 0xF006, dgg.s)
                                                                    + container(static_cast<unsigned>(pictures.size()), 0xF001, bstore)
                                                                    + fromHex(noqt::ppt::DGG_TAIL)));

    // the document: persist object 1; the master 2, the notes master 3, the slides 4...
    Bytes documentAtom;
    documentAtom.i32(width).i32(height).i32(4896).i32(6336).i32(1).i32(2).u32(3).u32(0).u16(1).u16(6).u8(0).u8(0).u8(0).u8(1);
    std::string slideList;
    for (size_t i = 0; i < slides.size(); ++i) {
        slideList += record(0, 0, 0x03F3, Bytes().u32(static_cast<uint32_t>(i) + 4).u32(4).u32(0).u32(256 + static_cast<uint32_t>(i))
                            .u32(0).s);
    }
    const std::string document = container(0, 0x03E8,
                                           record(1, 0, 0x03E9, documentAtom.s)
                                           + container(0, 0x03F2, fromHex(noqt::ppt::KINSOKU) + container(0, 0x07D5, fontEntities)
                                                       + fromHex(noqt::ppt::TEXT_STYLES))
                                           + drawingGroup
                                           + container(1, 0x0FF0, record(0, 0, 0x03F3, Bytes().u32(2).u32(0).u32(0).u32(0x80000000)
                                                                         .u32(0).s))
                                           + container(0, 0x0FF0, slideList)
                                           + record(0, 0, 0x03EA, std::string()));

    std::string stream;
    std::vector<uint32_t> offsets;
    auto add = [&](const std::string& r) {
        offsets.push_back(static_cast<uint32_t>(stream.size()));
        stream += r;
    };
    add(document);
    add(fromHex(noqt::ppt::MAIN_MASTER));
    add(fromHex(noqt::ppt::NOTES_MASTER));
    for (const std::string& r : slideRecords) {
        add(r);
    }
    const uint32_t persistCount = static_cast<uint32_t>(offsets.size());
    Bytes persist;
    persist.u32(1 | persistCount << 20);
    for (uint32_t o : offsets) {
        persist.u32(o);
    }
    const uint32_t persistOffset = static_cast<uint32_t>(stream.size());
    stream += record(0, 0, 0x1772, persist.s);
    const uint32_t userEditOffset = static_cast<uint32_t>(stream.size());
    stream += record(0, 0, 0x0FF5, Bytes().u32(256).u16(0x0DBC).u8(0).u8(3).u32(0).u32(persistOffset).u32(1).u32(persistCount)
                     .u16(1).u16(0).s);

    const std::string currentUser = record(0, 0, 0x0FF6, Bytes().u32(0x14).u32(0xE391C05F).u32(userEditOffset).u16(12).u16(0x03F4)
                                           .u8(3).u8(0).u16(0).raw("Current User").u32(8).s);
    // as PowerPoint's: which program (CLSID {64818D10-4F9B-11CF-86EA-00AA00B929E8})
    const std::string clsid = fromHex("108d81649b4fcf1186ea00aa00b929e8");
    const std::string compObj = fromHex("0100feff030a0000ffffffff") + clsid
                                + fromHex("110000004d5320506f776572506f696e74203937000000000000000000");
    return compoundFile({ { "\x01" "CompObj", compObj }, { "Current User", currentUser }, { "PowerPoint Document", stream },
                          { "Pictures", picturesStream } }, clsid);
}

// --- PowerPoint 2007 (.pptx) ------------------------------------------------------------

const char* const PPTX_NS = "xmlns:a=\"http://schemas.openxmlformats.org/drawingml/2006/main\" "
                            "xmlns:r=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships\" "
                            "xmlns:p=\"http://schemas.openxmlformats.org/presentationml/2006/main\"";
const char* const PPTX_REL = "http://schemas.openxmlformats.org/officeDocument/2006/relationships";
const char* const XML_HEAD = "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n";

std::string pptxGroupProps()
{
    return "<p:nvGrpSpPr><p:cNvPr id=\"1\" name=\"\"/><p:cNvGrpSpPr/><p:nvPr/></p:nvGrpSpPr>"
           "<p:grpSpPr><a:xfrm><a:off x=\"0\" y=\"0\"/><a:ext cx=\"0\" cy=\"0\"/><a:chOff x=\"0\" y=\"0\"/>"
           "<a:chExt cx=\"0\" cy=\"0\"/></a:xfrm></p:grpSpPr>";
}

std::string pptxTextBox(int id, const std::string& name, const std::string& text, long x, long y, long width, double size,
                        const std::string& align, const std::string& font, bool wrap)
{
    const long height = std::lround(size * 1.4 / 72 * 914400);
    return "<p:sp><p:nvSpPr><p:cNvPr id=\"" + std::to_string(id) + "\" name=\"" + name + "\"/><p:cNvSpPr txBox=\"1\"/><p:nvPr/></p:nvSpPr>"
           "<p:spPr><a:xfrm><a:off x=\"" + std::to_string(x) + "\" y=\"" + std::to_string(y) + "\"/><a:ext cx=\""
           + std::to_string(width) + "\" cy=\"" + std::to_string(height) + "\"/></a:xfrm>"
           "<a:prstGeom prst=\"rect\"><a:avLst/></a:prstGeom><a:noFill/></p:spPr>"
           "<p:txBody><a:bodyPr wrap=\"" + std::string(wrap ? "square" : "none")
           + "\" lIns=\"0\" tIns=\"0\" rIns=\"0\" bIns=\"0\" rtlCol=\"0\"><a:noAutofit/></a:bodyPr>"
           "<a:lstStyle/><a:p><a:pPr algn=\"" + align + "\"/><a:r><a:rPr lang=\"en-US\" sz=\""
           + std::to_string(std::lround(size * 100)) + "\" dirty=\"0\">"
           "<a:solidFill><a:srgbClr val=\"000000\"/></a:solidFill><a:latin typeface=\"" + escapeXml(font) + "\"/>"
           "</a:rPr><a:t>" + escapeXml(text) + "</a:t></a:r></a:p></p:txBody></p:sp>";
}

std::string pptxTheme()
{
    std::string colors;
    const char* scheme[][2] = { { "dk2", "1F497D" }, { "lt2", "EEECE1" }, { "accent1", "4F81BD" }, { "accent2", "C0504D" },
        { "accent3", "9BBB59" }, { "accent4", "8064A2" }, { "accent5", "4BACC6" }, { "accent6", "F79646" },
        { "hlink", "0000FF" }, { "folHlink", "800080" } };
    for (const auto& c : scheme) {
        colors += std::string("<a:") + c[0] + "><a:srgbClr val=\"" + c[1] + "\"/></a:" + c[0] + ">";
    }
    const std::string fill = "<a:solidFill><a:schemeClr val=\"phClr\"/></a:solidFill>";
    const std::string line = "<a:ln w=\"9525\">" + fill + "</a:ln>";
    const std::string font = "<a:latin typeface=\"Calibri\"/><a:ea typeface=\"\"/><a:cs typeface=\"\"/>";
    std::string effects;
    for (int i = 0; i < 3; ++i) {
        effects += "<a:effectStyle><a:effectLst/></a:effectStyle>";
    }
    return "<a:theme xmlns:a=\"http://schemas.openxmlformats.org/drawingml/2006/main\" name=\"Office Theme\">"
           "<a:themeElements><a:clrScheme name=\"Office\">"
           "<a:dk1><a:sysClr val=\"windowText\" lastClr=\"000000\"/></a:dk1>"
           "<a:lt1><a:sysClr val=\"window\" lastClr=\"FFFFFF\"/></a:lt1>" + colors + "</a:clrScheme>"
           "<a:fontScheme name=\"Office\"><a:majorFont>" + font + "</a:majorFont><a:minorFont>" + font + "</a:minorFont></a:fontScheme>"
           "<a:fmtScheme name=\"Office\">"
           "<a:fillStyleLst>" + fill + fill + fill + "</a:fillStyleLst>"
           "<a:lnStyleLst>" + line + line + line + "</a:lnStyleLst>"
           "<a:effectStyleLst>" + effects + "</a:effectStyleLst>"
           "<a:bgFillStyleLst>" + fill + fill + fill + "</a:bgFillStyleLst>"
           "</a:fmtScheme></a:themeElements><a:objectDefaults/><a:extraClrSchemeLst/></a:theme>";
}

//! The .pptx file: as slides2ppt writes it. Sizes in pixels at `dpi`.
bool pptxFile(const std::vector<PptSlide>& slides, const std::vector<std::string>& pictures, int widthPx, int heightPx, double dpi,
              const std::string& font, double headerSize, double creditsSize, const std::string& title, ByteArray& out)
{
    const double emuPerPixel = 914400.0 / dpi;
    const long slideWidth = std::lround(widthPx * emuPerPixel);
    const long slideHeight = std::lround(heightPx * emuPerPixel);
    const std::string rels = "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">";
    const std::string rel = PPTX_REL;
    const std::string ns = PPTX_NS;

    io::Buffer buffer;
    buffer.open(io::IODevice::WriteOnly);
    {
        ZipWriter zip(&buffer);
        auto add = [&zip](const std::string& path, const std::string& content) {
            zip.addFile(path, ByteArray(content.data(), content.size()));
        };
        for (size_t i = 0; i < pictures.size(); ++i) {
            add("ppt/media/image" + std::to_string(i + 1) + ".png", pictures[i]);
        }
        for (size_t n = 1; n <= slides.size(); ++n) {
            const PptSlide& s = slides[n - 1];
            std::string shapes = "<p:pic><p:nvPicPr><p:cNvPr id=\"2\" name=\"Music\"/><p:cNvPicPr><a:picLocks noChangeAspect=\"1\"/>"
                                 "</p:cNvPicPr><p:nvPr/></p:nvPicPr><p:blipFill><a:blip r:embed=\"rId2\"/><a:stretch><a:fillRect/>"
                                 "</a:stretch></p:blipFill><p:spPr><a:xfrm><a:off x=\"0\" y=\"0\"/><a:ext cx=\""
                                 + std::to_string(slideWidth) + "\" cy=\"" + std::to_string(slideHeight) + "\"/>"
                                 "</a:xfrm><a:prstGeom prst=\"rect\"><a:avLst/></a:prstGeom></p:spPr></p:pic>";
            shapes += pptxTextBox(3, "Header", s.header, std::lround(0.15 * 914400), std::lround(0.05 * 914400),
                                  slideWidth - std::lround(0.3 * 914400), headerSize, "l", font, false);
            if (!s.credits.empty()) {
                const long footerHeight = std::lround(creditsSize * 1.4 / 72 * 914400);
                shapes += pptxTextBox(4, "Credits", s.credits, 0, slideHeight - footerHeight - std::lround(0.04 * 914400), slideWidth,
                                      creditsSize, "ctr", font, true);
            }
            add("ppt/slides/slide" + std::to_string(n) + ".xml", XML_HEAD
                + ("<p:sld " + ns + "><p:cSld><p:spTree>") + pptxGroupProps() + shapes
                + "</p:spTree></p:cSld><p:clrMapOvr><a:masterClrMapping/></p:clrMapOvr></p:sld>");
            add("ppt/slides/_rels/slide" + std::to_string(n) + ".xml.rels", XML_HEAD + rels
                + "<Relationship Id=\"rId1\" Type=\"" + rel + "/slideLayout\" Target=\"../slideLayouts/slideLayout1.xml\"/>"
                + "<Relationship Id=\"rId2\" Type=\"" + rel + "/image\" Target=\"../media/image" + std::to_string(s.picture + 1)
                + ".png\"/></Relationships>");
        }

        std::string slideIds, slideRels, slideTypes;
        for (size_t n = 1; n <= slides.size(); ++n) {
            slideIds += "<p:sldId id=\"" + std::to_string(255 + n) + "\" r:id=\"rId" + std::to_string(n + 5) + "\"/>";
            slideRels += "<Relationship Id=\"rId" + std::to_string(n + 5) + "\" Type=\"" + rel + "/slide\" Target=\"slides/slide"
                         + std::to_string(n) + ".xml\"/>";
            slideTypes += "<Override PartName=\"/ppt/slides/slide" + std::to_string(n) + ".xml\" "
                          "ContentType=\"application/vnd.openxmlformats-officedocument.presentationml.slide+xml\"/>";
        }
        add("ppt/presentation.xml", XML_HEAD + ("<p:presentation " + ns + " saveSubsetFonts=\"1\">")
            + "<p:sldMasterIdLst><p:sldMasterId id=\"2147483648\" r:id=\"rId1\"/></p:sldMasterIdLst>"
            + "<p:sldIdLst>" + slideIds + "</p:sldIdLst>"
            + "<p:sldSz cx=\"" + std::to_string(slideWidth) + "\" cy=\"" + std::to_string(slideHeight)
            + "\"/><p:notesSz cx=\"6858000\" cy=\"9144000\"/></p:presentation>");
        add("ppt/_rels/presentation.xml.rels", XML_HEAD + rels
            + "<Relationship Id=\"rId1\" Type=\"" + rel + "/slideMaster\" Target=\"slideMasters/slideMaster1.xml\"/>"
            + "<Relationship Id=\"rId2\" Type=\"" + rel + "/theme\" Target=\"theme/theme1.xml\"/>"
            + "<Relationship Id=\"rId3\" Type=\"" + rel + "/presProps\" Target=\"presProps.xml\"/>"
            + "<Relationship Id=\"rId4\" Type=\"" + rel + "/viewProps\" Target=\"viewProps.xml\"/>"
            + "<Relationship Id=\"rId5\" Type=\"" + rel + "/tableStyles\" Target=\"tableStyles.xml\"/>"
            + slideRels + "</Relationships>");
        add("ppt/presProps.xml", XML_HEAD + ("<p:presentationPr " + ns + "/>"));
        add("ppt/viewProps.xml", XML_HEAD + ("<p:viewPr " + ns + "/>"));
        add("ppt/tableStyles.xml", XML_HEAD + std::string("<a:tblStyleLst xmlns:a=\"http://schemas.openxmlformats.org/drawingml/2006/main\" "
                                                          "def=\"{5C22544A-7EE6-4342-B048-85BDC9FD1C3A}\"/>"));
        add("ppt/slideMasters/slideMaster1.xml", XML_HEAD
            + ("<p:sldMaster " + ns + "><p:cSld><p:bg><p:bgPr><a:solidFill><a:srgbClr val=\"FFFFFF\"/></a:solidFill>")
            + "<a:effectLst/></p:bgPr></p:bg><p:spTree>" + pptxGroupProps() + "</p:spTree></p:cSld>"
            + "<p:clrMap bg1=\"lt1\" tx1=\"dk1\" bg2=\"lt2\" tx2=\"dk2\" accent1=\"accent1\" accent2=\"accent2\" "
            + "accent3=\"accent3\" accent4=\"accent4\" accent5=\"accent5\" accent6=\"accent6\" hlink=\"hlink\" folHlink=\"folHlink\"/>"
            + "<p:sldLayoutIdLst><p:sldLayoutId id=\"2147483649\" r:id=\"rId1\"/></p:sldLayoutIdLst></p:sldMaster>");
        add("ppt/slideMasters/_rels/slideMaster1.xml.rels", XML_HEAD + rels
            + "<Relationship Id=\"rId1\" Type=\"" + rel + "/slideLayout\" Target=\"../slideLayouts/slideLayout1.xml\"/>"
            + "<Relationship Id=\"rId2\" Type=\"" + rel + "/theme\" Target=\"../theme/theme1.xml\"/></Relationships>");
        add("ppt/slideLayouts/slideLayout1.xml", XML_HEAD
            + ("<p:sldLayout " + ns + " type=\"blank\" preserve=\"1\"><p:cSld name=\"Blank\"><p:spTree>") + pptxGroupProps()
            + "</p:spTree></p:cSld><p:clrMapOvr><a:masterClrMapping/></p:clrMapOvr></p:sldLayout>");
        add("ppt/slideLayouts/_rels/slideLayout1.xml.rels", XML_HEAD + rels
            + "<Relationship Id=\"rId1\" Type=\"" + rel + "/slideMaster\" Target=\"../slideMasters/slideMaster1.xml\"/></Relationships>");
        add("ppt/theme/theme1.xml", XML_HEAD + pptxTheme());
        add("[Content_Types].xml", XML_HEAD
            + std::string("<Types xmlns=\"http://schemas.openxmlformats.org/package/2006/content-types\">"
                          "<Default Extension=\"rels\" ContentType=\"application/vnd.openxmlformats-package.relationships+xml\"/>"
                          "<Default Extension=\"xml\" ContentType=\"application/xml\"/>"
                          "<Default Extension=\"png\" ContentType=\"image/png\"/>"
                          "<Override PartName=\"/ppt/presentation.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.presentationml.presentation.main+xml\"/>"
                          "<Override PartName=\"/ppt/slideMasters/slideMaster1.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.presentationml.slideMaster+xml\"/>"
                          "<Override PartName=\"/ppt/slideLayouts/slideLayout1.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.presentationml.slideLayout+xml\"/>"
                          "<Override PartName=\"/ppt/theme/theme1.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.theme+xml\"/>"
                          "<Override PartName=\"/ppt/presProps.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.presentationml.presProps+xml\"/>"
                          "<Override PartName=\"/ppt/viewProps.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.presentationml.viewProps+xml\"/>"
                          "<Override PartName=\"/ppt/tableStyles.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.presentationml.tableStyles+xml\"/>"
                          "<Override PartName=\"/docProps/core.xml\" ContentType=\"application/vnd.openxmlformats-package.core-properties+xml\"/>"
                          "<Override PartName=\"/docProps/app.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.extended-properties+xml\"/>")
            + slideTypes + "</Types>");
        add("_rels/.rels", XML_HEAD + rels
            + "<Relationship Id=\"rId1\" Type=\"" + rel + "/officeDocument\" Target=\"ppt/presentation.xml\"/>"
            + "<Relationship Id=\"rId2\" Type=\"http://schemas.openxmlformats.org/package/2006/relationships/metadata/core-properties\" "
            + "Target=\"docProps/core.xml\"/>"
            + "<Relationship Id=\"rId3\" Type=\"" + rel + "/extended-properties\" Target=\"docProps/app.xml\"/></Relationships>");
        add("docProps/core.xml", XML_HEAD
            + std::string("<cp:coreProperties xmlns:cp=\"http://schemas.openxmlformats.org/package/2006/metadata/core-properties\" "
                          "xmlns:dc=\"http://purl.org/dc/elements/1.1/\"><dc:title>") + escapeXml(title)
            + "</dc:title></cp:coreProperties>");
        add("docProps/app.xml", XML_HEAD
            + std::string("<Properties xmlns=\"http://schemas.openxmlformats.org/officeDocument/2006/extended-properties\">"
                          "<Application>MuseScore Composer</Application><Slides>") + std::to_string(slides.size())
            + "</Slides></Properties>");
        zip.close();
        if (zip.hasError()) {
            return false;
        }
    }
    out = buffer.data();
    return true;
}

bool writeFile(const std::string& path, const std::string& data, std::string& error)
{
    const Ret ret = io::File::writeFile(io::path_t(path), ByteArray(data.data(), data.size()));
    if (!ret) {
        error = "can't write " + path + ": " + ret.toString();
    }
    return bool(ret);
}
}

bool noqt::Document::isSlides() const
{
    return !m->score->metaTag(String(hymnal::SLIDES_FORMAT_TAG)).isEmpty();
}

std::string noqt::Document::slidesTitle() const
{
    std::string title = metaTag(m->score, hymnal::SLIDES_TITLE_TAG);
    if (title.empty()) {
        title = this->title();
    }
    return title.empty() ? std::string("Slides") : title;
}

bool noqt::Document::exportPresentation(const PresentationOptions& o, const std::string& folder, std::vector<std::string>& written,
                                        std::string& error)
{
    m->endEditText();
    MasterScore* score = m->score;
    if (!isSlides()) {
        error = "this score isn't slides: make them with Format > Convert to Slides";
        return false;
    }
    if (!o.pptx && !o.ppt && !o.pdf && !o.png) {
        error = "no format chosen";
        return false;
    }
    if (o.dpi < 50 || o.dpi > 1200) {
        error = "use a resolution from 50 to 1200 dpi";
        return false;
    }
    hymnal::updateSlidesInfo(score); // (the slide list as the score is laid out now)

    const std::string title = slidesTitle();
    std::vector<std::string> labels = split(metaTag(score, hymnal::SLIDES_PAGES_TAG), ',');
    labels.erase(std::remove(labels.begin(), labels.end(), std::string()), labels.end());
    const size_t count = std::min(labels.size(), m->pages.size());
    if (count == 0) {
        error = "the score has no slides";
        return false;
    }

    // the slides in page order, then in the order they're shown: each verse and then the chorus
    std::vector<Slide> slides;
    for (size_t i = 0; i < count; ++i) {
        Slide s;
        s.label = labels[i];
        s.page = i;
        if (s.label.rfind("C-", 0) == 0) {
            s.chorus = true;
            s.header = s.label + " - " + title;
        } else if (s.label.find('-') != std::string::npos && std::isdigit(static_cast<unsigned char>(s.label[0]))) {
            s.verse = std::atoi(s.label.c_str());
            s.header = s.label + " - " + title;
        } else {
            s.header = s.label;
        }
        slides.push_back(s);
    }
    std::vector<size_t> sequence;
    const bool hasChorus = std::any_of(slides.begin(), slides.end(), [](const Slide& s) { return s.chorus; });
    if (o.chorusOnce || !hasChorus) {
        for (size_t i = 0; i < slides.size(); ++i) {
            sequence.push_back(i);
        }
    } else {
        const int verses = std::max(1, std::atoi(metaTag(score, hymnal::SLIDES_VERSES_TAG).c_str()));
        for (int verse = 1; verse <= verses; ++verse) {
            for (size_t i = 0; i < slides.size(); ++i) {
                if (slides[i].verse == verse) {
                    sequence.push_back(i);
                }
            }
            for (size_t i = 0; i < slides.size(); ++i) {
                if (slides[i].chorus) {
                    sequence.push_back(i);
                }
            }
        }
    }
    const std::string credits = creditsText(metaTag(score, hymnal::SLIDES_LYRICIST_TAG), metaTag(score, hymnal::SLIDES_COMPOSER_TAG));

    const PageInfo first = page(0);
    const std::string baseName = safeFilename(title) + " (" + aspectName(first.width, first.height) + ")";
    const int widthPx = std::max(1, static_cast<int>(std::lround(first.width / UNITS_PER_INCH * o.dpi)));
    const int heightPx = std::max(1, static_cast<int>(std::lround(first.height / UNITS_PER_INCH * o.dpi)));

    // the header (and the credits) drawn on a page, for the PDF and the pictures
    auto drawText = [&](Painter& painter, const PageInfo& info, const std::string& header, const std::string& footer) {
        painter.setPen(Pen(Color(0, 0, 0)));
        Font font(Font::FontFamily(o.font), Font::Type::Unknown);
        font.setPointSizeF(o.headerSize);
        painter.setFont(font);
        // in an object of its own, begun after the pen and font are set: the recorder gives an
        // object's first drawing the state it has when the object begins
        painter.beginObject("slide_header");
        const double x = 0.15 * UNITS_PER_INCH, y = 0.05 * UNITS_PER_INCH;
        painter.drawText(RectF(x, y, info.width - 2 * x, info.height / 2), AlignLeft | AlignTop, String::fromUtf8(header.c_str()));
        if (!footer.empty()) {
            font.setPointSizeF(o.creditsSize);
            painter.setFont(font);
            painter.drawText(RectF(0, 0, info.width, info.height - 0.04 * UNITS_PER_INCH), AlignHCenter | AlignBottom,
                             String::fromUtf8(footer.c_str()));
        }
        painter.endObject();
    };
    auto picture = [&](size_t pageIdx, const std::string& header, const std::string& footer) {
        const PageInfo info = page(pageIdx);
        const std::shared_ptr<DrawData> drawing = m->paintPage(pageIdx, true, header.empty() ? std::function<void(Painter&)>()
                                                               : [&](Painter& p) { drawText(p, info, header, footer); });
        PngOptions png;
        png.width = widthPx;
        png.height = heightPx;
        png.dpi = o.dpi;
        png.transparent = false; // (slides are white)
        const double scale = o.dpi / UNITS_PER_INCH;
        PageRasterizer rasterizer;
        RenderStats stats;
        return makePng(png, [&](int y, int rows, uint8_t* rgb) {
            rasterizer.render(*drawing, scale, 0, y / scale, rgb, png.width, rows, png.width * 3, stats, false);
        });
    };

    if (o.png) {
        for (size_t i = 0; i < slides.size(); ++i) {
            const std::string data = picture(slides[i].page, slides[i].header, !sequence.empty() && sequence[0] == i ? credits : "");
            const std::string path = joinPath(folder, safeFilename(title) + " - " + slides[i].label + ".png");
            if (data.empty() || !writeFile(path, data, error)) {
                if (error.empty()) {
                    error = "can't make the picture of slide " + slides[i].label;
                }
                return false;
            }
            written.push_back(path);
        }
    }

    if (o.pdf) {
        PdfExporter pdf(title, metaTag(score, hymnal::SLIDES_COMPOSER_TAG));
        RenderStats stats;
        for (size_t n = 0; n < sequence.size(); ++n) {
            const Slide& s = slides[sequence[n]];
            const PageInfo info = page(s.page);
            const std::string footer = n == 0 ? credits : std::string();
            pdf.addPage(*m->paintPage(s.page, true, [&](Painter& p) { drawText(p, info, s.header, footer); }),
                        SizeF(info.width, info.height), stats);
        }
        const std::string path = joinPath(folder, baseName + ".pdf");
        if (!writeFile(path, pdf.finish(), error)) {
            return false;
        }
        written.push_back(path);
    }

    if (o.pptx || o.ppt) {
        // the pages as pictures (once each, even if shown again), the header as text
        std::vector<std::string> pictures;
        std::vector<size_t> pictureOfSlide(slides.size(), 0);
        for (size_t i = 0; i < slides.size(); ++i) {
            pictureOfSlide[i] = pictures.size();
            pictures.push_back(picture(slides[i].page, std::string(), std::string()));
            if (pictures.back().empty()) {
                error = "can't make the picture of slide " + slides[i].label;
                return false;
            }
        }
        std::vector<PptSlide> shown;
        for (size_t n = 0; n < sequence.size(); ++n) {
            PptSlide s;
            s.picture = pictureOfSlide[sequence[n]];
            s.header = slides[sequence[n]].header;
            s.credits = n == 0 ? credits : std::string();
            shown.push_back(s);
        }
        if (o.pptx) {
            ByteArray data;
            const std::string path = joinPath(folder, baseName + ".pptx");
            if (!pptxFile(shown, pictures, widthPx, heightPx, o.dpi, o.font, o.headerSize, o.creditsSize, title, data)) {
                error = "can't make the .pptx file";
                return false;
            }
            if (!writeFile(path, std::string(reinterpret_cast<const char*>(data.constData()), data.size()), error)) {
                return false;
            }
            written.push_back(path);
        }
        if (o.ppt) {
            const int width = static_cast<int>(std::lround(first.width / UNITS_PER_INCH * 576));
            const int height = static_cast<int>(std::lround(first.height / UNITS_PER_INCH * 576));
            const std::string path = joinPath(folder, baseName + ".ppt");
            if (!writeFile(path, pptFile(shown, pictures, width, height, o.font, o.headerSize, o.creditsSize), error)) {
                return false;
            }
            written.push_back(path);
        }
    }
    return true;
}

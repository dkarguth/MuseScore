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
#include "pngexport.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

#include <zlib.h>

namespace {
const int BAND_ROWS = 256;

void put32(std::string& s, uint32_t v)
{
    s += static_cast<char>(v >> 24);
    s += static_cast<char>(v >> 16);
    s += static_cast<char>(v >> 8);
    s += static_cast<char>(v);
}

void chunk(std::string& file, const char* type, const std::string& data)
{
    put32(file, static_cast<uint32_t>(data.size()));
    const std::string body = type + data;
    file += body;
    put32(file, static_cast<uint32_t>(crc32(0, reinterpret_cast<const Bytef*>(body.data()), static_cast<uInt>(body.size()))));
}
}

std::string makePng(const PngOptions& o, const RenderRows& render)
{
    const int channels = (o.grayscale ? 1 : 3) + (o.transparent ? 1 : 0);
    static const char COLOUR_TYPES[] = { 0, 0, 4, 2, 6 }; // by number of channels

    std::string file("\x89PNG\r\n\x1a\n", 8);
    std::string header;
    put32(header, static_cast<uint32_t>(o.width));
    put32(header, static_cast<uint32_t>(o.height));
    header += '\x08';
    header += COLOUR_TYPES[channels];
    header += std::string(3, '\0');
    chunk(file, "IHDR", header);
    std::string density;
    const uint32_t perMeter = static_cast<uint32_t>(std::lround(o.dpi / 0.0254));
    put32(density, perMeter);
    put32(density, perMeter);
    density += '\x01';
    chunk(file, "pHYs", density);

    z_stream z;
    std::memset(&z, 0, sizeof(z));
    if (deflateInit(&z, 7) != Z_OK) {
        return std::string();
    }
    std::string packed;
    std::vector<uint8_t> buffer(65536);
    auto compress = [&](const uint8_t* data, size_t size, int flush) {
        z.next_in = const_cast<Bytef*>(data);
        z.avail_in = static_cast<uInt>(size);
        int result = Z_OK;
        do {
            z.next_out = buffer.data();
            z.avail_out = static_cast<uInt>(buffer.size());
            result = deflate(&z, flush);
            packed.append(reinterpret_cast<const char*>(buffer.data()), buffer.size() - z.avail_out);
        } while (z.avail_out == 0 && result != Z_STREAM_END);
        if (packed.size() > 1 << 20) {
            chunk(file, "IDAT", packed);
            packed.clear();
        }
    };

    const size_t rowPixels = static_cast<size_t>(o.width);
    const size_t rowBytes = rowPixels * static_cast<size_t>(channels);
    std::vector<uint8_t> white(rowPixels * 3 * BAND_ROWS);
    std::vector<uint8_t> black(o.transparent ? white.size() : 0);
    std::vector<uint8_t> row(rowBytes), previous(rowBytes, 0), filtered(rowBytes + 1);
    for (int y = 0; y < o.height; y += BAND_ROWS) {
        const int count = std::min(BAND_ROWS, o.height - y);
        std::fill(white.begin(), white.end(), 255);
        render(y, count, white.data());
        if (o.transparent) {
            // on white and on black: the difference tells how opaque each pixel is
            std::fill(black.begin(), black.end(), 0);
            render(y, count, black.data());
        }
        for (int i = 0; i < count; ++i) {
            const uint8_t* w = white.data() + static_cast<size_t>(i) * rowPixels * 3;
            const uint8_t* b = o.transparent ? black.data() + static_cast<size_t>(i) * rowPixels * 3 : nullptr;
            uint8_t* out = row.data();
            for (size_t x = 0; x < rowPixels; ++x, w += 3) {
                int c[3] = { w[0], w[1], w[2] };
                int alpha = 255;
                if (b) {
                    const int difference = std::max({ w[0] - b[0], w[1] - b[1], w[2] - b[2], 0 });
                    alpha = 255 - difference;
                    for (int k = 0; k < 3; ++k) {
                        c[k] = alpha > 0 ? std::min(255, (b[k] * 255 + alpha / 2) / alpha) : 0;
                    }
                    b += 3;
                }
                if (o.grayscale) {
                    *out++ = static_cast<uint8_t>((c[0] * 11 + c[1] * 16 + c[2] * 5) / 32);
                } else {
                    *out++ = static_cast<uint8_t>(c[0]);
                    *out++ = static_cast<uint8_t>(c[1]);
                    *out++ = static_cast<uint8_t>(c[2]);
                }
                if (o.transparent) {
                    *out++ = static_cast<uint8_t>(alpha);
                }
            }
            // the "up" filter suits staves and stems
            filtered[0] = 2;
            for (size_t k = 0; k < rowBytes; ++k) {
                filtered[k + 1] = static_cast<uint8_t>(row[k] - previous[k]);
            }
            compress(filtered.data(), filtered.size(), Z_NO_FLUSH);
            row.swap(previous);
        }
    }
    compress(nullptr, 0, Z_FINISH);
    deflateEnd(&z);
    if (!packed.empty()) {
        chunk(file, "IDAT", packed);
    }
    chunk(file, "IEND", std::string());
    return file;
}

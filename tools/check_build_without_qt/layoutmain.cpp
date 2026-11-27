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

//! score_layout_noqt <score.mscz> <outdir> [--substitute "Missing Family=Installed Family"]... [--png-dpi N [--colors 256]]
//!
//! Loads a score, lays it out and writes each page as SVG (and, with --png-dpi,
//! as PPM rendered by the FreeType rasterizer), using only the engraving engine
//! and MuseScore's own FreeType font engine: no Qt at all.

#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "noqtengine.h"
#include "palette.h"

static void printStats(const RenderStats& st)
{
    std::printf("(%zu paths, %zu polygons, %zu texts, %zu glyphs, %zu missing glyphs, %zu pixmaps skipped",
                st.paths, st.polygons, st.texts, st.glyphs, st.missingGlyphs, st.pixmaps);
    if (st.dashedAsSolid) {
        std::printf(", %zu dashed drawn solid", st.dashedAsSolid);
    }
    std::printf(")\n");
}

int main(int argc, char** argv)
{
    if (argc < 3) {
        std::fprintf(stderr, "usage: %s <score.mscz> <outdir> [--substitute \"Missing=Installed\"]... [--png-dpi N [--colors 256]]\n", argv[0]);
        return 2;
    }
    const std::string scorePath = argv[1];
    const std::filesystem::path outDir = argv[2];
    noqt::EngineOptions options;
    std::vector<noqt::FontSubstitute>& substitutes = options.substitutes;
    double rasterDpi = 0.0;
    bool paletteColours = false;
    for (int i = 3; i + 1 < argc; i += 2) {
        const std::string opt = argv[i];
        const std::string arg = argv[i + 1];
        if (opt == "--substitute") {
            const size_t eq = arg.find('=');
            if (eq != std::string::npos) {
                substitutes.push_back({ arg.substr(0, eq), arg.substr(eq + 1) });
            }
        } else if (opt == "--png-dpi") {
            rasterDpi = std::stod(arg);
        } else if (opt == "--colors") {
            paletteColours = arg == "256";
        }
    }
    std::filesystem::create_directories(outDir);

    // A packaged build keeps the engine's fonts and styles in "resources" next to the executable
    const std::filesystem::path resources = std::filesystem::u8path(argv[0]).parent_path() / "resources";
    std::error_code ec;
    if (std::filesystem::is_directory(resources, ec)) {
        options.resourceRoot = resources.u8string();
    }

    std::string error;
    noqt::EngineInfo info;
    if (!noqt::initEngine(options, error, &info)) {
        std::fprintf(stderr, "%s\n", error.c_str());
        return 2;
    }
    std::printf("System fonts: %zu families\n", info.systemFontFamilies);
    for (const auto& sub : substitutes) {
        std::printf("Substitute:   %s -> %s\n", sub.missing.c_str(), sub.installed.c_str());
    }

    std::unique_ptr<noqt::Document> doc = noqt::Document::open(scorePath, error);
    if (!doc) {
        std::fprintf(stderr, "failed to load %s: %s\n", scorePath.c_str(), error.c_str());
        return 1;
    }

    std::printf("Title:    %s\n", doc->title().c_str());
    std::printf("Staves:   %zu\n", doc->staffCount());
    std::printf("Measures: %zu\n", doc->measureCount());
    std::printf("Pages:    %zu\n", doc->pageCount());

    for (size_t pi = 0; pi < doc->pageCount(); ++pi) {
        const noqt::PageInfo page = doc->page(pi);
        std::printf("  page %zu: %zu systems, %zu measures\n", pi + 1, page.systems, page.measures);

        RenderStats st;
        const std::string out = (outDir / ("page-" + std::to_string(pi + 1) + ".svg")).string();
        if (!doc->writeSvg(pi, out, st)) {
            std::fprintf(stderr, "can't write %s\n", out.c_str());
            return 1;
        }
        std::printf("    -> %s ", out.c_str());
        printStats(st);

        if (rasterDpi > 0) {
            const double scale = rasterDpi / noqt::UNITS_PER_INCH;
            const int w = static_cast<int>(std::ceil(page.width * scale));
            const int h = static_cast<int>(std::ceil(page.height * scale));
            std::vector<uint8_t> rgb(static_cast<size_t>(w) * h * 3);
            RenderStats rs;
            doc->renderRgb(pi, scale, 0, 0, rgb.data(), w, h, w * 3, rs);
            if (paletteColours) {
                noqt::reduceToStaticPalette(rgb.data(), w, h, w * 3);
            }
            const std::string ppm = (outDir / ("page-" + std::to_string(pi + 1) + ".ppm")).string();
            std::ofstream f(ppm, std::ios::binary);
            f << "P6\n" << w << " " << h << "\n255\n";
            f.write(reinterpret_cast<const char*>(rgb.data()), static_cast<std::streamsize>(rgb.size()));
            std::printf("    -> %s %dx%d ", ppm.c_str(), w, h);
            printStats(rs);
        }
    }
    return 0;
}

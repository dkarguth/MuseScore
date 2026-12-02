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

//! The notation that can be added to a score: shared by addnotation.cpp (adding it) and
//! notationpalette.cpp (the palette's cells). Not for the UI.

#include <functional>
#include <string>
#include <vector>

#include "engraving/dom/engravingitem.h"
#include "engraving/dom/masterscore.h"
#include "engraving/types/types.h"

#include "noqtengine.h"

namespace noqt::detail {
struct NotationEntry {
    std::string id;
    std::string menu;
    std::string label;
    // One of:
    std::function<mu::engraving::EngravingItem*(mu::engraving::Score*)> make;           // what a palette applies
    mu::engraving::TextStyleType text = mu::engraving::TextStyleType::DEFAULT;          // a text to type
    std::function<void(mu::engraving::MasterScore*)> edit;                              // a change to the selection
    int command = -1;                                                                   // a noqt::Command
    bool inMenu = true;
    // How a palette cell shows it, if not by what make() gives:
    uint32_t icon = 0;                                                                  // of MuseScore's icon font
    std::function<mu::engraving::EngravingItem*(mu::engraving::Score*)> preview;
};

const std::vector<NotationEntry>& notationEntries();
const NotationEntry* findNotationEntry(const std::string& id);
}

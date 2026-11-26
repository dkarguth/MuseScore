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

#include <QtGlobal>

namespace muse::ui {
//! True when the app uses the classic (Qt Widgets) main window.
//! In that mode the UI follows the platform's Qt style and palette
//! (Windows style on Windows, qt6ct / Kvantum on Linux) instead of MuseScore's own themes.
//! TODO Replace the environment variable (MU_WIDGETS_SHELL=1) with a proper setting
inline bool isClassicShell()
{
    static const bool classic = qEnvironmentVariableIntValue("MU_WIDGETS_SHELL") == 1;
    return classic;
}
}

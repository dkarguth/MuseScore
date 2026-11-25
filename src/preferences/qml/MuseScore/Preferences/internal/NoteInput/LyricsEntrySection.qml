/*
 * SPDX-License-Identifier: GPL-3.0-only
 * MuseScore-Studio-CLA-applies
 *
 * MuseScore Studio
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
import QtQuick

import Muse.UiComponents

import "../../internal"

BaseSection {
    id: root

    property bool shiftSpaceMovesBack: true
    property bool showTextStylePopup: true

    signal shiftSpaceMovesBackChangeRequested(bool value)
    signal showTextStylePopupChangeRequested(bool value)

    title: qsTrc("preferences", "Lyrics entry")

    CheckBox {
        width: parent.width

        text: qsTrc("preferences", "Shift+Space moves back to the previous syllable (when off, it works like Space)")

        checked: root.shiftSpaceMovesBack

        navigation.name: "LyricsShiftSpaceMovesBack"
        navigation.panel: root.navigation
        navigation.row: 0

        onClicked: {
            root.shiftSpaceMovesBackChangeRequested(!root.shiftSpaceMovesBack)
        }
    }

    CheckBox {
        width: parent.width

        text: qsTrc("preferences", "Show the text formatting popup while entering lyrics")

        checked: root.showTextStylePopup

        navigation.name: "ShowTextStylePopupForLyrics"
        navigation.panel: root.navigation
        navigation.row: 1

        onClicked: {
            root.showTextStylePopupChangeRequested(!root.showTextStylePopup)
        }
    }
}

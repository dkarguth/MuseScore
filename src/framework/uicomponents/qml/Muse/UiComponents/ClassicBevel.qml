/*
 * SPDX-License-Identifier: GPL-3.0-only
 * MuseScore-CLA-applies
 *
 * MuseScore
 * Music Composition & Notation
 *
 * Copyright (C) 2021 MuseScore Limited and others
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

//! 3D edge of a classic (Windows 2000 / CDE style) control:
//! light top-left and dark bottom-right edges when raised, the opposite when sunken.
//! Used when ui.theme.classicStyle is on (Qt Widgets main window).

import QtQuick

import Muse.Ui

Item {
    id: root

    property bool sunken: false
    property int edgeWidth: 1

    readonly property color topLeftColor: sunken ? ui.theme.bevelDarkColor : ui.theme.bevelLightColor
    readonly property color bottomRightColor: sunken ? ui.theme.bevelLightColor : ui.theme.bevelDarkColor

    Rectangle {
        anchors.top: parent.top
        anchors.left: parent.left
        anchors.right: parent.right
        height: root.edgeWidth
        color: root.topLeftColor
    }

    Rectangle {
        anchors.top: parent.top
        anchors.left: parent.left
        anchors.bottom: parent.bottom
        width: root.edgeWidth
        color: root.topLeftColor
    }

    Rectangle {
        anchors.bottom: parent.bottom
        anchors.left: parent.left
        anchors.right: parent.right
        height: root.edgeWidth
        color: root.bottomRightColor
    }

    Rectangle {
        anchors.top: parent.top
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        width: root.edgeWidth
        color: root.bottomRightColor
    }
}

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

//! Content of one QDockWidget of the Qt Widgets main window (QQuickWidget content).
//! `panelName` uses the same dock names as NotationPageModel / appshelltypes.h.

import QtQuick

import Muse.Ui
import Muse.UiComponents

import MuseScore.NotationScene
import MuseScore.Palette
import MuseScore.Inspector
import MuseScore.InstrumentsScene
import MuseScore.Playback

Rectangle {
    id: root

    property string panelName: ""
    property var notationView: null
    property int navigationOrder: 4

    color: ui.theme.backgroundPrimaryColor

    NavigationSection {
        id: navSec
        name: root.panelName
        order: root.navigationOrder
    }

    Loader {
        anchors.fill: parent

        sourceComponent: {
            switch (root.panelName) {
            case "palettesPanel": return palettesComp
            case "instrumentsPanel": return layoutComp
            case "inspectorPanel": return inspectorComp
            case "selectionFiltersPanel": return selectionFilterComp
            case "undoHistoryPanel": return undoHistoryComp
            case "mixerPanel": return mixerComp
            case "pianoKeyboardPanel": return pianoKeyboardComp
            case "timelinePanel": return timelineComp
            }
            return null
        }
    }

    Component {
        id: palettesComp
        PalettesPanel {
            navigationSection: navSec
        }
    }

    Component {
        id: layoutComp
        LayoutPanel {
            navigationSection: navSec
        }
    }

    Component {
        id: inspectorComp
        InspectorForm {
            navigationSection: navSec
            notationView: root.notationView
        }
    }

    Component {
        id: selectionFilterComp
        SelectionFilterPanel {
            navigationSection: navSec
        }
    }

    Component {
        id: undoHistoryComp
        UndoHistoryPanel {
            navigationSection: navSec
        }
    }

    Component {
        id: mixerComp
        MixerPanel {
            navigationSection: navSec
        }
    }

    Component {
        id: pianoKeyboardComp
        PianoKeyboardPanel {
            navigationSection: navSec
        }
    }

    Component {
        id: timelineComp
        Timeline {
            navigationSection: navSec
        }
    }
}

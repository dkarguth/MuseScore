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

//! Central widget of the Qt Widgets main window (QQuickWidget content).
//! Besides the score view, it hosts the application-wide QML services
//! that AppWindow.qml/WindowContent.qml host in the QML shell.

import QtQuick

import Muse.Ui
import Muse.UiComponents
import Muse.Shortcuts
import Muse.Tours

import MuseScore.NotationScene

Rectangle {
    id: root

    readonly property var paintView: notationView.paintView

    signal pageRequested(var uri, var params)

    color: ui.theme.backgroundPrimaryColor

    function onPageOpened() {
        interactiveProvider.onPageOpened()
    }

    Component.onCompleted: {
        ui.rootItem = root
    }

    InteractiveProvider {
        id: interactiveProvider
        topParent: root

        onRequestedDockPage: function(uri, params) {
            root.pageRequested(uri, params)
        }
    }

    ToolTipProvider { }

    ToursProvider { }

    //! NOTE Need only create
    Shortcuts { }

    NotationView {
        id: notationView

        anchors.fill: parent

        name: "MainNotationView"
        isMainView: true
    }
}

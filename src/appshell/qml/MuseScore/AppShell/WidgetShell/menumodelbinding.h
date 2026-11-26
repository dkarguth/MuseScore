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

#include <functional>

#include <QObject>
#include <QPointer>
#include <QHash>
#include <QIcon>

#include "uicomponents/qml/Muse/UiComponents/abstractmenumodel.h"
#include "uicomponents/qml/Muse/UiComponents/menuitem.h"

class QAction;
class QMenu;
class QMenuBar;
class QToolBar;

namespace mu::appshell {
using ItemHandler = std::function<void (const QString& itemId)>;

//! Icon for a MuseScore icon-font glyph, or a null icon for IconCode::NONE
QIcon iconForCode(muse::ui::IconCode::Code code);

//! Fill a QMenu from a MuseScore MenuItemList.
//! Submenus are filled lazily, every time they are about to be shown,
//! so their enabled/checked state is always current.
void populateMenu(QMenu* menu, const muse::uicomponents::MenuItemList& items, const ItemHandler& handler);

//! Keeps a QMenuBar in sync with an AbstractMenuModel (e.g. AppMenuModel)
class MenuBarBinding : public QObject
{
    Q_OBJECT
public:
    MenuBarBinding(QMenuBar* menuBar, muse::uicomponents::AbstractMenuModel* model, QObject* parent = nullptr);

private:
    void rebuild();

    QPointer<QMenuBar> m_menuBar;
    muse::uicomponents::AbstractMenuModel* m_model = nullptr;
};

//! Keeps a QToolBar in sync with an AbstractMenuModel whose top-level items are
//! toolbar buttons (e.g. NoteInputBarModel). Items with subitems become drop-down buttons;
//! a change of "section" between neighbouring items inserts a separator.
class ToolBarBinding : public QObject
{
    Q_OBJECT
public:
    ToolBarBinding(QToolBar* toolBar, muse::uicomponents::AbstractMenuModel* model, QObject* parent = nullptr);

    //! Optional: extra condition for every item's enabled state (e.g. NoteInputBarModel::isInputAllowed)
    void setEnabledCondition(std::function<bool()> cond);
    void updateEnabled();

private:
    void rebuild();
    void updateAction(QAction* action, const muse::uicomponents::MenuItem* item);
    void handle(const QString& itemId);

    QPointer<QToolBar> m_toolBar;
    muse::uicomponents::AbstractMenuModel* m_model = nullptr;
    QHash<const muse::uicomponents::MenuItem*, QAction*> m_actions;
    std::function<bool()> m_enabledCondition;
};

//! A QToolBar made of plain action codes from the UiActionsRegister
//! (like a classic "Standard" toolbar); an empty code means a separator.
class ActionCodesToolBarBinding : public QObject, public muse::Contextable, public muse::async::Asyncable
{
    Q_OBJECT

    muse::ContextInject<muse::ui::IUiActionsRegister> uiActionsRegister = { this };
    muse::ContextInject<muse::actions::IActionsDispatcher> dispatcher = { this };
    muse::ContextInject<muse::shortcuts::IShortcutsRegister> shortcutsRegister = { this };

public:
    ActionCodesToolBarBinding(const muse::modularity::ContextPtr& ctx, QToolBar* toolBar,
                              const std::vector<muse::actions::ActionCode>& codes, QObject* parent = nullptr);

private:
    void updateStates(const muse::actions::ActionCodeList& codes);
    void updateAction(const muse::actions::ActionCode& code);

    QPointer<QToolBar> m_toolBar;
    std::map<muse::actions::ActionCode, QAction*> m_actions;
};
}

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
#include "menumodelbinding.h"

#include <QAction>
#include <QMenu>
#include <QMenuBar>
#include <QTimer>
#include <QToolBar>
#include <QToolButton>

#include "ui/iuiconfiguration.h"

#include "glyphiconengine.h"

#include "log.h"

using namespace mu::appshell;
using namespace muse;
using namespace muse::uicomponents;

namespace {
QString iconFontFamily()
{
    static GlobalInject<ui::IUiConfiguration> configuration;
    return configuration() ? QString::fromStdString(configuration()->iconsFontFamily()) : QString();
}

bool isSeparator(const MenuItem* item)
{
    return !item || (item->translatedTitle().isEmpty() && item->subitems().isEmpty());
}

bool isCheckable(const MenuItem* item)
{
    return item->action().checkable == ui::Checkable::Yes;
}

QString menuText(const MenuItem* item)
{
    QString text = item->action().title.qTranslatedWithMnemonicAmpersand();
    if (text.isEmpty()) {
        text = item->translatedTitle();
    }

    //! NOTE The shortcut is only displayed (after a tab, as QMenu does for real shortcuts).
    //! Shortcuts themselves are handled centrally by the shortcuts module,
    //! registering them on the QActions as well would make them ambiguous.
    const QString shortcut = item->shortcutsTitle();
    if (!shortcut.isEmpty()) {
        text += QLatin1Char('\t') + shortcut;
    }

    return text;
}

QString toolTipText(const QString& title, const QString& shortcut)
{
    if (shortcut.isEmpty()) {
        return title;
    }
    return QStringLiteral("%1 (%2)").arg(title, shortcut);
}

void deferHandle(const ItemHandler& handler, const QString& itemId)
{
    //! NOTE Same as Qt.callLater in the QML menus: let the menu close first
    QTimer::singleShot(0, [handler, itemId]() { handler(itemId); });
}
}

QIcon mu::appshell::iconForCode(ui::IconCode::Code code)
{
    if (code == ui::IconCode::Code::NONE) {
        return QIcon();
    }
    return GlyphIconEngine::icon(iconFontFamily(), static_cast<char16_t>(code));
}

void mu::appshell::populateMenu(QMenu* menu, const MenuItemList& items, const ItemHandler& handler)
{
    menu->clear();

    for (const MenuItem* item : items) {
        if (isSeparator(item)) {
            menu->addSeparator();
            continue;
        }

        if (!item->subitems().isEmpty()) {
            QMenu* sub = menu->addMenu(item->action().title.qTranslatedWithMnemonicAmpersand());
            sub->setEnabled(item->state().enabled);
            sub->setIcon(iconForCode(item->action().iconCode));

            //! NOTE Keep a copy of the subitems list: it is owned by the model and
            //! may be replaced, but MenuItem objects stay alive until the model reloads
            QPointer<const MenuItem> itemPtr(item);
            QObject::connect(sub, &QMenu::aboutToShow, sub, [sub, itemPtr, handler]() {
                if (itemPtr) {
                    populateMenu(sub, itemPtr->subitems(), handler);
                }
            });
            // Fill once so that keyboard navigation and mnemonics work before first show
            populateMenu(sub, item->subitems(), handler);
            continue;
        }

        QAction* action = menu->addAction(menuText(item));
        action->setEnabled(item->state().enabled);
        action->setCheckable(isCheckable(item) || item->selectable());
        action->setChecked(item->state().checked || item->selected());
        action->setIcon(iconForCode(item->action().iconCode));
        action->setIconVisibleInMenu(!action->isCheckable());

        const QString description = item->action().description.qTranslated();
        if (!description.isEmpty()) {
            action->setStatusTip(description);
        }

        const QString itemId = item->id();
        QObject::connect(action, &QAction::triggered, menu, [handler, itemId]() {
            deferHandle(handler, itemId);
        });
    }
}

// ---------------------------------------------------------------------------
// MenuBarBinding
// ---------------------------------------------------------------------------

MenuBarBinding::MenuBarBinding(QMenuBar* menuBar, AbstractMenuModel* model, QObject* parent)
    : QObject(parent), m_menuBar(menuBar), m_model(model)
{
    connect(m_model, &AbstractMenuModel::itemsChanged, this, &MenuBarBinding::rebuild);
    rebuild();
}

void MenuBarBinding::rebuild()
{
    if (!m_menuBar) {
        return;
    }

    m_menuBar->clear();

    ItemHandler handler = [model = QPointer<AbstractMenuModel>(m_model)](const QString& itemId) {
        if (model) {
            model->handleMenuItem(itemId);
        }
    };

    for (const MenuItem* topItem : m_model->items()) {
        if (!topItem) {
            continue;
        }

        QMenu* menu = m_menuBar->addMenu(topItem->action().title.qTranslatedWithMnemonicAmpersand());
        menu->setEnabled(topItem->state().enabled);

        QPointer<const MenuItem> itemPtr(topItem);
        connect(menu, &QMenu::aboutToShow, menu, [menu, itemPtr, handler]() {
            if (itemPtr) {
                populateMenu(menu, itemPtr->subitems(), handler);
            }
        });

        populateMenu(menu, topItem->subitems(), handler);
    }
}

// ---------------------------------------------------------------------------
// ToolBarBinding
// ---------------------------------------------------------------------------

ToolBarBinding::ToolBarBinding(QToolBar* toolBar, AbstractMenuModel* model, QObject* parent)
    : QObject(parent), m_toolBar(toolBar), m_model(model)
{
    connect(m_model, &AbstractMenuModel::itemsChanged, this, &ToolBarBinding::rebuild);
    connect(m_model, &AbstractMenuModel::itemChanged, this, [this](MenuItem* item) {
        if (QAction* action = m_actions.value(item)) {
            updateAction(action, item);
        }
    });

    rebuild();
}

void ToolBarBinding::setEnabledCondition(std::function<bool()> cond)
{
    m_enabledCondition = std::move(cond);
    updateEnabled();
}

void ToolBarBinding::updateEnabled()
{
    for (auto it = m_actions.cbegin(); it != m_actions.cend(); ++it) {
        updateAction(it.value(), it.key());
    }
}

void ToolBarBinding::handle(const QString& itemId)
{
    if (m_model) {
        m_model->handleMenuItem(itemId);
    }
}

void ToolBarBinding::rebuild()
{
    if (!m_toolBar) {
        return;
    }

    m_toolBar->clear();
    m_actions.clear();

    ItemHandler handler = [this](const QString& itemId) { handle(itemId); };

    QString prevSection;
    bool first = true;

    for (const MenuItem* item : m_model->items()) {
        if (!item) {
            continue;
        }

        if (!first && item->section() != prevSection) {
            m_toolBar->addSeparator();
        }
        first = false;
        prevSection = item->section();

        QAction* action = new QAction(m_toolBar);
        m_actions.insert(item, action);

        const QString itemId = item->id();

        if (!item->subitems().isEmpty()) {
            auto* menu = new QMenu(m_toolBar);
            QPointer<const MenuItem> itemPtr(item);
            connect(menu, &QMenu::aboutToShow, menu, [menu, itemPtr, handler]() {
                if (itemPtr) {
                    populateMenu(menu, itemPtr->subitems(), handler);
                }
            });
            action->setMenu(menu);
            m_toolBar->addAction(action);

            if (auto* button = qobject_cast<QToolButton*>(m_toolBar->widgetForAction(action))) {
                button->setPopupMode(QToolButton::InstantPopup);
            }
        } else {
            connect(action, &QAction::triggered, this, [handler, itemId]() {
                deferHandle(handler, itemId);
            });
            m_toolBar->addAction(action);
        }

        updateAction(action, item);
    }
}

void ToolBarBinding::updateAction(QAction* action, const MenuItem* item)
{
    const ui::UiAction& uiAction = item->action();

    QIcon icon = iconForCode(uiAction.iconCode);
    action->setIcon(icon);
    action->setText(item->translatedTitle());
    action->setToolTip(toolTipText(item->translatedTitle(), item->shortcutsTitle()));
    action->setStatusTip(uiAction.description.qTranslated());

    const bool hasMenu = !item->subitems().isEmpty();
    action->setCheckable(!hasMenu && isCheckable(item));
    action->setChecked(item->state().checked);

    bool enabled = item->state().enabled || hasMenu;
    if (m_enabledCondition) {
        enabled = enabled && m_enabledCondition();
    }
    action->setEnabled(enabled);
}

// ---------------------------------------------------------------------------
// ActionCodesToolBarBinding
// ---------------------------------------------------------------------------

ActionCodesToolBarBinding::ActionCodesToolBarBinding(const modularity::ContextPtr& ctx, QToolBar* toolBar,
                                                     const std::vector<actions::ActionCode>& codes, QObject* parent)
    : QObject(parent), muse::Contextable(ctx), m_toolBar(toolBar)
{
    for (const actions::ActionCode& code : codes) {
        if (code.empty()) {
            m_toolBar->addSeparator();
            continue;
        }

        QAction* action = m_toolBar->addAction(QString());
        m_actions[code] = action;

        connect(action, &QAction::triggered, this, [this, code]() {
            QTimer::singleShot(0, this, [this, code]() { dispatcher()->dispatch(code); });
        });

        updateAction(code);
    }

    uiActionsRegister()->actionStateChanged().onReceive(this, [this](const actions::ActionCodeList& codes) {
        updateStates(codes);
    });

    uiActionsRegister()->actionsChanged().onReceive(this, [this](const ui::UiActionList&) {
        for (const auto& pair : m_actions) {
            updateAction(pair.first);
        }
    });

    shortcutsRegister()->shortcutsChanged().onNotify(this, [this]() {
        for (const auto& pair : m_actions) {
            updateAction(pair.first);
        }
    });
}

void ActionCodesToolBarBinding::updateStates(const actions::ActionCodeList& codes)
{
    for (const actions::ActionCode& code : codes) {
        auto it = m_actions.find(code);
        if (it == m_actions.end()) {
            continue;
        }

        const ui::UiActionState state = uiActionsRegister()->actionState(code);
        it->second->setEnabled(state.enabled);
        it->second->setChecked(state.checked);
    }
}

void ActionCodesToolBarBinding::updateAction(const actions::ActionCode& code)
{
    QAction* action = m_actions.at(code);
    const ui::UiAction& uiAction = uiActionsRegister()->action(code);
    const ui::UiActionState state = uiActionsRegister()->actionState(code);

    const QString title = uiAction.title.qTranslatedWithoutMnemonic();

    QString shortcut;
    const shortcuts::Shortcut& sc = shortcutsRegister()->shortcut(code);
    if (!sc.sequences.empty()) {
        shortcut = shortcuts::sequencesToNativeText(sc.sequences);
    }

    action->setText(title);
    action->setIcon(iconForCode(uiAction.iconCode));
    action->setToolTip(toolTipText(title, shortcut));
    action->setStatusTip(uiAction.description.qTranslated());
    action->setCheckable(uiAction.checkable == ui::Checkable::Yes);
    action->setEnabled(state.enabled);
    action->setChecked(state.checked);
}

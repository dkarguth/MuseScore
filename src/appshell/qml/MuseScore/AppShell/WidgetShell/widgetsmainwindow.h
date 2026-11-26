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

#include <QMainWindow>
#include <QHash>
#include <QPointer>
#include <QVariantMap>

#include "async/asyncable.h"
#include "async/channel.h"
#include "actions/actionable.h"
#include "actions/iactionsdispatcher.h"
#include "modularity/ioc.h"

#include "dockwindow/idockwindow.h"
#include "dockwindow/idockwindowprovider.h"

class QDockWidget;
class QQmlEngine;
class QQuickWidget;
class QStackedWidget;
class QToolBar;

namespace muse::ui {
class MainWindowBridge;
}

namespace muse::uicomponents {
class AbstractMenuModel;
}

namespace mu::appshell {
class AppMenuModel;
class MainWindowTitleProvider;
class NotationPageModel;
class MenuBarBinding;
class ToolBarBinding;

//! Main window of the classic (Qt Widgets) shell:
//! real QMenuBar, QToolBars and QDockWidgets that follow the platform's Qt style,
//! with the existing QML views (score, palettes, properties, ...) embedded via QQuickWidget.
//!
//! It implements IDockWindow, so the existing "toggle panel" actions and
//! NotationPageModel work unchanged.
class WidgetsMainWindow : public QMainWindow, public muse::dock::IDockWindow, public muse::Contextable,
    public muse::async::Asyncable, public muse::actions::Actionable
{
    Q_OBJECT

    muse::ContextInject<muse::dock::IDockWindowProvider> dockWindowProvider = { this };
    muse::ContextInject<muse::actions::IActionsDispatcher> dispatcher = { this };

public:
    WidgetsMainWindow(const muse::modularity::ContextPtr& ctx, QQmlEngine* engine);
    ~WidgetsMainWindow() override;

    // IDockWindow
    bool isDockOpen(const QString& dockName) const override;
    void setDockOpen(const QString& dockName, bool open) override;
    void toggleDock(const QString& dockName) override;
    muse::async::Channel<QStringList> docksOpenStatusChanged() const override;
    bool isDockFloating(const QString& dockName) const override;
    void toggleDockFloating(const QString& dockName) override;
    void restoreDefaultLayout() override;

private slots:
    void onPageRequestedSlot(const QVariant& uri, const QVariant& params);

private:
    enum class Page {
        Home,
        Notation
    };

    QQuickWidget* createQuickWidget(const QString& typeName, const QVariantMap& initialProperties, QWidget* parent);
    template<typename T>
    T* adoptQmlObject(T* obj);

    void setupBridge();
    void setupCentral();
    void setupMenuBar();
    void setupToolBars();
    void setupDocks();
    void setupActions();

    QToolBar* addNamedToolBar(const QString& name, const QString& title, Qt::ToolBarArea area);
    QDockWidget* addPanel(const QString& name, const QString& title, Qt::DockWidgetArea area, bool openByDefault);
    void registerDock(const QString& name, QWidget* widget, QAction* toggleAction);

    void onPageRequested(const QString& uri);
    void setCurrentPage(Page page);

    QWidget* dockWidget(const QString& dockName) const;

    QQmlEngine* m_engine = nullptr;

    muse::ui::MainWindowBridge* m_bridge = nullptr;
    MainWindowTitleProvider* m_titleProvider = nullptr;
    NotationPageModel* m_pageModel = nullptr;
    AppMenuModel* m_menuModel = nullptr;
    muse::uicomponents::AbstractMenuModel* m_noteInputModel = nullptr;

    QStackedWidget* m_central = nullptr;
    QQuickWidget* m_notationHost = nullptr;
    QQuickWidget* m_homeHost = nullptr;

    struct DockInfo {
        QPointer<QWidget> widget;
        QPointer<QAction> toggleAction;
    };
    QHash<QString, DockInfo> m_docks;

    //! Which docks were open when switching to the home page (restored when returning)
    QStringList m_docksOpenBeforeHome;
    Page m_currentPage = Page::Notation;

    QByteArray m_defaultState;

    muse::async::Channel<QStringList> m_docksOpenStatusChanged;
};
}

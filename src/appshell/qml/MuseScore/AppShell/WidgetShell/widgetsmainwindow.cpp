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
#include "widgetsmainwindow.h"

#include <QAction>
#include <QDockWidget>
#include <QMenuBar>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWidget>
#include <QStackedWidget>
#include <QStatusBar>
#include <QToolBar>
#include <QWindow>

#include "translation.h"

#include "ui/view/mainwindowbridge.h"

#include "appshell/appshelltypes.h"
#include "appshell/internal/applicationuiactions.h"

#include "../appmenumodel.h"
#include "../mainwindowtitleprovider.h"
#include "../notationpagemodel.h"

#include "notationscene/qml/MuseScore/NotationScene/noteinputbarmodel.h"

#include "classiccolorsdialog.h"
#include "menumodelbinding.h"

#include "log.h"

using namespace mu::appshell;
using namespace muse;

static const QString STANDARD_TOOLBAR_NAME("standardToolBar");
static const QString QML_MODULE("MuseScore.AppShell");

WidgetsMainWindow::WidgetsMainWindow(const modularity::ContextPtr& ctx, QQmlEngine* engine)
    : QMainWindow(nullptr), muse::Contextable(ctx), m_engine(engine)
{
    setObjectName("WidgetsMainWindow");
    setDockOptions(QMainWindow::AnimatedDocks | QMainWindow::AllowNestedDocks | QMainWindow::AllowTabbedDocks
                   | QMainWindow::GroupedDragging);
    setDocumentMode(false);
    resize(1150, 800);

    setupBridge();
    setupCentral();
    setupMenuBar();
    setupToolBars();
    setupDocks();
    setupActions();

    statusBar()->setSizeGripEnabled(true);

    m_defaultState = saveState();

    dockWindowProvider()->init(this);

    //! NOTE Registers the panel toggle actions (toggle-palettes, ...), which call back into IDockWindow
    m_pageModel->init();
}

WidgetsMainWindow::~WidgetsMainWindow()
{
    dockWindowProvider()->deinit();
}

template<typename T>
T* WidgetsMainWindow::adoptQmlObject(T* obj)
{
    //! NOTE These classes are normally created from QML and look up the IoC context
    //! through their QQmlContext, so give them one
    QQmlEngine::setContextForObject(obj, m_engine->rootContext());
    return obj;
}

QQuickWidget* WidgetsMainWindow::createQuickWidget(const QString& typeName, const QVariantMap& initialProperties, QWidget* parent)
{
    auto* widget = new QQuickWidget(m_engine, parent);
    widget->setResizeMode(QQuickWidget::SizeRootObjectToView);
    widget->setFocusPolicy(Qt::StrongFocus);

    if (!initialProperties.isEmpty()) {
        widget->setInitialProperties(initialProperties);
    }

    widget->loadFromModule(QML_MODULE, typeName);

    if (widget->status() == QQuickWidget::Error) {
        for (const QQmlError& err : widget->errors()) {
            LOGE() << typeName << ": " << err.toString();
        }
    }

    return widget;
}

void WidgetsMainWindow::setupBridge()
{
    // Creates the native window, so that the QWindow can be handed to the rest of the app
    winId();

    m_bridge = adoptQmlObject(new ui::MainWindowBridge(this));
    m_bridge->setProperty("window", QVariant::fromValue(windowHandle()));

    m_titleProvider = adoptQmlObject(new MainWindowTitleProvider(this));

    connect(m_titleProvider, &MainWindowTitleProvider::titleChanged, this, [this](const QString& title) {
        setWindowTitle(title);
    });
    connect(m_titleProvider, &MainWindowTitleProvider::filePathChanged, this, [this](const QString& filePath) {
        m_bridge->setProperty("filePath", filePath);
    });

    m_titleProvider->load();
    setWindowTitle(m_titleProvider->title());
}

void WidgetsMainWindow::setupCentral()
{
    m_central = new QStackedWidget(this);
    setCentralWidget(m_central);

    m_notationHost = createQuickWidget("WidgetShellNotationHost", {}, m_central);
    m_central->addWidget(m_notationHost);

    if (QQuickItem* root = m_notationHost->rootObject()) {
        //! NOTE The signal is declared in QML (WidgetShellNotationHost.qml)
        connect(root, SIGNAL(pageRequested(QVariant,QVariant)), this, SLOT(onPageRequestedSlot(QVariant,QVariant)));
    }

    m_pageModel = adoptQmlObject(new NotationPageModel(this));
}

void WidgetsMainWindow::setupMenuBar()
{
    m_menuModel = adoptQmlObject(new AppMenuModel(this));
    m_menuModel->load();

    new MenuBarBinding(menuBar(), m_menuModel, this);
}

QToolBar* WidgetsMainWindow::addNamedToolBar(const QString& name, const QString& title, Qt::ToolBarArea area)
{
    QToolBar* toolBar = new QToolBar(title, this);
    toolBar->setObjectName(name);
    toolBar->setIconSize(QSize(16, 16));
    toolBar->setToolButtonStyle(Qt::ToolButtonIconOnly);
    addToolBar(area, toolBar);

    registerDock(name, toolBar, toolBar->toggleViewAction());

    return toolBar;
}

void WidgetsMainWindow::setupToolBars()
{
    QToolBar* standard = addNamedToolBar(STANDARD_TOOLBAR_NAME, qtrc("appshell", "Standard"), Qt::TopToolBarArea);
    new ActionCodesToolBarBinding(iocContext(), standard, {
        "file-new", "file-open", "file-save", "",
        "print", "",
        "action://cut", "action://copy", "action://paste", "",
        "action://undo", "action://redo", "",
        "zoomin", "zoomout"
    }, this);

    QToolBar* playback = addNamedToolBar(PLAYBACK_TOOLBAR_NAME, qtrc("appshell", "Playback controls"), Qt::TopToolBarArea);
    new ActionCodesToolBarBinding(iocContext(), playback, {
        "rewind", "play", "loop", "", "metronome"
    }, this);

    addToolBarBreak(Qt::TopToolBarArea);

    QToolBar* noteInput = addNamedToolBar(NOTE_INPUT_BAR_NAME, qtrc("appshell", "Note input"), Qt::TopToolBarArea);

    auto* noteInputModel = adoptQmlObject(new notation::NoteInputBarModel(this));
    //! NOTE The model initializes itself in classBegin() when created from QML
    static_cast<QQmlParserStatus*>(noteInputModel)->classBegin();
    m_noteInputModel = noteInputModel;

    auto* binding = new ToolBarBinding(noteInput, noteInputModel, this);
    QPointer<notation::NoteInputBarModel> modelPtr(noteInputModel);
    binding->setEnabledCondition([modelPtr]() { return modelPtr && modelPtr->isInputAllowed(); });
    connect(noteInputModel, &notation::NoteInputBarModel::isInputAllowedChanged, binding, &ToolBarBinding::updateEnabled);
}

QDockWidget* WidgetsMainWindow::addPanel(const QString& name, const QString& title, Qt::DockWidgetArea area, bool openByDefault)
{
    QDockWidget* dock = new QDockWidget(title, this);
    dock->setObjectName(name);
    dock->setFeatures(QDockWidget::DockWidgetClosable | QDockWidget::DockWidgetMovable | QDockWidget::DockWidgetFloatable);

    //! NOTE The QML content is created the first time the dock becomes visible (like the QML shell does),
    //! and it is made invisible whenever the dock is hidden or is a background tab:
    //! some panels (e.g. Timeline) redraw on a timer for as long as they are visible
    auto* placeholder = new QWidget(dock);
    placeholder->setMinimumSize(200, 100);
    dock->setWidget(placeholder);

    connect(dock, &QDockWidget::visibilityChanged, this, [this, dock, name](bool visible) {
        auto* content = qobject_cast<QQuickWidget*>(dock->widget());

        if (visible && !content) {
            QVariantMap props;
            props["panelName"] = name;
            if (QQuickItem* root = m_notationHost->rootObject()) {
                props["notationView"] = root->property("paintView");
            }

            content = createQuickWidget("WidgetShellPanelHost", props, dock);
            content->setMinimumSize(200, 100);

            QWidget* old = dock->widget();
            dock->setWidget(content);
            delete old;
        }

        if (content && content->rootObject()) {
            content->rootObject()->setVisible(visible);
        }
    });

    addDockWidget(area, dock);
    dock->setVisible(openByDefault);

    registerDock(name, dock, dock->toggleViewAction());

    return dock;
}

void WidgetsMainWindow::setupDocks()
{
    QDockWidget* palettes = addPanel(PALETTES_PANEL_NAME, qtrc("appshell", "Palettes"), Qt::LeftDockWidgetArea, true);
    QDockWidget* layout = addPanel(LAYOUT_PANEL_NAME, qtrc("appshell", "Layout"), Qt::LeftDockWidgetArea, true);
    QDockWidget* inspector = addPanel(INSPECTOR_PANEL_NAME, qtrc("appshell", "Properties"), Qt::RightDockWidgetArea, true);
    QDockWidget* selectionFilter = addPanel(SELECTION_FILTERS_PANEL_NAME, qtrc("appshell", "Selection filter"),
                                            Qt::RightDockWidgetArea, false);
    QDockWidget* undoHistory = addPanel(UNDO_HISTORY_PANEL_NAME, qtrc("appshell", "History"), Qt::RightDockWidgetArea, false);

    tabifyDockWidget(palettes, layout);
    palettes->raise();

    tabifyDockWidget(inspector, selectionFilter);
    tabifyDockWidget(inspector, undoHistory);
    inspector->raise();

    QDockWidget* mixer = addPanel(MIXER_PANEL_NAME, qtrc("appshell", "Mixer"), Qt::BottomDockWidgetArea, false);
    QDockWidget* piano = addPanel(PIANO_KEYBOARD_PANEL_NAME, qtrc("appshell", "Piano keyboard"), Qt::BottomDockWidgetArea, false);
    QDockWidget* timeline = addPanel(TIMELINE_PANEL_NAME, qtrc("appshell", "Timeline"), Qt::BottomDockWidgetArea, false);
    tabifyDockWidget(mixer, piano);
    tabifyDockWidget(mixer, timeline);

    resizeDocks({ palettes, inspector }, { 260, 300 }, Qt::Horizontal);
}

void WidgetsMainWindow::setupActions()
{
    dispatcher()->reg(this, "classic-customize-colors", [this]() {
        ClassicColorsDialog dialog(iocContext(), this);
        dialog.exec();
    });
}

void WidgetsMainWindow::registerDock(const QString& name, QWidget* widget, QAction* toggleAction)
{
    m_docks.insert(name, DockInfo { widget, toggleAction });

    connect(toggleAction, &QAction::toggled, this, [this, name]() {
        m_docksOpenStatusChanged.send({ name });
    });
}

QWidget* WidgetsMainWindow::dockWidget(const QString& dockName) const
{
    auto it = m_docks.constFind(dockName);
    return it != m_docks.cend() ? it->widget.data() : nullptr;
}

bool WidgetsMainWindow::isDockOpen(const QString& dockName) const
{
    auto it = m_docks.constFind(dockName);
    if (it == m_docks.cend() || !it->widget) {
        return false;
    }

    //! NOTE A tabified dock that is not the current tab is "open" but not visible
    return !it->widget->isHidden();
}

void WidgetsMainWindow::setDockOpen(const QString& dockName, bool open)
{
    QWidget* widget = dockWidget(dockName);
    if (!widget) {
        LOGW() << "Unknown dock: " << dockName;
        return;
    }

    widget->setVisible(open);

    if (open) {
        if (auto* dock = qobject_cast<QDockWidget*>(widget)) {
            dock->raise();
        }
    }
}

void WidgetsMainWindow::toggleDock(const QString& dockName)
{
    setDockOpen(dockName, !isDockOpen(dockName));
}

async::Channel<QStringList> WidgetsMainWindow::docksOpenStatusChanged() const
{
    return m_docksOpenStatusChanged;
}

bool WidgetsMainWindow::isDockFloating(const QString& dockName) const
{
    QWidget* widget = dockWidget(dockName);
    if (auto* dock = qobject_cast<QDockWidget*>(widget)) {
        return dock->isFloating();
    }
    if (auto* toolBar = qobject_cast<QToolBar*>(widget)) {
        return toolBar->isFloating();
    }
    return false;
}

void WidgetsMainWindow::toggleDockFloating(const QString& dockName)
{
    if (auto* dock = qobject_cast<QDockWidget*>(dockWidget(dockName))) {
        dock->setFloating(!dock->isFloating());
    }
}

void WidgetsMainWindow::restoreDefaultLayout()
{
    restoreState(m_defaultState);
}

void WidgetsMainWindow::onPageRequestedSlot(const QVariant& uri, const QVariant&)
{
    onPageRequested(uri.toString());
}

void WidgetsMainWindow::onPageRequested(const QString& uri)
{
    if (uri.startsWith("musescore://home")) {
        setCurrentPage(Page::Home);
    } else {
        //! TODO musescore://publish, musescore://devtools
        setCurrentPage(Page::Notation);
    }

    if (QQuickItem* root = m_notationHost->rootObject()) {
        QMetaObject::invokeMethod(root, "onPageOpened");
    }
}

void WidgetsMainWindow::setCurrentPage(Page page)
{
    if (page == Page::Home) {
        if (!m_homeHost) {
            m_homeHost = createQuickWidget("WidgetShellHomeHost", {}, m_central);
            m_central->addWidget(m_homeHost);
        }

        if (m_currentPage != Page::Home) {
            //! Like the start page of classic applications: no score, so no score tools
            m_docksOpenBeforeHome.clear();
            for (auto it = m_docks.cbegin(); it != m_docks.cend(); ++it) {
                if (it->widget && !it->widget->isHidden() && it.key() != STANDARD_TOOLBAR_NAME) {
                    m_docksOpenBeforeHome << it.key();
                    it->widget->hide();
                }
            }
        }

        m_central->setCurrentWidget(m_homeHost);
    } else {
        if (m_currentPage == Page::Home) {
            for (const QString& name : std::as_const(m_docksOpenBeforeHome)) {
                setDockOpen(name, true);
            }
            m_docksOpenBeforeHome.clear();
        }

        m_central->setCurrentWidget(m_notationHost);
        m_notationHost->setFocus();
    }

    m_currentPage = page;
}

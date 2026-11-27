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

//! hymn_viewer_wx [score.mscz] [--substitute "Missing Family=Installed Family"]... [--colors 256]
//!
//! Score viewer with a first editing proof (select a note, Up/Down arrows change
//! its pitch, undo/redo, save): MuseScore's engraving engine (no Qt) laid out and
//! rendered by noqt::Document, shown in a wxWidgets window.
//!
//! Written against the API common to wxWidgets 2.8 and 3.x, so the same code
//! builds for Windows 2000 (wx 2.8) and current systems (wx 3.2).

#include <wx/wx.h>
#include <wx/artprov.h>
#include <wx/filename.h>
#include <wx/stdpaths.h>

#include <algorithm>
#include <cmath>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "../noqtengine.h"
#include "../palette.h"

namespace {
std::string toUtf8(const wxString& s)
{
    const wxCharBuffer b = s.mb_str(wxConvUTF8);
    return b.data() ? std::string(b.data()) : std::string();
}

wxString fromUtf8(const std::string& s)
{
    return wxString(s.c_str(), wxConvUTF8);
}

const double ZOOM_STEPS[] = { 0.25, 0.5, 0.75, 1.0, 1.25, 1.5, 2.0, 3.0, 4.0 };
const size_t ZOOM_STEP_COUNT = sizeof(ZOOM_STEPS) / sizeof(ZOOM_STEPS[0]);
const double MIN_ZOOM = 0.1;
const double MAX_ZOOM = 8.0;

// Layout of the page stack, in pixels
const int MARGIN = 16;
const int PAGE_GAP = 16;
const int SHADOW = 4;

enum {
    ID_ZOOM_IN = wxID_HIGHEST + 1,
    ID_ZOOM_OUT,
    ID_ZOOM_100,
    ID_FIT_WIDTH,
    ID_FIT_PAGE,
    ID_ZOOM_COMBO,
    ID_PITCH_UP,
    ID_PITCH_DOWN,
};

// Selection outline (MuseScore's voice 1 blue)
const wxColour SELECTION_COLOUR(0, 101, 191);

const wxString APP_NAME = wxT("Hymn Viewer");

// --colors 256: treat the screen as a 256-colour (palette) display
bool g_forcePaletteMode = false;

wxString defaultScoresDir()
{
    const wxString home = wxGetHomeDir();
    const wxString candidates[] = {
        home + wxT("/Documents/MuseScore4Development/Scores"),
        home + wxT("/Documents/MuseScore4/Scores"),
    };
    for (const wxString& dir : candidates) {
        if (wxDirExists(dir)) {
            return dir;
        }
    }
    return wxStandardPaths::Get().GetDocumentsDir();
}
}

// --- ScoreCanvas: the pages, stacked vertically on the workspace background ---

class ScoreCanvas : public wxScrolledWindow
{
public:
    enum class Fit {
        None,
        Width,
        Page,
    };

    explicit ScoreCanvas(wxWindow* parent)
        : wxScrolledWindow(parent, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxHSCROLL | wxVSCROLL | wxSUNKEN_BORDER)
    {
        SetBackgroundStyle(wxBG_STYLE_CUSTOM);
        SetScrollRate(16, 16);
        wxScreenDC dc;
        m_screenDpi = dc.GetPPI().y > 0 ? dc.GetPPI().y : 96;
    }

    std::function<void()> onViewChanged;

    //! After an edit: pages are rendered again (their number may have changed); the view stays put
    void documentChanged()
    {
        m_cache.clear();
        if (m_doc) {
            m_cache.resize(m_doc->pageCount());
        }
        updateLayout();
        Refresh();
        notify();
    }

    void setDocument(noqt::Document* doc)
    {
        m_doc = doc;
        m_cache.clear();
        if (doc) {
            m_cache.resize(doc->pageCount());
        }
        applyFit();
        updateLayout();
        Scroll(0, 0);
        Refresh();
        notify();
    }

    double zoom() const { return m_zoom; }
    Fit fit() const { return m_fit; }

    void setZoom(double zoom, Fit fit = Fit::None)
    {
        m_fit = fit;
        if (fit != Fit::None) {
            applyFit();
        } else {
            changeZoom(zoom);
        }
        notify();
    }

    //! The page under the middle of the view
    int visiblePage() const
    {
        if (m_pageRects.empty()) {
            return -1;
        }
        int x, y;
        CalcUnscrolledPosition(0, GetClientSize().y / 2, &x, &y);
        for (size_t i = 0; i < m_pageRects.size(); ++i) {
            if (y < m_pageRects[i].GetBottom() + PAGE_GAP) {
                return static_cast<int>(i);
            }
        }
        return static_cast<int>(m_pageRects.size()) - 1;
    }

private:
    double pixelsPerUnit() const { return m_zoom * m_screenDpi / noqt::UNITS_PER_INCH; }

    void notify()
    {
        if (onViewChanged) {
            onViewChanged();
        }
    }

    void changeZoom(double zoom)
    {
        zoom = std::max(MIN_ZOOM, std::min(MAX_ZOOM, zoom));
        if (std::fabs(zoom - m_zoom) < 1e-6) {
            return;
        }

        // keep the point in the middle of the view where it is
        const wxSize cs = GetClientSize();
        int cx, cy;
        CalcUnscrolledPosition(cs.x / 2, cs.y / 2, &cx, &cy);
        const double ratio = zoom / m_zoom;

        m_zoom = zoom;
        for (wxBitmap& b : m_cache) {
            b = wxBitmap();
        }
        updateLayout();

        int ux, uy;
        GetScrollPixelsPerUnit(&ux, &uy);
        const int nx = static_cast<int>(cx * ratio) - cs.x / 2;
        const int ny = static_cast<int>(cy * ratio) - cs.y / 2;
        Scroll(ux > 0 ? std::max(0, nx) / ux : 0, uy > 0 ? std::max(0, ny) / uy : 0);
        Refresh();
    }

    void applyFit()
    {
        if (!m_doc || m_doc->pageCount() == 0 || m_fit == Fit::None) {
            return;
        }
        double maxW = 0.0;
        double maxH = 0.0;
        for (size_t i = 0; i < m_doc->pageCount(); ++i) {
            const noqt::PageInfo p = m_doc->page(i);
            maxW = std::max(maxW, p.width);
            maxH = std::max(maxH, p.height);
        }
        const wxSize cs = GetClientSize();
        const double unitPx = m_screenDpi / noqt::UNITS_PER_INCH; // pixels per unit at 100%
        double z = (cs.x - 2 * MARGIN - SHADOW) / (maxW * unitPx);
        if (m_fit == Fit::Page) {
            z = std::min(z, (cs.y - 2 * MARGIN - SHADOW) / (maxH * unitPx));
        }
        changeZoom(z);
    }

    void updateLayout()
    {
        m_pageRects.clear();
        if (!m_doc) {
            SetVirtualSize(0, 0);
            return;
        }
        const double s = pixelsPerUnit();
        int maxW = 0;
        for (size_t i = 0; i < m_doc->pageCount(); ++i) {
            const noqt::PageInfo p = m_doc->page(i);
            const int w = static_cast<int>(std::ceil(p.width * s));
            const int h = static_cast<int>(std::ceil(p.height * s));
            m_pageRects.push_back(wxRect(0, 0, w, h));
            maxW = std::max(maxW, w);
        }
        const int virtW = maxW + 2 * MARGIN + SHADOW;
        const int areaW = std::max(virtW, GetClientSize().x);
        int y = MARGIN;
        for (wxRect& r : m_pageRects) {
            r.x = std::max(MARGIN, (areaW - r.width) / 2);
            r.y = y;
            y += r.height + PAGE_GAP;
        }
        SetVirtualSize(virtW, y - PAGE_GAP + MARGIN + SHADOW);
    }

    const wxBitmap& pageBitmap(size_t i)
    {
        if (!m_cache[i].IsOk()) {
            wxBusyCursor busy;
            const wxRect& r = m_pageRects[i];
            wxImage img(r.width, r.height, false);
            RenderStats stats;
            m_doc->renderRgb(i, pixelsPerUnit(), 0.0, 0.0, img.GetData(), r.width, r.height, r.width * 3, stats);
            if (m_paletteMode) {
                noqt::reduceToStaticPalette(img.GetData(), r.width, r.height, r.width * 3);
            }
            m_cache[i] = wxBitmap(img);
        }
        return m_cache[i];
    }

    void OnPaint(wxPaintEvent&)
    {
        wxPaintDC dc(this);
        DoPrepareDC(dc);

        dc.SetBackground(wxBrush(wxSystemSettings::GetColour(wxSYS_COLOUR_APPWORKSPACE)));
        dc.Clear();
        if (!m_doc) {
            return;
        }

        // The colour depth can change while running (Display Properties)
        const bool paletteMode = g_forcePaletteMode || wxDisplayDepth() <= 8;
        if (paletteMode != m_paletteMode) {
            m_paletteMode = paletteMode;
            for (wxBitmap& b : m_cache) {
                b = wxBitmap();
            }
        }

        int vx, vy;
        CalcUnscrolledPosition(0, 0, &vx, &vy);
        const wxRect visible(vx, vy, GetClientSize().x, GetClientSize().y);

        for (size_t i = 0; i < m_pageRects.size(); ++i) {
            const wxRect& r = m_pageRects[i];
            if (!wxRect(r.x - 1, r.y - 1, r.width + SHADOW + 2, r.height + SHADOW + 2).Intersects(visible)) {
                continue;
            }
            dc.SetPen(*wxTRANSPARENT_PEN);
            dc.SetBrush(wxBrush(wxSystemSettings::GetColour(wxSYS_COLOUR_3DDKSHADOW)));
            dc.DrawRectangle(r.x + SHADOW, r.y + SHADOW, r.width, r.height);
            dc.DrawBitmap(pageBitmap(i), r.x, r.y, false);
            dc.SetPen(*wxBLACK_PEN);
            dc.SetBrush(*wxTRANSPARENT_BRUSH);
            dc.DrawRectangle(r.x - 1, r.y - 1, r.width + 2, r.height + 2);
        }

        // Selection: an outline drawn over the page, which itself is rendered as printed
        const double s = pixelsPerUnit();
        dc.SetPen(wxPen(SELECTION_COLOUR, 2));
        dc.SetBrush(*wxTRANSPARENT_BRUSH);
        for (const noqt::PageRect& sel : m_doc->selectionRects()) {
            if (sel.page >= m_pageRects.size()) {
                continue;
            }
            const wxRect& r = m_pageRects[sel.page];
            dc.DrawRectangle(r.x + static_cast<int>(sel.x * s) - 3, r.y + static_cast<int>(sel.y * s) - 3,
                             static_cast<int>(sel.width * s) + 6, static_cast<int>(sel.height * s) + 6);
        }
    }

    void OnLeftDown(wxMouseEvent& event)
    {
        SetFocus();
        if (!m_doc) {
            return;
        }
        int x, y;
        CalcUnscrolledPosition(event.GetX(), event.GetY(), &x, &y);
        bool selected = false;
        for (size_t i = 0; i < m_pageRects.size(); ++i) {
            const wxRect& r = m_pageRects[i];
            if (r.Contains(x, y)) {
                const double s = pixelsPerUnit();
                selected = m_doc->selectAt(i, (x - r.x) / s, (y - r.y) / s);
                break;
            }
        }
        if (!selected) {
            m_doc->clearSelection();
        }
        Refresh();
        notify();
    }

    //! Keys that act on the selection; everything else scrolls as usual
    void OnKeyDown(wxKeyEvent& event)
    {
        if (!m_doc || !m_doc->hasSelection() || event.HasModifiers()) {
            event.Skip();
            return;
        }
        switch (event.GetKeyCode()) {
        case WXK_UP:
            sendCommand(ID_PITCH_UP);
            break;
        case WXK_DOWN:
            sendCommand(ID_PITCH_DOWN);
            break;
        case WXK_ESCAPE:
            m_doc->clearSelection();
            Refresh();
            notify();
            break;
        default:
            event.Skip();
            break;
        }
    }

    //! Runs a menu command in the frame, so keys and menus share one implementation
    void sendCommand(int id)
    {
        wxCommandEvent command(wxEVT_COMMAND_MENU_SELECTED, id);
        command.SetEventObject(this);
        GetParent()->GetEventHandler()->ProcessEvent(command);
    }

    void OnEraseBackground(wxEraseEvent&) {}

    void OnSize(wxSizeEvent& event)
    {
        if (m_fit != Fit::None) {
            applyFit();
        }
        updateLayout();
        Refresh();
        notify();
        event.Skip();
    }

    void OnMouseWheel(wxMouseEvent& event)
    {
        if (!event.ControlDown()) {
            event.Skip();
            return;
        }
        m_fit = Fit::None;
        changeZoom(m_zoom * (event.GetWheelRotation() > 0 ? 1.1 : 1.0 / 1.1));
        notify();
    }

    void OnScroll(wxScrollWinEvent& event)
    {
        event.Skip();
        notifyWhenIdle();
    }

    // Scroll position is updated after the event is handled
    void notifyWhenIdle()
    {
        wxWakeUpIdle();
        m_notifyOnIdle = true;
    }

    void OnIdle(wxIdleEvent& event)
    {
        if (m_notifyOnIdle) {
            m_notifyOnIdle = false;
            notify();
        }
        event.Skip();
    }

    noqt::Document* m_doc = nullptr;
    double m_zoom = 1.0;
    Fit m_fit = Fit::Width;
    int m_screenDpi = 96;
    bool m_notifyOnIdle = false;
    bool m_paletteMode = false; // pages rendered for a 256-colour display
    std::vector<wxRect> m_pageRects; // virtual (unscrolled) pixel positions
    std::vector<wxBitmap> m_cache;   // rendered pages at m_zoom

    DECLARE_EVENT_TABLE()
};

BEGIN_EVENT_TABLE(ScoreCanvas, wxScrolledWindow)
    EVT_PAINT(ScoreCanvas::OnPaint)
    EVT_ERASE_BACKGROUND(ScoreCanvas::OnEraseBackground)
    EVT_SIZE(ScoreCanvas::OnSize)
    EVT_MOUSEWHEEL(ScoreCanvas::OnMouseWheel)
    EVT_SCROLLWIN(ScoreCanvas::OnScroll)
    EVT_IDLE(ScoreCanvas::OnIdle)
    EVT_LEFT_DOWN(ScoreCanvas::OnLeftDown)
    EVT_KEY_DOWN(ScoreCanvas::OnKeyDown)
END_EVENT_TABLE()

// --- MainFrame -------------------------------------------------------------

class MainFrame : public wxFrame
{
public:
    MainFrame()
        : wxFrame(NULL, wxID_ANY, APP_NAME, wxDefaultPosition, wxSize(900, 1000))
    {
        m_lastDir = defaultScoresDir();

        wxMenu* file = new wxMenu;
        file->Append(wxID_OPEN, wxT("&Open...\tCtrl+O"), wxT("Open a score"));
        file->Append(wxID_SAVE, wxT("&Save\tCtrl+S"), wxT("Save the score"));
        file->Append(wxID_SAVEAS, wxT("Save &As...\tCtrl+Shift+S"), wxT("Save the score under a new name"));
        file->Append(wxID_CLOSE, wxT("&Close\tCtrl+W"), wxT("Close the score"));
        file->AppendSeparator();
        file->Append(wxID_EXIT, wxT("E&xit"), wxT("Quit ") + APP_NAME);

        // Zoom shortcuts go in the accelerator table below: wx 2.8 can't parse "Ctrl++" in labels
        wxMenu* view = new wxMenu;
        view->Append(ID_ZOOM_IN, wxT("Zoom &In"), wxT("Zoom in (Ctrl+=)"));
        view->Append(ID_ZOOM_OUT, wxT("Zoom &Out"), wxT("Zoom out (Ctrl+-)"));
        view->Append(ID_ZOOM_100, wxT("&Actual Size"), wxT("Zoom to 100% (Ctrl+0)"));
        view->AppendSeparator();
        view->Append(ID_FIT_WIDTH, wxT("Page &Width"), wxT("Fit the page width to the window"));
        view->Append(ID_FIT_PAGE, wxT("&Whole Page"), wxT("Fit the whole page in the window"));

        // Up/Down arrows are handled by the score view (they scroll when nothing is selected)
        wxMenu* edit = new wxMenu;
        edit->Append(wxID_UNDO, wxT("&Undo\tCtrl+Z"), wxT("Undo the last change"));
        edit->Append(wxID_REDO, wxT("&Redo\tCtrl+Y"), wxT("Redo the change undone last"));
        edit->AppendSeparator();
        edit->Append(ID_PITCH_UP, wxT("Pitch &Up"), wxT("Raise the selected note a semitone (Up arrow)"));
        edit->Append(ID_PITCH_DOWN, wxT("Pitch &Down"), wxT("Lower the selected note a semitone (Down arrow)"));

        wxMenu* help = new wxMenu;
        help->Append(wxID_ABOUT, wxT("&About ") + APP_NAME);

        wxMenuBar* bar = new wxMenuBar;
        bar->Append(file, wxT("&File"));
        bar->Append(edit, wxT("&Edit"));
        bar->Append(view, wxT("&View"));
        bar->Append(help, wxT("&Help"));
        SetMenuBar(bar);

        wxAcceleratorEntry accels[] = {
            wxAcceleratorEntry(wxACCEL_CTRL, '=', ID_ZOOM_IN),
            wxAcceleratorEntry(wxACCEL_CTRL, '+', ID_ZOOM_IN),
            wxAcceleratorEntry(wxACCEL_CTRL, WXK_NUMPAD_ADD, ID_ZOOM_IN),
            wxAcceleratorEntry(wxACCEL_CTRL, '-', ID_ZOOM_OUT),
            wxAcceleratorEntry(wxACCEL_CTRL, WXK_NUMPAD_SUBTRACT, ID_ZOOM_OUT),
            wxAcceleratorEntry(wxACCEL_CTRL, '0', ID_ZOOM_100),
        };
        SetAcceleratorTable(wxAcceleratorTable(sizeof(accels) / sizeof(accels[0]), accels));

        wxToolBar* tb = CreateToolBar(wxTB_HORIZONTAL | wxTB_FLAT);
        tb->AddTool(wxID_OPEN, wxT("Open"), wxArtProvider::GetBitmap(wxART_FILE_OPEN, wxART_TOOLBAR), wxT("Open score"));
        tb->AddTool(wxID_SAVE, wxT("Save"), wxArtProvider::GetBitmap(wxART_FILE_SAVE, wxART_TOOLBAR), wxT("Save score"));
        tb->AddSeparator();
        tb->AddTool(wxID_UNDO, wxT("Undo"), wxArtProvider::GetBitmap(wxART_UNDO, wxART_TOOLBAR), wxT("Undo"));
        tb->AddTool(wxID_REDO, wxT("Redo"), wxArtProvider::GetBitmap(wxART_REDO, wxART_TOOLBAR), wxT("Redo"));
        tb->AddSeparator();
        m_zoomCombo = new wxComboBox(tb, ID_ZOOM_COMBO, wxEmptyString, wxDefaultPosition, wxSize(110, -1),
                                     0, NULL, wxCB_DROPDOWN | wxTE_PROCESS_ENTER);
        for (size_t i = 0; i < ZOOM_STEP_COUNT; ++i) {
            m_zoomCombo->Append(wxString::Format(wxT("%d%%"), static_cast<int>(ZOOM_STEPS[i] * 100 + 0.5)));
        }
        m_zoomCombo->Append(wxT("Page Width"));
        m_zoomCombo->Append(wxT("Whole Page"));
        m_zoomCombo->SetToolTip(wxT("Zoom"));
        tb->AddControl(m_zoomCombo);
        tb->Realize();

        const int widths[] = { -1, 190, 80 };
        CreateStatusBar(3);
        SetStatusWidths(3, widths);

        m_canvas = new ScoreCanvas(this);
        m_canvas->onViewChanged = [this]() { updateStatus(); };
        updateStatus();
    }

    bool openFile(const wxString& path)
    {
        std::string error;
        std::unique_ptr<noqt::Document> doc;
        {
            wxBusyCursor busy;
            SetStatusText(wxT("Loading ") + wxFileName(path).GetFullName() + wxT("..."), 0);
            doc = noqt::Document::open(toUtf8(path), error);
        }
        if (!doc) {
            wxMessageBox(wxT("Can't open ") + path + wxT("\n\n") + fromUtf8(error), APP_NAME, wxOK | wxICON_ERROR, this);
            updateStatus();
            return false;
        }

        m_canvas->setDocument(nullptr);
        m_doc = std::move(doc);
        m_path = path;
        m_lastDir = wxFileName(path).GetPath();
        m_canvas->setDocument(m_doc.get());
        updateTitle();
        return true;
    }

private:
    void updateTitle()
    {
        if (!m_doc) {
            SetTitle(APP_NAME);
            return;
        }
        wxString title = fromUtf8(m_doc->title());
        if (title.empty()) {
            title = wxFileName(m_path).GetName();
        }
        SetTitle((m_doc->isModified() ? wxT("*") : wxT("")) + title + wxT(" - ") + APP_NAME);
    }

    //! After any change to the score
    void documentChanged()
    {
        m_canvas->documentChanged();
        updateTitle();
        updateStatus();
    }

    bool saveTo(const wxString& path)
    {
        std::string error;
        bool ok;
        {
            wxBusyCursor busy;
            ok = m_doc->save(toUtf8(path), error);
        }
        if (!ok) {
            wxMessageBox(wxT("Can't save ") + path + wxT("\n\n") + fromUtf8(error), APP_NAME, wxOK | wxICON_ERROR, this);
            return false;
        }
        m_path = path;
        m_lastDir = wxFileName(path).GetPath();
        updateTitle();
        SetStatusText(wxT("Saved ") + wxFileName(path).GetFullName(), 0);
        return true;
    }

    bool saveAs()
    {
        wxFileName name(m_path);
        name.SetExt(wxT("mscz"));
        wxFileDialog dlg(this, wxT("Save Score As"), m_lastDir, name.GetFullName(),
                         wxT("MuseScore files (*.mscz)|*.mscz"), wxFD_SAVE | wxFD_OVERWRITE_PROMPT);
        if (dlg.ShowModal() != wxID_OK) {
            return false;
        }
        wxFileName chosen(dlg.GetPath());
        if (chosen.GetExt().Lower() != wxT("mscz")) {
            chosen.SetExt(wxT("mscz"));
        }
        return saveTo(chosen.GetFullPath());
    }

    bool save()
    {
        // Only .mscz is written; an .mscx is saved under a new name
        if (m_path.empty() || wxFileName(m_path).GetExt().Lower() != wxT("mscz")) {
            return saveAs();
        }
        return saveTo(m_path);
    }

    //! Before the score is closed: false if the user cancels
    bool confirmDiscard()
    {
        if (!m_doc || !m_doc->isModified()) {
            return true;
        }
        const int answer = wxMessageBox(wxT("Save changes to ") + wxFileName(m_path).GetFullName() + wxT("?"), APP_NAME,
                                        wxYES_NO | wxCANCEL | wxICON_QUESTION, this);
        if (answer == wxYES) {
            return save();
        }
        return answer == wxNO;
    }

    void updateStatus()
    {
        if (m_doc) {
            const int page = m_canvas->visiblePage();
            wxString first = wxString::Format(wxT("Page %d of %d"), page + 1, static_cast<int>(m_doc->pageCount()));
            if (m_doc->hasSelection()) {
                first += wxT("    Selected: ") + fromUtf8(m_doc->selectionDescription());
            }
            SetStatusText(first, 0);
            SetStatusText(wxString::Format(wxT("%d measures, %d staves"), static_cast<int>(m_doc->measureCount()),
                                           static_cast<int>(m_doc->staffCount())), 1);
        } else {
            SetStatusText(wxT("Ready"), 0);
            SetStatusText(wxEmptyString, 1);
        }
        const wxString zoomText = wxString::Format(wxT("%d%%"), static_cast<int>(m_canvas->zoom() * 100 + 0.5));
        SetStatusText(zoomText, 2);
        switch (m_canvas->fit()) {
        case ScoreCanvas::Fit::Width: m_zoomCombo->SetValue(wxT("Page Width"));
            break;
        case ScoreCanvas::Fit::Page: m_zoomCombo->SetValue(wxT("Whole Page"));
            break;
        case ScoreCanvas::Fit::None: m_zoomCombo->SetValue(zoomText);
            break;
        }
    }

    void stepZoom(int dir)
    {
        const double z = m_canvas->zoom();
        double next = z;
        if (dir > 0) {
            next = ZOOM_STEPS[ZOOM_STEP_COUNT - 1];
            for (size_t i = 0; i < ZOOM_STEP_COUNT; ++i) {
                if (ZOOM_STEPS[i] > z + 1e-3) {
                    next = ZOOM_STEPS[i];
                    break;
                }
            }
        } else {
            next = ZOOM_STEPS[0];
            for (size_t i = ZOOM_STEP_COUNT; i-- > 0;) {
                if (ZOOM_STEPS[i] < z - 1e-3) {
                    next = ZOOM_STEPS[i];
                    break;
                }
            }
        }
        m_canvas->setZoom(next);
    }

    void applyZoomText(const wxString& text)
    {
        if (text == wxT("Page Width")) {
            m_canvas->setZoom(0, ScoreCanvas::Fit::Width);
            return;
        }
        if (text == wxT("Whole Page")) {
            m_canvas->setZoom(0, ScoreCanvas::Fit::Page);
            return;
        }
        wxString number = text;
        number.Replace(wxT("%"), wxEmptyString);
        double percent = 0;
        if (number.Trim().Trim(false).ToDouble(&percent) && percent > 0) {
            m_canvas->setZoom(percent / 100.0);
        } else {
            updateStatus(); // restore the current value
        }
    }

    void OnOpen(wxCommandEvent&)
    {
        if (!confirmDiscard()) {
            return;
        }
        wxFileDialog dlg(this, wxT("Open Score"), m_lastDir, wxEmptyString,
                         wxT("MuseScore files (*.mscz;*.mscx)|*.mscz;*.mscx|All files (*.*)|*.*"),
                         wxFD_OPEN | wxFD_FILE_MUST_EXIST);
        if (dlg.ShowModal() == wxID_OK) {
            openFile(dlg.GetPath());
        }
    }

    void OnCloseScore(wxCommandEvent&)
    {
        if (!confirmDiscard()) {
            return;
        }
        m_canvas->setDocument(nullptr);
        m_doc.reset();
        m_path.clear();
        updateTitle();
        updateStatus();
    }

    void OnCloseWindow(wxCloseEvent& event)
    {
        if (event.CanVeto() && !confirmDiscard()) {
            event.Veto();
            return;
        }
        Destroy();
    }

    void OnSave(wxCommandEvent&) { save(); }
    void OnSaveAs(wxCommandEvent&) { saveAs(); }

    void OnUndo(wxCommandEvent&)
    {
        if (m_doc && m_doc->undo()) {
            documentChanged();
        }
    }

    void OnRedo(wxCommandEvent&)
    {
        if (m_doc && m_doc->redo()) {
            documentChanged();
        }
    }

    void OnPitch(wxCommandEvent& event)
    {
        const noqt::EditCommand command = event.GetId() == ID_PITCH_UP ? noqt::EditCommand::PitchUp : noqt::EditCommand::PitchDown;
        if (m_doc && m_doc->apply(command)) {
            documentChanged();
        }
    }

    void OnUpdateHasScore(wxUpdateUIEvent& event) { event.Enable(m_doc != nullptr); }
    void OnUpdateUndo(wxUpdateUIEvent& event) { event.Enable(m_doc && m_doc->canUndo()); }
    void OnUpdateRedo(wxUpdateUIEvent& event) { event.Enable(m_doc && m_doc->canRedo()); }
    void OnUpdatePitch(wxUpdateUIEvent& event) { event.Enable(m_doc && m_doc->hasSelection()); }

    void OnExit(wxCommandEvent&) { Close(false); }
    void OnZoomIn(wxCommandEvent&) { stepZoom(+1); }
    void OnZoomOut(wxCommandEvent&) { stepZoom(-1); }
    void OnZoom100(wxCommandEvent&) { m_canvas->setZoom(1.0); }
    void OnFitWidth(wxCommandEvent&) { m_canvas->setZoom(0, ScoreCanvas::Fit::Width); }
    void OnFitPage(wxCommandEvent&) { m_canvas->setZoom(0, ScoreCanvas::Fit::Page); }
    void OnZoomSelected(wxCommandEvent& e) { applyZoomText(e.GetString()); m_canvas->SetFocus(); }
    void OnZoomEntered(wxCommandEvent&) { applyZoomText(m_zoomCombo->GetValue()); m_canvas->SetFocus(); }

    void OnAbout(wxCommandEvent&)
    {
        wxMessageBox(APP_NAME + wxT("\n\nMuseScore's engraving engine, without Qt.\n")
                     + wxT("Rendering: FreeType\nInterface: ") + wxString(wxVERSION_STRING),
                     wxT("About ") + APP_NAME, wxOK | wxICON_INFORMATION, this);
    }

    ScoreCanvas* m_canvas = nullptr;
    wxComboBox* m_zoomCombo = nullptr;
    std::unique_ptr<noqt::Document> m_doc;
    wxString m_path;
    wxString m_lastDir;

    DECLARE_EVENT_TABLE()
};

BEGIN_EVENT_TABLE(MainFrame, wxFrame)
    EVT_MENU(wxID_OPEN, MainFrame::OnOpen)
    EVT_MENU(wxID_SAVE, MainFrame::OnSave)
    EVT_MENU(wxID_SAVEAS, MainFrame::OnSaveAs)
    EVT_MENU(wxID_CLOSE, MainFrame::OnCloseScore)
    EVT_CLOSE(MainFrame::OnCloseWindow)
    EVT_MENU(wxID_UNDO, MainFrame::OnUndo)
    EVT_MENU(wxID_REDO, MainFrame::OnRedo)
    EVT_MENU(ID_PITCH_UP, MainFrame::OnPitch)
    EVT_MENU(ID_PITCH_DOWN, MainFrame::OnPitch)
    EVT_UPDATE_UI(wxID_SAVE, MainFrame::OnUpdateHasScore)
    EVT_UPDATE_UI(wxID_SAVEAS, MainFrame::OnUpdateHasScore)
    EVT_UPDATE_UI(wxID_CLOSE, MainFrame::OnUpdateHasScore)
    EVT_UPDATE_UI(wxID_UNDO, MainFrame::OnUpdateUndo)
    EVT_UPDATE_UI(wxID_REDO, MainFrame::OnUpdateRedo)
    EVT_UPDATE_UI(ID_PITCH_UP, MainFrame::OnUpdatePitch)
    EVT_UPDATE_UI(ID_PITCH_DOWN, MainFrame::OnUpdatePitch)
    EVT_MENU(wxID_EXIT, MainFrame::OnExit)
    EVT_MENU(ID_ZOOM_IN, MainFrame::OnZoomIn)
    EVT_MENU(ID_ZOOM_OUT, MainFrame::OnZoomOut)
    EVT_MENU(ID_ZOOM_100, MainFrame::OnZoom100)
    EVT_MENU(ID_FIT_WIDTH, MainFrame::OnFitWidth)
    EVT_MENU(ID_FIT_PAGE, MainFrame::OnFitPage)
    EVT_MENU(wxID_ABOUT, MainFrame::OnAbout)
    EVT_COMBOBOX(ID_ZOOM_COMBO, MainFrame::OnZoomSelected)
    EVT_TEXT_ENTER(ID_ZOOM_COMBO, MainFrame::OnZoomEntered)
END_EVENT_TABLE()

// --- App -------------------------------------------------------------------

class HymnViewerApp : public wxApp
{
public:
    bool OnInit() override
    {
        noqt::EngineOptions options;
        std::vector<noqt::FontSubstitute>& substitutes = options.substitutes;
        wxString file;
        for (int i = 1; i < argc; ++i) {
            const wxString arg = argv[i];
            if (arg == wxT("--substitute") && i + 1 < argc) {
                const std::string s = toUtf8(wxString(argv[++i]));
                const size_t eq = s.find('=');
                if (eq != std::string::npos) {
                    substitutes.push_back({ s.substr(0, eq), s.substr(eq + 1) });
                }
            } else if (arg == wxT("--colors") && i + 1 < argc) {
                // --colors 256: render for a palette display even on a deeper one (for testing)
                g_forcePaletteMode = wxString(argv[++i]) == wxT("256");
            } else {
                file = arg;
            }
        }

        // A packaged build keeps the engine's fonts and styles in "resources"
        // next to the executable; a development build uses the source tree.
        const wxString resources = wxFileName(wxStandardPaths::Get().GetExecutablePath()).GetPath()
                                   + wxFileName::GetPathSeparator() + wxT("resources");
        if (wxDirExists(resources)) {
            options.resourceRoot = toUtf8(resources);
        }

        std::string error;
        if (!noqt::initEngine(options, error)) {
            wxMessageBox(fromUtf8(error), APP_NAME, wxOK | wxICON_ERROR);
            return false;
        }

        MainFrame* frame = new MainFrame();
        frame->Show(true);
        SetTopWindow(frame);
        if (!file.empty()) {
            frame->openFile(file);
        }
        return true;
    }
};

IMPLEMENT_APP(HymnViewerApp)

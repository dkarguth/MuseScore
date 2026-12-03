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

//! composer [score.mscz] [--substitute "Missing Family=Installed Family"]... [--colors 256]
//!
//! Score editor: selection and navigation, note input, durations,
//! accidentals, ties, voices, undo/redo and save, with keyboard shortcuts the
//! user can redefine (Edit > Keyboard Shortcuts; see shortcuts.h). MuseScore's
//! engraving engine (no Qt), laid out and rendered by noqt::Document, shown in
//! a wxWidgets window.
//!
//! Written against the API common to wxWidgets 2.8 and 3.x, so the same code
//! builds for Windows 2000 (wx 2.8) and current systems (wx 3.2).

#include <wx/wx.h>
#include <wx/artprov.h>
#include <wx/image.h>
#include <wx/fileconf.h>
#include <wx/filename.h>
#include <wx/numdlg.h>
#include <wx/stdpaths.h>
#include <wx/aui/aui.h>
#include <wx/colordlg.h>
#include <wx/slider.h>
#include <wx/textdlg.h>
#include <wx/timer.h>

#include <algorithm>
#include <cmath>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "../noqtengine.h"
#include "../palette.h"
#include "audio.h"
#include "exportdialog.h"
#include "presentationdialog.h"
#include "newscoredialog.h"
#include "slidesdialog.h"
#include "splitmeasuresdialog.h"
#include "styledialog.h"
#include "palettepanel.h"
#include "propertiespanel.h"
#include "toolbaricons.h"
#include "scorepropertiesdialog.h"
#include "shortcuts.h"

// buildnumber.cpp, made at each build (composer/buildnumber.cmake)
extern const int COMPOSER_BUILD;
extern const char* const COMPOSER_BUILT;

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
    ID_PLAY_TIMER,
};

// Selection outline (MuseScore's voice 1 blue)
const wxColour SELECTION_COLOUR(0, 101, 191);
// The squares to drag on a selected slur, tie, stem or beam (pixels); a press this
// near one takes it
const int HANDLE_SIZE = 8;
const int HANDLE_REACH = 6;
// The mouse moves this far (pixels) before a press on a slur, tie, stem or beam drags it
const int DRAG_THRESHOLD = 3;
// Note input cursor, per voice (MuseScore's voice colours)
const wxColour VOICE_COLOURS[4] = { wxColour(0, 101, 191), wxColour(0, 127, 0), wxColour(197, 63, 0), wxColour(195, 25, 137) };

// Playback position (MuseScore's playback cursor blue)
const wxColour PLAY_CURSOR_COLOUR(51, 153, 255);

const wxString APP_NAME = wxT("Composer");

// --colors 256: treat the screen as a 256-colour (palette) display
}
bool g_forcePaletteMode = false;
namespace {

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

//! File > New starts from Template.mscz in the scores folder, if there is one;
//! else from MuseScore's built-in SATB template (empty path)
wxString defaultTemplatePath()
{
    const wxString path = defaultScoresDir() + wxFileName::GetPathSeparator() + wxT("Template.mscz");
    return wxFileName::FileExists(path) ? path : wxString();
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
        : wxScrolledWindow(parent, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxHSCROLL | wxVSCROLL | wxSUNKEN_BORDER | wxWANTS_CHARS)
    {
        SetBackgroundStyle(wxBG_STYLE_CUSTOM);
        SetScrollRate(16, 16);
        wxScreenDC dc;
        m_screenDpi = dc.GetPPI().y > 0 ? dc.GetPPI().y : 96;
    }

    std::function<void()> onViewChanged;
    //! Runs the action bound to a shortcut; false if none applies (the key is then passed on)
    std::function<bool(const wxString&)> onShortcut;
    //! Keys while a text (lyrics) is being edited, before shortcuts; true if used
    std::function<bool(wxKeyEvent&, bool isChar)> onTextKey;
    //! After a click changed the selection
    std::function<void()> onSelectionChanged;

    //! The playback position: a line through the system (hidden: visible false)
    void setPlayCursor(bool visible, const noqt::PageRect& rect = noqt::PageRect())
    {
        if (visible == m_playCursorVisible && (!visible || (rect.page == m_playCursor.page && rect.x == m_playCursor.x
                                                               && rect.y == m_playCursor.y))) {
            return;
        }
        m_playCursorVisible = visible;
        m_playCursor = rect;
        Refresh(false);
    }

    //! After an edit: pages are rendered again (their number may have changed); the view stays put
    void documentChanged()
    {
        m_overlaysValid = false;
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
        m_overlaysValid = false;
        m_overlays.clear();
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
        // Whether there is a scroll bar now mustn't matter: with the page just fitting,
        // it would come and go forever (a scroll bar: a smaller page: no scroll bar...)
        const wxSize border = GetWindowBorderSize();
        const wxSize full(GetSize().x - border.x, GetSize().y - border.y);
        const wxSize cs = GetClientSize();
        if (full.x - cs.x >= 8) {
            m_scrollBarWidth = full.x - cs.x;
        }
        const double unitPx = m_screenDpi / noqt::UNITS_PER_INCH; // pixels per unit at 100%
        auto widthZoom = [&](int width) { return (width - 2 * MARGIN - SHADOW - 1) / (maxW * unitPx); };
        auto contentHeight = [&](double zoom) {
            int height = 2 * MARGIN + SHADOW - PAGE_GAP;
            for (size_t i = 0; i < m_doc->pageCount(); ++i) {
                height += static_cast<int>(std::ceil(m_doc->page(i).height * unitPx * zoom)) + PAGE_GAP;
            }
            return height;
        };
        double z = widthZoom(full.x);
        if (m_fit == Fit::Page) {
            z = std::min(z, (full.y - 2 * MARGIN - SHADOW - 1) / (maxH * unitPx));
        }
        if (contentHeight(std::max(MIN_ZOOM, std::min(MAX_ZOOM, z))) > full.y) {
            z = std::min(z, widthZoom(full.x - m_scrollBarWidth));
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

    // Painted off screen, then copied to the window in one go: Windows doesn't
    // buffer windows, so painting on screen showed the background and the page
    // shadows while the pages were being rendered (a dark flash on every edit)
    void OnPaint(wxPaintEvent&)
    {
        wxPaintDC screen(this);
        const wxSize cs = GetClientSize();
        if (cs.x <= 0 || cs.y <= 0) {
            return;
        }
        if (!m_backBuffer.IsOk() || m_backBuffer.GetWidth() < cs.x || m_backBuffer.GetHeight() < cs.y) {
            m_backBuffer = wxBitmap(cs.x, cs.y);
        }
        wxMemoryDC dc;
        dc.SelectObject(m_backBuffer);
        int vx, vy;
        CalcUnscrolledPosition(0, 0, &vx, &vy);
        // (cleared before the origin moves: wxMSW clears from the logical origin)
        dc.SetBackground(wxBrush(wxSystemSettings::GetColour(wxSYS_COLOUR_APPWORKSPACE)));
        dc.Clear();
        dc.SetDeviceOrigin(-vx, -vy); // draw in virtual (unscrolled) coordinates
        paintScore(dc);
        dc.SetDeviceOrigin(0, 0);
        screen.Blit(0, 0, cs.x, cs.y, &dc, 0, 0);
        dc.SelectObject(wxNullBitmap);
    }

    //! The selected elements as drawn over the pages, kept while the selection, the
    //! score and the zoom stay the same: rendering them on every paint made
    //! scrolling slow
    struct Overlay {
        size_t page = 0;
        wxRect box;         // on the page, in pixels
        wxRect outline;     // of a range; empty: none
        wxBitmap bitmap;    // rendered when first seen
    };

    void updateOverlays()
    {
        const double s = pixelsPerUnit();
        const size_t signature = m_doc->selectionSignature();
        if (m_overlaysValid && signature == m_overlaySignature && s == m_overlayScale && m_paletteMode == m_overlayPaletteMode) {
            return;
        }
        m_overlaysValid = true;
        m_overlaySignature = signature;
        m_overlayScale = s;
        m_overlayPaletteMode = m_paletteMode;
        m_overlays.clear();

        const bool range = m_doc->isRangeSelection();
        std::map<size_t, std::vector<Overlay> > byPage;
        for (const noqt::PageRect& sel : range ? m_doc->rangeRects() : m_doc->selectionRects()) {
            if (sel.page >= m_pageRects.size()) {
                continue;
            }
            Overlay o;
            o.page = sel.page;
            const wxRect outline(static_cast<int>(sel.x * s), static_cast<int>(sel.y * s),
                                 static_cast<int>(sel.width * s), static_cast<int>(sel.height * s));
            o.box = outline;
            o.box.Inflate(3, 3);
            o.box.Intersect(wxRect(0, 0, m_pageRects[sel.page].width, m_pageRects[sel.page].height));
            if (o.box.IsEmpty()) {
                continue;
            }
            if (range) {
                o.outline = outline;
            }
            byPage[sel.page].push_back(o);
        }
        for (auto& p : byPage) {
            std::vector<Overlay>& list = p.second;
            if (!range && list.size() > MAX_SEPARATE_OVERLAYS) {
                // many elements: one area around them all, rendered once
                for (size_t i = 1; i < list.size(); ++i) {
                    list[0].box.Union(list[i].box);
                }
                list.resize(1);
            }
            m_overlays.insert(m_overlays.end(), list.begin(), list.end());
        }
    }

    void paintScore(wxDC& dc)
    {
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

        // Selection. The pages are rendered without it; selected elements are drawn
        // again over them in their voice's colour, as MuseScore shows them (the
        // page around them rendered afresh, so the colour replaces the black).
        // A range also gets a box per system.
        const double s = pixelsPerUnit();
        updateOverlays();
        for (Overlay& o : m_overlays) {
            wxRect box = o.box;
            box.Offset(m_pageRects[o.page].x, m_pageRects[o.page].y);
            if (!box.Intersects(visible)) {
                continue;
            }
            if (!o.bitmap.IsOk()) {
                wxImage img(box.width, box.height, false);
                const double originX = o.box.x / s;
                const double originY = o.box.y / s;
                RenderStats stats;
                m_doc->renderRgb(o.page, s, originX, originY, img.GetData(), box.width, box.height, box.width * 3, stats);
                m_doc->renderSelection(o.page, s, originX, originY, img.GetData(), box.width, box.height, box.width * 3);
                if (m_paletteMode) {
                    noqt::reduceToStaticPalette(img.GetData(), box.width, box.height, box.width * 3);
                }
                o.bitmap = wxBitmap(img);
            }
            dc.DrawBitmap(o.bitmap, box.x, box.y, false);
            if (!o.outline.IsEmpty()) {
                wxRect outline = o.outline;
                outline.Offset(m_pageRects[o.page].x, m_pageRects[o.page].y);
                dc.SetPen(wxPen(SELECTION_COLOUR, 2));
                dc.SetBrush(*wxTRANSPARENT_BRUSH);
                dc.DrawRectangle(outline);
            }
        }

        // Handles of a selected slur, tie, stem or beam: squares, the current one filled
        for (const noqt::Document::Handle& h : m_doc->handles()) {
            if (h.page < m_pageRects.size()) {
                const wxRect& page = m_pageRects[h.page];
                const int size = HANDLE_SIZE;
                dc.SetPen(wxPen(SELECTION_COLOUR, 1));
                dc.SetBrush(h.current ? wxBrush(SELECTION_COLOUR) : *wxWHITE_BRUSH);
                dc.DrawRectangle(page.x + static_cast<int>(h.x * s) - size / 2, page.y + static_cast<int>(h.y * s) - size / 2, size, size);
            }
        }

        // Text editing: the cursor (as MuseScore draws it: a bar in the text's colour)
        const std::vector<noqt::PageRect> selectedText = m_doc->textSelectionRects();
        for (const noqt::PageRect& r : selectedText) {
            if (r.page < m_pageRects.size()) {
                const wxRect& page = m_pageRects[r.page];
                dc.SetLogicalFunction(wxINVERT);
                dc.SetPen(*wxTRANSPARENT_PEN);
                dc.SetBrush(*wxBLACK_BRUSH);
                dc.DrawRectangle(page.x + static_cast<int>(r.x * s), page.y + static_cast<int>(r.y * s),
                                 std::max(1, static_cast<int>(r.width * s + 0.5)), std::max(1, static_cast<int>(r.height * s + 0.5)));
                dc.SetLogicalFunction(wxCOPY);
            }
        }
        noqt::PageRect caret;
        if (selectedText.empty() && m_doc->textCursorRect(caret) && caret.page < m_pageRects.size()) {
            const wxRect& page = m_pageRects[caret.page];
            dc.SetPen(*wxTRANSPARENT_PEN);
            dc.SetBrush(wxBrush(SELECTION_COLOUR));
            dc.DrawRectangle(page.x + static_cast<int>(caret.x * s), page.y + static_cast<int>(caret.y * s),
                             std::max(2, static_cast<int>(caret.width * s + 0.5)), std::max(4, static_cast<int>(caret.height * s)));
        }

        // Note input: where the next note goes, in the voice's colour
        const noqt::InputCursor cursor = m_doc->inputCursor();
        if (cursor.visible && cursor.rect.page < m_pageRects.size()) {
            const wxRect page = m_pageRects[cursor.rect.page];
            const wxRect c(page.x + static_cast<int>(cursor.rect.x * s), page.y + static_cast<int>(cursor.rect.y * s),
                           std::max(4, static_cast<int>(cursor.rect.width * s)), static_cast<int>(cursor.rect.height * s));
            dc.SetPen(wxPen(VOICE_COLOURS[cursor.voice % 4], 3));
            dc.SetBrush(*wxTRANSPARENT_BRUSH);
            dc.DrawRectangle(c.x, c.y, c.width, c.height);
        }

        // Playback: a bar through the system at the chord being played
        if (m_playCursorVisible && m_playCursor.page < m_pageRects.size()) {
            const wxRect page = m_pageRects[m_playCursor.page];
            dc.SetPen(*wxTRANSPARENT_PEN);
            dc.SetBrush(wxBrush(PLAY_CURSOR_COLOUR));
            dc.DrawRectangle(page.x + static_cast<int>(m_playCursor.x * s) - 2, page.y + static_cast<int>(m_playCursor.y * s),
                             4, static_cast<int>(m_playCursor.height * s));
        }
    }

public:
    //! A handle was dragged: the score changed
    std::function<void()> onEdited;
    //! A right click (client position), after selecting what is there
    std::function<void(const wxPoint&)> onContextMenu;

    //! The page at a screen position, and where on it (engraving units)
    bool pagePositionAt(const wxPoint& screen, size_t& page, double& px, double& py) const
    {
        const wxPoint client = ScreenToClient(screen);
        if (!wxRect(GetClientSize()).Contains(client)) {
            return false;
        }
        int x, y;
        CalcUnscrolledPosition(client.x, client.y, &x, &y);
        for (size_t i = 0; i < m_pageRects.size(); ++i) {
            const wxRect& r = m_pageRects[i];
            if (r.Contains(x, y)) {
                page = i;
                px = (x - r.x) / pixelsPerUnit();
                py = (y - r.y) / pixelsPerUnit();
                return true;
            }
        }
        return false;
    }

    //! Scrolls so that a rectangle on a page (engraving units) is visible
    void showRect(const noqt::PageRect& rect)
    {
        if (rect.page >= m_pageRects.size()) {
            return;
        }
        const double s = pixelsPerUnit();
        const wxRect page = m_pageRects[rect.page];
        const int margin = 40;
        const wxRect want(page.x + static_cast<int>(rect.x * s) - margin, page.y + static_cast<int>(rect.y * s) - margin,
                          static_cast<int>(rect.width * s) + 2 * margin, static_cast<int>(rect.height * s) + 2 * margin);
        int vx, vy;
        CalcUnscrolledPosition(0, 0, &vx, &vy);
        const wxSize cs = GetClientSize();
        int nx = vx, ny = vy;
        if (want.x < vx) {
            nx = want.x;
        } else if (want.GetRight() > vx + cs.x) {
            nx = std::min(want.x, want.GetRight() - cs.x);
        }
        if (want.y < vy) {
            ny = want.y;
        } else if (want.GetBottom() > vy + cs.y) {
            ny = std::min(want.y, want.GetBottom() - cs.y);
        }
        if (nx != vx || ny != vy) {
            int ux, uy;
            GetScrollPixelsPerUnit(&ux, &uy);
            Scroll(ux > 0 ? std::max(0, nx) / ux : -1, uy > 0 ? std::max(0, ny) / uy : -1);
            notify();
        }
    }

private:

    void OnLeftDown(wxMouseEvent& event)
    {
        SetFocus();
        if (!m_doc) {
            return;
        }
        m_draggingText = false;
        if (m_doc->isEditingText()) {
            size_t page;
            double px, py;
            if (pagePositionAt(ClientToScreen(event.GetPosition()), page, px, py) && m_doc->textClick(page, px, py, event.ShiftDown())) {
                m_draggingText = true;
                CaptureMouse();
                Refresh();
                notify();
                return;
            }
        }
        m_handlePress = NO_PRESS;
        if (m_doc->isDraggingHandle()) {
            return;
        }
        size_t pressPage;
        double pressX, pressY;
        const bool onPage = pagePositionAt(ClientToScreen(event.GetPosition()), pressPage, pressX, pressY);
        if (onPage && !event.ShiftDown() && !event.ControlDown()) {
            const int handle = m_doc->handleAt(pressPage, pressX, pressY, HANDLE_REACH / pixelsPerUnit());
            if (handle >= 0) {
                pressHandle(handle, event.GetPosition(), pressPage, pressX, pressY);
                Refresh();
                return;
            }
        }
        int x, y;
        CalcUnscrolledPosition(event.GetX(), event.GetY(), &x, &y);
        bool selected = false;
        for (size_t i = 0; i < m_pageRects.size(); ++i) {
            const wxRect& r = m_pageRects[i];
            if (r.Contains(x, y)) {
                const double s = pixelsPerUnit();
                selected = m_doc->selectAt(i, (x - r.x) / s, (y - r.y) / s,
                                           event.ShiftDown() ? noqt::SelectMode::Range
                                           : event.ControlDown() ? noqt::SelectMode::Add : noqt::SelectMode::Single);
                break;
            }
        }
        if (!selected && !event.ShiftDown() && !event.ControlDown()) {
            m_doc->clearSelection();
        }
        // the slur, tie, stem or beam just clicked can be dragged at once
        if (selected && onPage && !event.ShiftDown() && !event.ControlDown() && !m_doc->handles().empty()) {
            pressHandle(-1, event.GetPosition(), pressPage, pressX, pressY);
        }
        Refresh();
        notify();
        if (selected && onSelectionChanged) {
            onSelectionChanged();
        }
    }

    // Keys: named keys and Ctrl/Alt combinations arrive as EVT_KEY_DOWN, typed
    // characters as EVT_CHAR (see shortcuts.h). A key whose action doesn't apply
    // right now is passed on, so e.g. the arrows scroll when nothing is selected.
    void OnKeyDown(wxKeyEvent& event)
    {
        if (m_doc && m_doc->isEditingText() && onTextKey && onTextKey(event, false)) {
            return;
        }
        const wxString s = shortcuts::fromKeyDown(event);
        if (!s.empty() && onShortcut && onShortcut(s)) {
            return;
        }
        event.Skip();
    }

    void OnChar(wxKeyEvent& event)
    {
        if (m_doc && m_doc->isEditingText() && onTextKey && onTextKey(event, true)) {
            return;
        }
        const wxString s = shortcuts::fromChar(event);
        if (!s.empty() && onShortcut && onShortcut(s)) {
            return;
        }
        event.Skip();
    }

    //! Dragging in the edited text selects
    void OnMotion(wxMouseEvent& event)
    {
        if (m_handlePress != NO_PRESS && m_doc && event.LeftIsDown()) {
            dragHandleTo(event.GetPosition());
            return;
        }
        // over a handle: a cross to show it can be dragged
        size_t hoverPage;
        double hx, hy;
        const bool overHandle = m_doc && !event.LeftIsDown() && pagePositionAt(ClientToScreen(event.GetPosition()), hoverPage, hx, hy)
                                && m_doc->handleAt(hoverPage, hx, hy, HANDLE_REACH / pixelsPerUnit()) >= 0;
        if (overHandle != m_overHandle) {
            m_overHandle = overHandle;
            SetCursor(overHandle ? wxCursor(wxCURSOR_SIZING) : wxNullCursor);
        }
        size_t page;
        double x, y;
        if (m_draggingText && event.LeftIsDown() && m_doc
            && pagePositionAt(ClientToScreen(event.GetPosition()), page, x, y)) {
            m_doc->textDrag(page, x, y);
            Refresh();
        }
        event.Skip();
    }

    void OnLeftUp(wxMouseEvent& event)
    {
        m_draggingText = false;
        endHandlePress();
        if (HasCapture()) {
            ReleaseMouse();
        }
        event.Skip();
    }

    void OnCaptureLost(wxMouseCaptureLostEvent&)
    {
        m_draggingText = false;
        endHandlePress();
    }

    //! A right click: what is there is selected (unless it is in the selection, which
    //! stays: e.g. a range to act on), then the menu for it
    void OnRightDown(wxMouseEvent& event)
    {
        SetFocus();
        if (!m_doc || m_handlePress != NO_PRESS || m_doc->isDraggingHandle()) {
            return;
        }
        size_t page;
        double x, y;
        if (!m_doc->isEditingText() && pagePositionAt(ClientToScreen(event.GetPosition()), page, x, y) && !inSelection(page, x, y)) {
            if (!m_doc->selectAt(page, x, y)) {
                m_doc->clearSelection();
            }
            Refresh();
            notify();
        }
        if (onContextMenu) {
            onContextMenu(event.GetPosition());
        }
    }

    //! A page position on something selected (or in a selected range)
    bool inSelection(size_t page, double x, double y) const
    {
        const double reach = HANDLE_REACH / pixelsPerUnit();
        for (const noqt::PageRect& r : m_doc->isRangeSelection() ? m_doc->rangeRects() : m_doc->selectionRects()) {
            if (r.page == page && x >= r.x - reach && x <= r.x + r.width + reach && y >= r.y - reach && y <= r.y + r.height + reach) {
                return true;
            }
        }
        return false;
    }

    // --- Dragging a handle (or a slur, tie, stem or beam itself) ---

    //! A press on a handle (-1: on the element): dragging starts once the mouse moves
    void pressHandle(int handle, const wxPoint& at, size_t page, double x, double y)
    {
        m_handlePress = handle;
        m_pressPoint = at;
        m_pressPage = page;
        m_pressX = x;
        m_pressY = y;
        if (!HasCapture()) {
            CaptureMouse();
        }
    }

    void dragHandleTo(const wxPoint& at)
    {
        if (!m_doc->isDraggingHandle()) {
            if (std::abs(at.x - m_pressPoint.x) < DRAG_THRESHOLD && std::abs(at.y - m_pressPoint.y) < DRAG_THRESHOLD) {
                return;
            }
            if (!m_doc->startHandleDrag(m_pressPage, m_pressX, m_pressY, m_handlePress)) {
                m_handlePress = NO_PRESS;
                return;
            }
        }
        // on the page where it started, even outside it
        if (m_pressPage < m_pageRects.size()) {
            int x, y;
            CalcUnscrolledPosition(at.x, at.y, &x, &y);
            const wxRect& r = m_pageRects[m_pressPage];
            const double s = pixelsPerUnit();
            m_doc->dragHandle(m_pressPage, (x - r.x) / s, (y - r.y) / s);
            documentChanged();
            Update();
        }
    }

    void endHandlePress()
    {
        if (m_handlePress == NO_PRESS) {
            return;
        }
        m_handlePress = NO_PRESS;
        if (HasCapture()) {
            ReleaseMouse();
        }
        if (m_doc && m_doc->isDraggingHandle()) {
            m_doc->endHandleDrag();
            documentChanged();
            if (onEdited) {
                onEdited();
            }
        }
        Refresh();
    }

    //! A double click on a text edits it, as in MuseScore; in the edited text it
    //! selects a word
    void OnLeftDClick(wxMouseEvent& event)
    {
        if (!m_doc) {
            return;
        }
        if (m_doc->isEditingText()) {
            size_t page;
            double px, py;
            if (pagePositionAt(ClientToScreen(event.GetPosition()), page, px, py) && m_doc->textClick(page, px, py, false)) {
                m_doc->textSelectWord();
                Refresh();
                notify();
                return;
            }
        }
        int x, y;
        CalcUnscrolledPosition(event.GetX(), event.GetY(), &x, &y);
        for (size_t i = 0; i < m_pageRects.size(); ++i) {
            const wxRect& r = m_pageRects[i];
            if (r.Contains(x, y)) {
                const double s = pixelsPerUnit();
                m_doc->editTextAt(i, (x - r.x) / s, (y - r.y) / s);
                break;
            }
        }
        Refresh();
        notify();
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
    bool m_draggingText = false;
    static const int NO_PRESS = -2;
    int m_handlePress = NO_PRESS;   // the handle pressed (-1: the element itself); NO_PRESS: none
    wxPoint m_pressPoint;
    size_t m_pressPage = 0;
    double m_pressX = 0.0;
    double m_pressY = 0.0;
    bool m_overHandle = false;
    bool m_paletteMode = false; // pages rendered for a 256-colour display
    std::vector<wxRect> m_pageRects; // virtual (unscrolled) pixel positions
    std::vector<wxBitmap> m_cache;   // rendered pages at m_zoom
    static const size_t MAX_SEPARATE_OVERLAYS = 4;
    int m_scrollBarWidth = 20;  // until one is seen
    std::vector<Overlay> m_overlays;
    bool m_overlaysValid = false;
    size_t m_overlaySignature = 0;
    double m_overlayScale = 0.0;
    bool m_overlayPaletteMode = false;
    wxBitmap m_backBuffer;           // the view, painted off screen
    bool m_playCursorVisible = false;
    noqt::PageRect m_playCursor;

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
    EVT_LEFT_DCLICK(ScoreCanvas::OnLeftDClick)
    EVT_RIGHT_DOWN(ScoreCanvas::OnRightDown)
    EVT_LEFT_UP(ScoreCanvas::OnLeftUp)
    EVT_MOTION(ScoreCanvas::OnMotion)
    EVT_MOUSE_CAPTURE_LOST(ScoreCanvas::OnCaptureLost)
    EVT_KEY_DOWN(ScoreCanvas::OnKeyDown)
    EVT_CHAR(ScoreCanvas::OnChar)
END_EVENT_TABLE()

// --- MainFrame -------------------------------------------------------------

namespace {
// Every action gets a menu/tool id in this range
const int PROPERTIES_WIDTH = 330;
const int STRIP_WIDTH = 18;
const int ID_POSITION = wxID_HIGHEST + 2000;
const int ID_TEMPO = wxID_HIGHEST + 2001;
const int ID_VOLUME = wxID_HIGHEST + 2002;
const int ID_TEXT_STYLE = wxID_HIGHEST + 2003;
const int ID_FONT = wxID_HIGHEST + 2004;
const int ID_FONT_SIZE = wxID_HIGHEST + 2005;
const int ID_PLAYER_TIMER = wxID_HIGHEST + 2006;
const int POSITION_STEPS = 1000;
#ifdef __WXMSW__
const int SLIDER_HEIGHT = 22;
#else
const int SLIDER_HEIGHT = -1;
#endif
const int PLAYER_ROW = -1; // at the bottom
const double TEXT_SIZES[] = { 6, 7, 8, 9, 10, 11, 12, 14, 16, 18, 20, 22, 24, 28, 32, 36, 48, 60, 72 };
const int TOOLBAR_GAP = 12; // between toolbars, for the gripper
const int ID_ACTION_FIRST = wxID_HIGHEST + 1000;
const int ID_ACTION_LAST = wxID_HIGHEST + 1999;

// Menus, in menu bar order; actions of a "Notes/..." category go in a submenu of Notes
const wxChar* MENU_ORDER[] = { wxT("File"), wxT("Edit"), wxT("View"), wxT("Selection"), wxT("Notes"), wxT("Add"), wxT("Measures"), wxT("Format"), wxT("Play"), wxT("Help") };

wxString shortcutsFilePath()
{
    return wxStandardPaths::Get().GetUserDataDir() + wxFileName::GetPathSeparator() + wxT("shortcuts.txt");
}

//! Other settings (Play > Play Notes While Editing), beside the shortcuts
wxString settingsFilePath()
{
    return wxStandardPaths::Get().GetUserDataDir() + wxFileName::GetPathSeparator() + wxT("settings.ini");
}

// While editing, a note sounds this long
const double PREVIEW_SECONDS = 0.5;

// Toolbar icons: glyphs of MuseScore's icon font (src/framework/ui/view/iconcodes.h)
namespace icon {
const uint32_t EDIT = 0xEF63;           // note input (a pen)
const uint32_t NOTE_WHOLE_DOUBLE = 0xF365;
const uint32_t NOTE_WHOLE = 0xF366;
const uint32_t NOTE_HALF = 0xF367;
const uint32_t NOTE_QUARTER = 0xF368;
const uint32_t NOTE_8TH = 0xF369;
const uint32_t NOTE_16TH = 0xF36A;
const uint32_t NOTE_32ND = 0xF36B;
const uint32_t NOTE_64TH = 0xF36C;
const uint32_t REST = 0xF371;
const uint32_t NOTE_DOTTED = 0xF372;
const uint32_t NOTE_TIE = 0xF373;
const uint32_t NOTE_FLIP = 0xF374;
const uint32_t NOTE_SLUR = 0xF375;
const uint32_t NOTE_TUPLET = 0xF376;
const uint32_t SHARP = 0xF386;
const uint32_t NATURAL = 0xF387;
const uint32_t FLAT = 0xF388;
const uint32_t FLAT_DOUBLE = 0xF389;
const uint32_t SHARP_DOUBLE = 0xF38A;
const uint32_t VOICE_1 = 0xF391;        // VOICE_2-4 follow
const uint32_t ZOOM_OUT = 0xEF16;
const uint32_t ZOOM_IN = 0xEF18;
const uint32_t PLAY = 0xEF1D;
const uint32_t STOP = 0xEF1E;
const uint32_t LOOP = 0xEF1F;
const uint32_t METRONOME = 0xEF20;
const uint32_t TEXT_ALIGN_LEFT = 0xEF3D;
const uint32_t TEXT_ALIGN_CENTER = 0xEF3E;
const uint32_t TEXT_ALIGN_RIGHT = 0xEF3F;
const uint32_t TEXT_UNDERLINE = 0xEF41;
const uint32_t TEXT_BOLD = 0xEF42;
const uint32_t TEXT_STRIKE = 0xF424;
const uint32_t TEXT_SUBSCRIPT = 0xEF4C;
const uint32_t TEXT_SUPERSCRIPT = 0xEF4D;
const uint32_t COUNT_IN = 0xF3B1;
const uint32_t PAUSE = 0xF3C9;
const uint32_t TUNING_FORK = 0xEF21;
const uint32_t REWIND = 0xEF26;
const uint32_t ARROW_DOWN = 0xEF36;
const uint32_t ARROW_UP = 0xEF37;
const uint32_t TEXT_ITALIC = 0xEF40;
const uint32_t FRAME_SQUARE = 0xEF49;
const uint32_t AUDIO = 0xEF4E;
const uint32_t EYE_OPEN = 0xEF53;
const uint32_t EYE_CLOSED = 0xEF54;
const uint32_t SETTINGS_COG = 0xEF55;
const uint32_t SPACER = 0xEF6B;
const uint32_t VERTICAL_FRAME = 0xEF6C;
const uint32_t AUTO_TEXT = 0xF329;
const uint32_t BEAM_NONE = 0xF33A;
const uint32_t ORIENTATION_PORTRAIT = 0xF350;
const uint32_t PAGE = 0xF3A5;
const uint32_t INSERT_ONE_MEASURE = 0xF432;
}

const long TOOLBAR_STYLE = wxTB_HORIZONTAL | wxTB_FLAT | wxTB_NODIVIDER | wxTB_NOALIGN;

}

namespace {
//! A folded panel: a narrow strip with its name; a click opens it again
class PaneStrip : public wxPanel
{
public:
    PaneStrip(wxWindow* parent, const wxString& label, std::function<void()> onClick)
        : wxPanel(parent, wxID_ANY, wxDefaultPosition, wxSize(STRIP_WIDTH, 100)), m_label(label), m_onClick(std::move(onClick))
    {
        SetToolTip(wxT("Show the ") + label.Lower() + wxT(" panel"));
        SetCursor(wxCursor(wxCURSOR_HAND));
        Connect(wxEVT_PAINT, wxPaintEventHandler(PaneStrip::OnPaint));
        Connect(wxEVT_LEFT_UP, wxMouseEventHandler(PaneStrip::OnClick));
        Connect(wxEVT_SIZE, wxSizeEventHandler(PaneStrip::OnSize));
    }

    bool AcceptsFocus() const override { return false; }
    bool onRight = false;

private:
    void OnPaint(wxPaintEvent&)
    {
        wxPaintDC dc(this);
        const wxColour ink = wxSystemSettings::GetColour(wxSYS_COLOUR_BTNTEXT);
        dc.SetPen(wxPen(wxSystemSettings::GetColour(wxSYS_COLOUR_BTNSHADOW)));
        dc.SetBrush(wxBrush(wxSystemSettings::GetColour(wxSYS_COLOUR_BTNFACE)));
        dc.DrawRectangle(GetClientSize());
        dc.SetPen(wxPen(ink));
        dc.SetBrush(wxBrush(ink));
        const int x = STRIP_WIDTH / 2, y = 12;
        wxPoint t[3] = { wxPoint(onRight ? x + 2 : x - 2, y - 4), wxPoint(onRight ? x + 2 : x - 2, y + 4), wxPoint(onRight ? x - 2 : x + 2, y) };
        dc.DrawPolygon(3, t);
        // (rotated text wants a TrueType font)
        wxFont font(8, wxFONTFAMILY_SWISS, wxFONTSTYLE_NORMAL, wxFONTWEIGHT_NORMAL);
        dc.SetFont(font);
        dc.SetTextForeground(ink);
        int w, h;
        dc.GetTextExtent(m_label, &w, &h);
        dc.DrawRotatedText(m_label, (STRIP_WIDTH + h) / 2, 24, -90);
    }

    void OnClick(wxMouseEvent&) { m_onClick(); }
    void OnSize(wxSizeEvent& event)
    {
        Refresh();
        event.Skip();
    }

    wxString m_label;
    std::function<void()> m_onClick;
};
}

//! A picture in the middle of a box x box one (transparent around it)
static wxBitmap centred(const wxBitmap& bitmap, int box)
{
    if (!bitmap.IsOk() || (bitmap.GetWidth() >= box && bitmap.GetHeight() >= box)) {
        return bitmap;
    }
    wxImage picture = bitmap.ConvertToImage();
    if (picture.HasAlpha()) {
        picture.ConvertAlphaToMask();
    }
    const unsigned char KEY[3] = { 255, 0, 255 }; // the transparent colour
    if (picture.HasMask()) {
        picture.Replace(picture.GetMaskRed(), picture.GetMaskGreen(), picture.GetMaskBlue(), KEY[0], KEY[1], KEY[2]);
    }
    wxImage boxed(box, box);
    boxed.SetRGB(wxRect(0, 0, box, box), KEY[0], KEY[1], KEY[2]);
    boxed.Paste(picture, (box - picture.GetWidth()) / 2, (box - picture.GetHeight()) / 2);
    boxed.SetMaskColour(KEY[0], KEY[1], KEY[2]);
    return wxBitmap(boxed);
}

class MainFrame : public wxFrame
{
public:
    MainFrame()
        : wxFrame(NULL, wxID_ANY, APP_NAME, wxDefaultPosition, wxSize(900, 1000))
    {
        wxString foldedProperties, openPalettes;
        m_lastDir = defaultScoresDir();
        m_playTimer.SetOwner(this, ID_PLAY_TIMER);
        m_playerTimer.SetOwner(this, ID_PLAYER_TIMER);
        {
            wxFileConfig settings(wxEmptyString, wxEmptyString, settingsFilePath(), wxEmptyString, wxCONFIG_USE_LOCAL_FILE);
            settings.Read(wxT("PlayWhileEditing"), &m_playWhileEditing, true);
            settings.Read(wxT("JustIntonation"), &m_justIntonation, true);
            settings.Read(wxT("AutoVerseNumbers"), &m_autoVerseNumbers, true);
            settings.Read(wxT("LyricsShiftSpaceBack"), &m_shiftSpaceBack, true);
            settings.Read(wxT("ShowInvisible"), &m_showInvisible, true);
            readExportSettings(settings);
            settings.Read(wxT("WindowLayout"), &m_savedLayout, wxEmptyString);
            settings.Read(wxT("FoldedProperties"), &foldedProperties, wxEmptyString);
            settings.Read(wxT("Metronome"), &m_metronome, false);
            settings.Read(wxT("CountIn"), &m_countIn, false);
            long volume = 100;
            settings.Read(wxT("Volume"), &volume, volume);
            m_volume = static_cast<int>(std::min(std::max(volume, 0L), 100L));
            settings.Read(wxT("OpenPalettes"), &openPalettes, wxEmptyString);
            settings.Read(wxT("ShowFormatting"), &m_showFormatting, true);
            settings.Read(wxT("ShowFrames"), &m_showFrames, true);
        }

        buildActions();
        m_keymap.setDefaults(m_actions);
        wxString error;
        if (!m_keymap.load(shortcutsFilePath(), error)) {
            wxMessageBox(wxT("Some keyboard shortcuts couldn't be read:\n\n") + error, APP_NAME, wxOK | wxICON_WARNING);
        }

        buildMenus();

        // Toolbars: panes, so they can be moved, floated and hidden
        wxToolBar* tb = new wxToolBar(this, wxID_ANY, wxDefaultPosition, wxDefaultSize, TOOLBAR_STYLE);
        // (as big as the other toolbars' buttons, or this one is lower than the rest of its row
        // and its pictures sit higher)
        tb->SetToolBitmapSize(wxSize(icons::BOX, icons::BOX));
        auto artTool = [this, tb](const char* id, const wxArtID& art) {
            const Action& a = action(id);
            tb->AddTool(a.menuId, shortcuts::plainLabel(a.label), centred(wxArtProvider::GetBitmap(art, wxART_TOOLBAR), icons::BOX), wxNullBitmap,
                        wxITEM_NORMAL, toolTip(a), helpText(a));
        };
        artTool("new", wxART_NEW);
        artTool("open", wxART_FILE_OPEN);
        artTool("save", wxART_FILE_SAVE);
        tb->AddSeparator();
        artTool("cut", wxART_CUT);
        artTool("copy", wxART_COPY);
        artTool("paste", wxART_PASTE);
        tb->AddSeparator();
        artTool("undo", wxART_UNDO);
        artTool("redo", wxART_REDO);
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

        m_bars.push_back(ToolBar("standard", wxT("Standard"), 0, tb));
        buildToolBars();

        const int widths[] = { -1, 190, 80 };
        CreateStatusBar(3);
        SetStatusWidths(3, widths);

        m_canvas = new ScoreCanvas(this);
        buildSidePanes();
        m_canvas->Connect(wxEVT_SET_FOCUS, wxFocusEventHandler(MainFrame::OnCanvasFocus), NULL, this);
        m_properties->setFoldedSections(foldedProperties);
        m_palettes->setOpenSections(openPalettes);
        m_palettes->onApply = [this](const std::string& id) { applyPalette(id); };
        m_palettes->canDrop = [this](const wxPoint& screen) {
            size_t page;
            double x, y;
            return m_doc && m_canvas->pagePositionAt(screen, page, x, y);
        };
        m_palettes->onDrop = [this](const std::string& id, const wxPoint& screen) { dropPalette(id, screen); };
        m_palettes->toolTip = [this](const std::string& id) {
            const Action& a = action("add-" + id);
            return a.category == wxT("Add/Barlines") && a.label.Find(wxT("epeat")) == wxNOT_FOUND ? toolTip(a) + wxT(" barline") : toolTip(a);
        };
        m_palettes->onDone = [this]() { m_canvas->SetFocus(); };
        m_properties->onChanged = [this]() {
            afterChange(true);
            showMessage();
        };
        m_properties->onDone = [this]() { m_canvas->SetFocus(); };
        dockPanes();
        m_canvas->onViewChanged = [this]() { updateStatus(); };
        m_canvas->onShortcut = [this](const wxString& s) { return runShortcut(s); };
        m_canvas->onTextKey = [this](wxKeyEvent& e, bool isChar) { return textKey(e, isChar); };
        m_canvas->onSelectionChanged = [this]() { playSelection(); };
        m_canvas->onEdited = [this]() { afterChange(true); };
        m_canvas->onContextMenu = [this](const wxPoint& at) { showContextMenu(at); };
        updateStatus();
        m_canvas->SetFocus();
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

        stopPlaying();
        m_properties->setDocument(nullptr);
        m_canvas->setDocument(nullptr);
        m_doc = std::move(doc);
        forgetSlidesOrigin();
        applyShown();
        m_path = path;
        m_lastDir = wxFileName(path).GetPath();
        forgetPlayback();
        m_canvas->setDocument(m_doc.get());
        m_properties->setDocument(m_doc.get());
        updateTitle();
        m_canvas->SetFocus();
        return true;
    }

private:
    // --- Actions ------------------------------------------------------------------

    //! All commands: menus, toolbar and keyboard shortcuts are made from this list.
    //! The defaults are MuseScore's, except tie (T) and accidentals (+ - =).
    void buildActions()
    {
        auto add = [this](const char* id, const wxString& category, const wxString& label, const wxString& help,
                          const wxString& defaults, std::function<void()> run, std::function<bool()> enabled = nullptr,
                          bool inMenu = true) {
            Action a;
            a.id = id;
            a.category = category;
            a.label = label;
            a.help = help;
            a.defaults = defaults;
            a.run = std::move(run);
            a.enabled = std::move(enabled);
            a.inMenu = inMenu;
            m_actions.push_back(a);
        };
        auto hasScore = [this]() { return m_doc != nullptr; };
        // A score command: enabled when it applies, e.g. something is selected
        auto cmd = [this, &add](const char* id, const wxString& category, const wxString& label, const wxString& help,
                                const wxString& defaults, noqt::Command c, bool inMenu = true) {
            add(id, category, label, help, defaults,
                [this, c]() { execute(c); },
                [this, c]() { return m_doc && m_doc->canExecute(c); }, inMenu);
        };

        add("new", wxT("File"), wxT("&New..."), wxT("Create a new SATB score"), wxT("Ctrl+N"), [this]() { onNew(); });
        add("open", wxT("File"), wxT("&Open..."), wxT("Open a score"), wxT("Ctrl+O"), [this]() { onOpen(); });
        add("save", wxT("File"), wxT("&Save"), wxT("Save the score"), wxT("Ctrl+S"), [this]() { save(); }, hasScore);
        add("save-as", wxT("File"), wxT("Save &As..."), wxT("Save the score under a new name"), wxT("Ctrl+Shift+S"),
            [this]() { saveAs(); }, hasScore);
        add("export", wxT("File"), wxT("&Export..."), wxT("Export the score as a PDF document or pictures"), wxT("Ctrl+Shift+E"),
            [this]() { exportScore(); }, hasScore);
        add("export-presentation", wxT("File"), wxT("Export Presen&tation..."),
            wxT("Make a PowerPoint presentation, a PDF or pictures of these slides (made with Convert to Slides)"), wxT(""),
            [this]() { exportPresentation(); }, [this]() { return m_doc && m_doc->isSlides(); });
        add("score-properties", wxT("File"), wxT("Score &Properties..."), wxT("Title, composer, lyricist..."), wxT(""),
            [this]() { editScoreProperties(); }, hasScore);
        add("close", wxT("File"), wxT("&Close"), wxT("Close the score"), wxT("Ctrl+W"), [this]() { onCloseScore(); }, hasScore);
        add("quit", wxT("File"), wxT("E&xit"), wxT("Quit ") + APP_NAME, wxT("Ctrl+Q"), [this]() { Close(false); });

        add("undo", wxT("Edit"), wxT("&Undo"), wxT("Undo the last change"), wxT("Ctrl+Z"), [this]() { undoRedo(true); },
            [this]() { return m_doc && m_doc->canUndo(); });
        add("redo", wxT("Edit"), wxT("&Redo"), wxT("Redo the change undone last"), wxT("Ctrl+Y; Ctrl+Shift+Z"),
            [this]() { undoRedo(false); }, [this]() { return m_doc && m_doc->canRedo(); });
        cmd("cut", wxT("Edit"), wxT("Cu&t"), wxT("Copy the selection, then delete it"), wxT("Ctrl+X"), noqt::Command::Cut);
        cmd("copy", wxT("Edit"), wxT("&Copy"), wxT("Copy the selection"), wxT("Ctrl+C"), noqt::Command::Copy);
        cmd("paste", wxT("Edit"), wxT("&Paste"), wxT("Paste at the selection"), wxT("Ctrl+V"), noqt::Command::Paste);
        cmd("delete", wxT("Edit"), wxT("&Delete"), wxT("Delete the selection (notes become rests)"), wxT("Delete; Backspace"),
            noqt::Command::Delete);
        cmd("select-all", wxT("Edit"), wxT("Select &All"), wxT("Select the whole score"), wxT("Ctrl+A"), noqt::Command::SelectAll);
        cmd("repeat-selection", wxT("Edit"), wxT("R&epeat Selection"),
            wxT("Repeat the selection after itself (in note input: the last chord)"), wxT("R"), noqt::Command::RepeatSelection);
        add("edit-text", wxT("Edit"), wxT("Edit Te&xt"), wxT("Edit the selected text or lyric"), wxT("F2"),
            [this]() { editSelectedText(); },
            [this]() {
                const std::string kind = m_doc ? m_doc->selectionKind() : std::string();
                return (kind == "Text" || kind == "Lyrics") && !m_doc->isEditingText();
            });
        add("finish-text", wxT("Edit"), wxT("&Finish Editing"), wxT("Stop editing the text"), wxT(""),
            [this]() {
                const size_t revision = m_doc->revision();
                m_doc->endEditText();
                afterChange(m_doc->revision() != revision);
            },
            [this]() { return m_doc && m_doc->isEditingText(); }, false);
        add("keyboard-shortcuts", wxT("Edit"), wxT("&Keyboard Shortcuts..."), wxT("Change the keyboard shortcuts"), wxT(""),
            [this]() { editShortcuts(); });

        add("zoom-in", wxT("View"), wxT("Zoom &In"), wxT("Zoom in"), wxT("Ctrl+=; Ctrl++"), [this]() { stepZoom(+1); });
        add("zoom-out", wxT("View"), wxT("Zoom &Out"), wxT("Zoom out"), wxT("Ctrl+-"), [this]() { stepZoom(-1); });
        add("zoom-100", wxT("View"), wxT("&Actual Size"), wxT("Zoom to 100%"), wxT("Ctrl+0"), [this]() { m_canvas->setZoom(1.0); });
        add("fit-width", wxT("View"), wxT("Page &Width"), wxT("Fit the page width to the window"), wxT(""),
            [this]() { m_canvas->setZoom(0, ScoreCanvas::Fit::Width); });
        add("fit-page", wxT("View"), wxT("&Whole Page"), wxT("Fit the whole page in the window"), wxT(""),
            [this]() { m_canvas->setZoom(0, ScoreCanvas::Fit::Page); });
        add("show-invisible", wxT("View/Show"), wxT("&Invisible"), wxT("Show invisible elements, in gray"), wxT(""),
            [this]() { toggleShown(m_showInvisible, wxT("ShowInvisible")); });
        add("show-formatting", wxT("View/Show"), wxT("&Formatting"), wxT("Show system breaks and other formatting marks"), wxT(""),
            [this]() { toggleShown(m_showFormatting, wxT("ShowFormatting")); });
        add("show-frames", wxT("View/Show"), wxT("F&rames"), wxT("Show the outlines of frames"), wxT(""),
            [this]() { toggleShown(m_showFrames, wxT("ShowFrames")); });
        add("palettes", wxT("View"), wxT("P&alettes"), wxT("Show or hide the palettes of notation to add"), wxT("F9"),
            [this]() { showSide(m_palettesSide, !sideShown(m_palettesSide)); });
        add("collapse-palettes", wxT("View"), wxT("Co&llapse Palettes"), wxT("Fold the palettes panel into a strip, or unfold it"),
            wxT("Shift+F9"), [this]() { collapseSide(m_palettesSide, !collapsed(m_palettesSide)); },
            [this]() { return sideShown(m_palettesSide); });
        add("search-palettes", wxT("View"), wxT("&Search Palettes"), wxT("Type what to look for in the palettes"), wxT("Ctrl+F9"),
            [this]() { searchPalettes(); });
        add("properties", wxT("View"), wxT("P&roperties"), wxT("Show or hide the properties of what is selected"), wxT("F8"),
            [this]() { showSide(m_propertiesSide, !sideShown(m_propertiesSide)); });
        add("collapse-properties", wxT("View"), wxT("&Collapse Properties"), wxT("Fold the properties panel into a strip, or unfold it"),
            wxT("Shift+F8"), [this]() { collapseSide(m_propertiesSide, !collapsed(m_propertiesSide)); },
            [this]() { return sideShown(m_propertiesSide); });
        static const struct {
            const char* id;
            const wxChar* label;
        } BARS[] = { { "standard", wxT("&Standard") }, { "player", wxT("&Playback") }, { "text-format", wxT("Text &Format") }, { "view", wxT("&View") },
                     { "note-input", wxT("&Note Input") }, { "note-tools", wxT("Note T&ools") }, { "text", wxT("&Text") },
                     { "layout", wxT("&Layout") }, { "measures", wxT("&Measures") }, { "notation", wxT("Not&ation") } };
        for (const auto& b : BARS) {
            const std::string id = b.id;
            add(("toolbar-" + id).c_str(), wxT("View/Toolbars"), b.label,
                wxT("Show or hide the toolbar: ") + shortcuts::plainLabel(b.label), wxT(""), [this, id]() { toggleBar(id); });
            action("toolbar-" + id).checked = [this, id]() {
                const ToolBar* bar = toolBar(id);
                return bar && m_aui.GetPane(bar->bar).IsShown();
            };
        }
        add("reset-window-layout", wxT("View/Toolbars"), wxT("&Reset Window Layout"),
            wxT("Put the toolbars and the properties panel back where they were at first"), wxT(""), [this]() { loadLayout(m_defaultLayout); });

        cmd("next-chord", wxT("Selection"), wxT("&Next Chord"), wxT("Select the next note or rest"), wxT("Right"),
            noqt::Command::NextChord);
        cmd("prev-chord", wxT("Selection"), wxT("&Previous Chord"), wxT("Select the previous note or rest"), wxT("Left"),
            noqt::Command::PrevChord);
        cmd("next-measure", wxT("Selection"), wxT("Next &Measure"), wxT("Go to the next measure"), wxT("Ctrl+Right"),
            noqt::Command::NextMeasure);
        cmd("prev-measure", wxT("Selection"), wxT("Previous M&easure"), wxT("Go to the previous measure"), wxT("Ctrl+Left"),
            noqt::Command::PrevMeasure);
        cmd("up-chord", wxT("Selection"), wxT("Note &Above"), wxT("Select the note above in the chord"), wxT("Alt+Up"),
            noqt::Command::UpInChord);
        cmd("down-chord", wxT("Selection"), wxT("Note &Below"), wxT("Select the note below in the chord"), wxT("Alt+Down"),
            noqt::Command::DownInChord);
        cmd("next-staff", wxT("Selection"), wxT("Next &Staff"), wxT("Go to the staff below"), wxT("Alt+Shift+Down"),
            noqt::Command::NextStaff);
        cmd("prev-staff", wxT("Selection"), wxT("Previous S&taff"), wxT("Go to the staff above"), wxT("Alt+Shift+Up"),
            noqt::Command::PrevStaff);
        cmd("extend-next-chord", wxT("Selection"), wxT("Extend to Next Chord"), wxT("Add the next chord to the selection"),
            wxT("Shift+Right"), noqt::Command::ExtendNextChord);
        cmd("extend-prev-chord", wxT("Selection"), wxT("Extend to Previous Chord"), wxT("Add the previous chord to the selection"),
            wxT("Shift+Left"), noqt::Command::ExtendPrevChord);
        cmd("extend-next-measure", wxT("Selection"), wxT("Extend to Next Measure"), wxT("Extend the selection to the next measure"),
            wxT("Ctrl+Shift+Right"), noqt::Command::ExtendNextMeasure);
        cmd("extend-prev-measure", wxT("Selection"), wxT("Extend to Previous Measure"),
            wxT("Extend the selection to the previous measure"), wxT("Ctrl+Shift+Left"), noqt::Command::ExtendPrevMeasure);
        cmd("select-similar", wxT("Selection"), wxT("Select S&imilar"), wxT("Select everything of the same kind"), wxT(""),
            noqt::Command::SelectSimilar);
        cmd("select-similar-staff", wxT("Selection"), wxT("Select Simi&lar on This Staff"),
            wxT("Select everything of the same kind on the staff"), wxT(""), noqt::Command::SelectSimilarStaff);
        cmd("escape", wxT("Selection"), wxT("&Clear Selection / Leave Note Input"),
            wxT("Leave note input, or clear the selection"), wxT("Escape"), noqt::Command::Escape);

        cmd("note-input", wxT("Notes"), wxT("&Note Input"), wxT("Start or stop entering notes"), wxT("N"),
            noqt::Command::ToggleNoteInput);
        add("follow-soprano", wxT("Notes"), wxT("Follow So&prano Rhythm"),
            wxT("In note input, notes outside the soprano take its durations, ties and slurs: just type the pitches"), wxT(""),
            [this]() {
                m_followSoprano = !m_followSoprano;
                if (m_doc) {
                    m_doc->setFollowSoprano(m_followSoprano);
                }
            });
        cmd("pitch-up", wxT("Notes"), wxT("Pitch &Up"), wxT("Raise the selected notes a semitone"), wxT("Up"),
            noqt::Command::PitchUp);
        cmd("pitch-down", wxT("Notes"), wxT("Pitch &Down"), wxT("Lower the selected notes a semitone"), wxT("Down"),
            noqt::Command::PitchDown);
        cmd("octave-up", wxT("Notes"), wxT("&Octave Up"), wxT("Raise the selected notes an octave"), wxT("Ctrl+Up"),
            noqt::Command::OctaveUp);
        cmd("octave-down", wxT("Notes"), wxT("Octave Do&wn"), wxT("Lower the selected notes an octave"), wxT("Ctrl+Down"),
            noqt::Command::OctaveDown);
        cmd("sharp", wxT("Notes"), wxT("&Sharp"), wxT("Sharp: the selected notes, or the next note entered"), wxT("+"),
            noqt::Command::Sharp);
        cmd("flat", wxT("Notes"), wxT("&Flat"), wxT("Flat: the selected notes, or the next note entered"), wxT("-"),
            noqt::Command::Flat);
        cmd("natural", wxT("Notes"), wxT("N&atural"), wxT("Natural: the selected notes, or the next note entered"), wxT("="),
            noqt::Command::Natural);
        cmd("double-sharp", wxT("Notes"), wxT("Double S&harp"), wxT("Double sharp: the selected notes, or the next note entered"),
            wxT(""), noqt::Command::DoubleSharp);
        cmd("double-flat", wxT("Notes"), wxT("Dou&ble Flat"), wxT("Double flat: the selected notes, or the next note entered"),
            wxT(""), noqt::Command::DoubleFlat);
        cmd("tie", wxT("Notes"), wxT("&Tie"), wxT("Tie the selected note to the next"), wxT("T"), noqt::Command::Tie);
        cmd("slur", wxT("Notes"), wxT("S&lur"), wxT("Add a slur (in note input: start or end one)"), wxT("S"), noqt::Command::Slur);
        cmd("flip", wxT("Notes"), wxT("Fl&ip Direction"), wxT("Flip stems, ties and slurs the other way"), wxT("X"),
            noqt::Command::Flip);
        cmd("double-stem", wxT("Notes"), wxT("Double Ste&m"), wxT("Both voices on one note: stems up and down"), wxT("Ctrl+D"),
            noqt::Command::DoubleStem);
        cmd("toggle-break-beams", wxT("Notes"), wxT("Brea&k Beams"),
            wxT("Flags instead of beams: the selection, or the notes entered next"), wxT("/"), noqt::Command::BreakBeams);
        cmd("auto-beams", wxT("Notes"), wxT("Automatic Beams"), wxT("Beam the selection as usual again"), wxT(""),
            noqt::Command::AutoBeams);
        cmd("implode", wxT("Notes"), wxT("Implode"), wxT("Put the selected staves' (or voices') notes together on the first"),
            wxT("Shift+I"), noqt::Command::Implode);
        cmd("double-duration", wxT("Notes"), wxT("Doubl&e Duration"), wxT("Double the duration"), wxT("W"),
            noqt::Command::DoubleDuration);
        cmd("halve-duration", wxT("Notes"), wxT("Hal&ve Duration"), wxT("Halve the duration"), wxT("Q"),
            noqt::Command::HalveDuration);
        cmd("dot", wxT("Notes"), wxT("Augmentation D&ot"), wxT("Toggle the augmentation dot"), wxT("."), noqt::Command::Dot);
        cmd("rest", wxT("Notes"), wxT("&Rest"), wxT("Enter a rest (outside note input: selection to rests)"), wxT("0"),
            noqt::Command::Rest);

        cmd("duration-64", wxT("Notes/Duration"), wxT("&64th"), wxT("64th note"), wxT("1"), noqt::Command::Duration64);
        cmd("duration-32", wxT("Notes/Duration"), wxT("&32nd"), wxT("32nd note"), wxT("2"), noqt::Command::Duration32);
        cmd("duration-16", wxT("Notes/Duration"), wxT("&16th"), wxT("16th note"), wxT("3"), noqt::Command::Duration16);
        cmd("duration-8", wxT("Notes/Duration"), wxT("&Eighth"), wxT("Eighth note"), wxT("4"), noqt::Command::Duration8);
        cmd("duration-4", wxT("Notes/Duration"), wxT("&Quarter"), wxT("Quarter note"), wxT("5"), noqt::Command::Duration4);
        cmd("duration-2", wxT("Notes/Duration"), wxT("&Half"), wxT("Half note"), wxT("6"), noqt::Command::Duration2);
        cmd("duration-1", wxT("Notes/Duration"), wxT("&Whole"), wxT("Whole note"), wxT("7"), noqt::Command::Duration1);
        cmd("duration-breve", wxT("Notes/Duration"), wxT("&Breve"), wxT("Breve"), wxT("8"), noqt::Command::DurationBreve);

        static const char* const TUPLET_IDS[] = { "duplet", "triplet", "quadruplet", "quintuplet", "sextuplet", "septuplet",
                                                  "octuplet", "nonuplet" };
        static const wxChar* const TUPLET_NAMES[] = { wxT("&Duplet"), wxT("&Triplet"), wxT("&Quadruplet"), wxT("Q&uintuplet"),
                                                      wxT("&Sextuplet"), wxT("S&eptuplet"), wxT("&Octuplet"), wxT("&Nonuplet") };
        for (int i = 0; i < 8; ++i) {
            cmd(TUPLET_IDS[i], wxT("Notes/Tuplets"), TUPLET_NAMES[i],
                wxString::Format(wxT("Make the selection (or the next note entered) a tuplet of %d"), i + 2),
                wxString::Format(wxT("Ctrl+%d"), i + 2), static_cast<noqt::Command>(static_cast<int>(noqt::Command::Tuplet2) + i));
        }

        cmd("voice-1", wxT("Notes/Voice"), wxT("Voice &1"), wxT("Voice 1 (soprano, tenor)"), wxT("Ctrl+Alt+1"), noqt::Command::Voice1);
        cmd("voice-2", wxT("Notes/Voice"), wxT("Voice &2"), wxT("Voice 2 (alto, bass)"), wxT("Ctrl+Alt+2"), noqt::Command::Voice2);
        cmd("voice-3", wxT("Notes/Voice"), wxT("Voice &3"), wxT("Voice 3"), wxT("Ctrl+Alt+3"), noqt::Command::Voice3);
        cmd("voice-4", wxT("Notes/Voice"), wxT("Voice &4"), wxT("Voice 4"), wxT("Ctrl+Alt+4"), noqt::Command::Voice4);

        // Note letters are keys only (not in the menus)
        static const char* const NOTE_IDS[] = { "note-c", "note-d", "note-e", "note-f", "note-g", "note-a", "note-b" };
        static const char* const CHORD_IDS[] = { "chord-c", "chord-d", "chord-e", "chord-f", "chord-g", "chord-a", "chord-b" };
        static const wxChar* const NAMES[] = { wxT("C"), wxT("D"), wxT("E"), wxT("F"), wxT("G"), wxT("A"), wxT("B") };
        for (int i = 0; i < 7; ++i) {
            cmd(NOTE_IDS[i], wxT("Note Input"), wxString(wxT("Enter ")) + NAMES[i], wxString(wxT("Enter the note ")) + NAMES[i],
                NAMES[i], static_cast<noqt::Command>(static_cast<int>(noqt::Command::NoteC) + i), false);
        }
        for (int i = 0; i < 7; ++i) {
            cmd(CHORD_IDS[i], wxT("Note Input"), wxString(wxT("Add ")) + NAMES[i] + wxT(" to Chord"),
                wxString(wxT("Add the note ")) + NAMES[i] + wxT(" to the chord"), wxString(wxT("Shift+")) + NAMES[i],
                static_cast<noqt::Command>(static_cast<int>(noqt::Command::ChordC) + i), false);
        }

        add("lyrics", wxT("Add"), wxT("&Lyrics"),
            wxT("Type lyrics under the selected note (Space: next note, Ctrl+Space: a space, -: next syllable, _: hold, Enter: the next verse, at its start)"),
            wxT("Ctrl+L"), [this]() { startLyrics(); }, [this]() { return m_doc && m_doc->hasSelection(); });
        add("ds-words", wxT("Add"), wxT("&D.S. Words"),
            wxT("Lyrics for the words sung after the D.S.: in italics, starting with \"D.S.\", with a segno there; the slides sing them after the D.S."),
            wxT(""), [this]() {
                const size_t revision = m_doc->revision();
                if (!m_doc->startDSWords()) {
                    SetStatusText(wxT("Select the note where the D.S. words start (e.g. the tenor's)"), 0);
                }
                afterChange(m_doc->revision() != revision);
            },
            [this]() { return m_doc && m_doc->hasSelection(); });

        // Notation for the selection, in submenus; the keys are MuseScore's
        static const std::map<std::string, const wxChar*> ADD_KEYS = {
            { "staff-text", wxT("Ctrl+T") }, { "system-text", wxT("Ctrl+Shift+T") }, { "tempo", wxT("Alt+Shift+T") },
            { "expression", wxT("Ctrl+E") }, { "rehearsal-mark", wxT("Ctrl+M") }, { "staccato", wxT("Shift+S") },
            { "tenuto", wxT("Shift+N") }, { "accent", wxT("Shift+V") }, { "marcato", wxT("Shift+O") },
            { "crescendo", wxT("<") }, { "diminuendo", wxT(">") },
        };
        for (const noqt::Addable& a : noqt::addables()) {
            const std::string id = a.id;
            const auto key = ADD_KEYS.find(id);
            const wxString label = fromUtf8(a.label);
            add(("add-" + id).c_str(), wxT("Add/") + fromUtf8(a.menu), label,
                wxT("Add to the selection: ") + shortcuts::plainLabel(label), key == ADD_KEYS.end() ? wxString() : wxString(key->second),
                [this, id]() { addNotation(id); }, [this, id]() { return m_doc && m_doc->canAdd(id); }, a.inMenu);
            if (id == "time-cut") {
                add("add-time-other", wxT("Add/Time Signature"), wxT("&Other..."), wxT("Add another time signature"), wxT(""),
                    [this]() { addOtherTimeSignature(); }, [this]() { return m_doc && m_doc->hasSelection(); });
            }
        }

        add("auto-verse-numbers", wxT("Add"), wxT("Number &Verses Automatically"),
            wxT("New lyrics on the first note of the song start with the verse's number"), wxT(""),
            [this]() { toggleSetting(m_autoVerseNumbers, wxT("AutoVerseNumbers")); applyShown(); });
        add("lyrics-shift-space-back", wxT("Add"), wxT("S&hift+Space Goes Back a Lyric"),
            wxT("While typing lyrics, Shift+Space goes back to the previous note; when off, it goes on as Space does"), wxT(""),
            [this]() { toggleSetting(m_shiftSpaceBack, wxT("LyricsShiftSpaceBack")); });

        cmd("append-measure", wxT("Measures"), wxT("&Append Measure"), wxT("Add a measure at the end of the score"), wxT("Ctrl+B"),
            noqt::Command::AppendMeasure);
        add("append-measures", wxT("Measures"), wxT("Append &Measures..."), wxT("Add measures at the end of the score"),
            wxT("Alt+Shift+B"), [this]() { addMeasures(false); }, hasScore);
        cmd("insert-measure", wxT("Measures"), wxT("&Insert Measure"), wxT("Insert a measure before the selection"), wxT("Insert"),
            noqt::Command::InsertMeasure);
        add("insert-measures", wxT("Measures"), wxT("Insert Mea&sures..."), wxT("Insert measures before the selection"),
            wxT("Ctrl+Insert"), [this]() { addMeasures(true); }, [this]() { return m_doc && m_doc->hasSelection(); });
        cmd("delete-measures", wxT("Measures"), wxT("&Delete Selected Measures"), wxT("Delete the measures of the selection"),
            wxT(""), noqt::Command::DeleteMeasures);
        cmd("time-delete", wxT("Measures"), wxT("Delete &Range"), wxT("Delete the selection, closing the gap"),
            wxT("Ctrl+Delete; Ctrl+Backspace"), noqt::Command::TimeDelete);
        cmd("split-measure", wxT("Measures"), wxT("S&plit Before Selected Note"),
            wxT("Split the measure before the selected note or rest"), wxT(""), noqt::Command::SplitMeasure);
        cmd("split-measure-system-break", wxT("Measures"), wxT("Split With System &Break"),
            wxT("Split the measure before the selected note or rest, and start a new system there"), wxT("|"),
            noqt::Command::SplitMeasureSystemBreak);
        add("split-measures-at", wxT("Measures"), wxT("Split Measures a&t Position..."),
            wxT("Split each selected measure at a beat"), wxT(""), [this]() { splitMeasures(); },
            [this]() { return m_doc && m_doc->canSplitMeasures(); });
        cmd("join-measures", wxT("Measures"), wxT("&Join Selected Measures"), wxT("Join the selected measures into one"),
            wxT("Shift+J"), noqt::Command::JoinMeasures);

        add("style", wxT("Format"), wxT("St&yle..."), wxT("The score's settings: spacing, lyrics, fonts..."), wxT(""),
            [this]() { editStyle(wxEmptyString); }, hasScore);
        add("page-settings", wxT("Format"), wxT("Page &Settings..."), wxT("Paper size, margins and staff size"), wxT(""),
            [this]() { editStyle(wxT("Page")); }, hasScore);
        add("load-style", wxT("Format"), wxT("&Load Style..."), wxT("Load a style file into the score"), wxT(""),
            [this]() { loadStyle(); }, hasScore);
        add("save-style", wxT("Format"), wxT("S&ave Style..."), wxT("Save the score's style as a file for other scores"), wxT(""),
            [this]() { saveStyle(); }, hasScore);
        cmd("system-break", wxT("Format"), wxT("System &Break"), wxT("Add or remove a system break after the selected measure"),
            wxT("Enter"), noqt::Command::SystemBreak);
        cmd("page-break", wxT("Format"), wxT("&Page Break"), wxT("Add or remove a page break after the selected measure"),
            wxT("Ctrl+Enter"), noqt::Command::PageBreak);
        cmd("toggle-visible", wxT("Format"), wxT("Show / &Hide"), wxT("Make the selection invisible in print, or visible again"),
            wxT("V"), noqt::Command::ToggleVisible);
        add("reset-shapes", wxT("Format"), wxT("&Reset Shapes and Positions"),
            wxT("Put the selected slurs, ties, stems, beams... back where the layout puts them"), wxT("Ctrl+R"),
            [this]() {
                const size_t revision = m_doc->revision();
                m_doc->resetShapes();
                afterChange(m_doc->revision() != revision);
            },
            [this]() { return m_doc && m_doc->canResetShapes(); });
        cmd("mark-chorus-start", wxT("Format"), wxT("Mark &Chorus Start"),
            wxT("The chorus starts at the selected note or rest"), wxT(""), noqt::Command::MarkChorusStart);
        add("convert-to-slides", wxT("Format"), wxT("Convert to Sl&ides..."),
            wxT("Make a score for slides, with the music once per verse"), wxT(""), [this]() { convertToSlides(); }, hasScore);
        cmd("fill-title-frame", wxT("Format"), wxT("&Fill Title Frame"),
            wxT("Write the title, composer and lyricist of the score's properties in the title frame"), wxT(""),
            noqt::Command::FillTitleFrame);

        add("play", wxT("Play"), wxT("&Play / Stop"), wxT("Play from the selection (or the start), or stop playing"), wxT("Space"),
            [this]() { togglePlay(); }, hasScore);
        add("play-from-start", wxT("Play"), wxT("Play from the &Start"), wxT("Play the score from the beginning"), wxT("Ctrl+Space"),
            [this]() { preparePlayback(); startPlaying(0.0, true); }, hasScore);
        add("pause", wxT("Play"), wxT("P&ause"), wxT("Pause, or go on playing"), wxT("Shift+Space"), [this]() { pause(); },
            [this]() { return m_doc && (m_playing || m_paused); });
        add("stop", wxT("Play"), wxT("S&top"), wxT("Stop playing"), wxT(""), [this]() { stopPlaying(); },
            [this]() { return m_doc && (m_playing || m_paused); });
        add("loop", wxT("Play"), wxT("&Loop"), wxT("Play over and over: the selected measures, or the score"), wxT(""),
            [this]() { m_loop = !m_loop; replay(); });
        add("metronome", wxT("Play"), wxT("&Metronome"), wxT("Click on the beats"), wxT(""),
            [this]() { toggleSetting(m_metronome, wxT("Metronome")); replay(); });
        add("count-in", wxT("Play"), wxT("&Count-In"), wxT("Click a measure before playing"), wxT(""),
            [this]() { toggleSetting(m_countIn, wxT("CountIn")); });
        add("play-while-editing", wxT("Play"), wxT("Play Notes While &Editing"),
            wxT("Sound the notes entered, selected or changed"), wxT(""), [this]() { toggleSetting(m_playWhileEditing, wxT("PlayWhileEditing")); });
        add("just-intonation", wxT("Play"), wxT("&Just Intonation"),
            wxT("Tune each chord pure, as singers do, instead of in equal temperament"), wxT(""),
            [this]() { toggleSetting(m_justIntonation, wxT("JustIntonation")); });

        using TT = noqt::Document::TextToggle;
        const struct {
            const char* id;
            const wxChar* label;
            const wxChar* help;
            TT toggle;
            bool noqt::TextFormat::* shown;
        } formats[] = {
            { "text-bold", wxT("&Bold"), wxT("Bold (Ctrl+B while editing a text)"), TT::Bold, &noqt::TextFormat::bold },
            { "text-italic", wxT("&Italic"), wxT("Italic (Ctrl+I while editing a text)"), TT::Italic, &noqt::TextFormat::italic },
            { "text-underline", wxT("&Underline"), wxT("Underline (Ctrl+U while editing a text)"), TT::Underline,
              &noqt::TextFormat::underline },
            { "text-strike", wxT("Stri&kethrough"), wxT("Strike through"), TT::Strike, &noqt::TextFormat::strike },
            { "text-subscript", wxT("Su&bscript"), wxT("Subscript"), TT::Subscript, &noqt::TextFormat::subscript },
            { "text-superscript", wxT("Su&perscript"), wxT("Superscript"), TT::Superscript, &noqt::TextFormat::superscript },
            { "text-frame", wxT("&Frame"), wxT("A frame around the text"), TT::Frame, &noqt::TextFormat::frame },
        };
        auto hasText = [this]() { return m_textFormat.available; };
        for (const auto& t : formats) {
            const TT toggle = t.toggle;
            bool noqt::TextFormat::* shown = t.shown;
            add(t.id, wxT("Format/Text"), t.label, t.help, wxT(""),
                [this, toggle]() { formatText([toggle](noqt::Document& d) { d.toggleTextFormat(toggle); }); }, hasText);
            action(t.id).checked = [this, shown]() { return m_textFormat.*shown; };
        }
        static const wxChar* const ALIGNS[] = { wxT("Align &Left"), wxT("&Center"), wxT("Align &Right") };
        static const char* const ALIGN_IDS[] = { "text-align-left", "text-align-center", "text-align-right" };
        for (int i = 0; i < 3; ++i) {
            add(ALIGN_IDS[i], wxT("Format/Text"), ALIGNS[i], shortcuts::plainLabel(ALIGNS[i]), wxT(""),
                [this, i]() { formatText([i](noqt::Document& d) { d.setTextAlign(i); }); }, hasText);
            action(ALIGN_IDS[i]).checked = [this, i]() { return m_textFormat.align == i; };
        }
        add("text-larger", wxT("Format/Text"), wxT("&Grow"), wxT("The next larger font size"), wxT(""), [this]() { stepTextSize(+1); },
            [this]() { return m_textFormat.size > 0.0; });
        add("text-smaller", wxT("Format/Text"), wxT("&Shrink"), wxT("The next smaller font size"), wxT(""), [this]() { stepTextSize(-1); },
            [this]() { return m_textFormat.size > 0.0; });
        add("text-color", wxT("Format/Text"), wxT("C&olor..."), wxT("The color of the whole text"), wxT(""), [this]() { chooseTextColor(); }, hasText);
        add("text-clear", wxT("Format/Text"), wxT("Cl&ear Formatting"), wxT("The text style's own look again"), wxT(""),
            [this]() { formatText([](noqt::Document& d) { d.clearTextFormat(); }); }, hasText);

        add("about", wxT("Help"), wxT("&About ") + APP_NAME, wxT("About ") + APP_NAME, wxT(""), [this]() { onAbout(); });

        // Toggles: checked in the menus, pressed on the toolbar, as the score's
        // input state (or selection) says
        auto status = [this]() { return m_doc ? m_doc->inputStatus() : noqt::InputStatus(); };
        auto decorate = [this](const char* id, uint32_t code, std::function<bool()> checked) {
            Action& a = action(id);
            a.icon = code;
            a.checked = std::move(checked);
        };
        decorate("note-input", icon::EDIT, [status]() { return status().noteInput; });
        const struct {
            const char* id;
            uint32_t code;
            noqt::Command command;
        } durations[] = {
            { "duration-64", icon::NOTE_64TH, noqt::Command::Duration64 },
            { "duration-32", icon::NOTE_32ND, noqt::Command::Duration32 },
            { "duration-16", icon::NOTE_16TH, noqt::Command::Duration16 },
            { "duration-8", icon::NOTE_8TH, noqt::Command::Duration8 },
            { "duration-4", icon::NOTE_QUARTER, noqt::Command::Duration4 },
            { "duration-2", icon::NOTE_HALF, noqt::Command::Duration2 },
            { "duration-1", icon::NOTE_WHOLE, noqt::Command::Duration1 },
            { "duration-breve", icon::NOTE_WHOLE_DOUBLE, noqt::Command::DurationBreve },
        };
        for (const auto& d : durations) {
            const noqt::Command c = d.command;
            decorate(d.id, d.code, [status, c]() {
                const noqt::InputStatus s = status();
                return s.hasDuration && s.duration == c;
            });
        }
        decorate("dot", icon::NOTE_DOTTED, [status]() {
            const noqt::InputStatus s = status();
            return s.hasDuration && s.dots == 1;
        });
        decorate("rest", icon::REST, [status]() { return status().rest; });
        using Acc = noqt::InputStatus::Accidental;
        decorate("flat", icon::FLAT, [status]() { return status().accidental == Acc::Flat; });
        decorate("natural", icon::NATURAL, [status]() { return status().accidental == Acc::Natural; });
        decorate("sharp", icon::SHARP, [status]() { return status().accidental == Acc::Sharp; });
        decorate("double-flat", icon::FLAT_DOUBLE, [status]() { return status().accidental == Acc::DoubleFlat; });
        decorate("double-sharp", icon::SHARP_DOUBLE, [status]() { return status().accidental == Acc::DoubleSharp; });
        decorate("tie", icon::NOTE_TIE, [status]() { return status().tie; });
        decorate("slur", icon::NOTE_SLUR, [status]() { return status().slur; });
        action("triplet").icon = icon::NOTE_TUPLET;
        action("flip").icon = icon::NOTE_FLIP;
        for (int v = 0; v < 4; ++v) {
            const std::string id = "voice-" + std::to_string(v + 1);
            decorate(id.c_str(), icon::VOICE_1 + static_cast<uint32_t>(v), [status, v]() { return status().voice == v; });
        }
        action("auto-verse-numbers").checked = [this]() { return m_autoVerseNumbers; };
        action("lyrics-shift-space-back").checked = [this]() { return m_shiftSpaceBack; };
        action("follow-soprano").checked = [this]() { return m_followSoprano; };
        action("properties").checked = [this]() { return sideShown(m_propertiesSide); };
        action("palettes").checked = [this]() { return sideShown(m_palettesSide); };
        action("collapse-palettes").checked = [this]() { return collapsed(m_palettesSide); };
        action("collapse-properties").checked = [this]() { return collapsed(m_propertiesSide); };
        action("play").checked = [this]() { return m_playing; };
        action("pause").checked = [this]() { return m_paused; };
        action("loop").checked = [this]() { return m_loop; };
        action("metronome").checked = [this]() { return m_metronome; };
        action("count-in").checked = [this]() { return m_countIn; };
        const struct {
            const char* id;
            uint32_t code;
        } glyphs[] = { { "play", icon::PLAY }, { "play-from-start", icon::REWIND }, { "play-while-editing", icon::AUDIO },
                       { "just-intonation", icon::TUNING_FORK }, { "zoom-in", icon::ZOOM_IN }, { "zoom-out", icon::ZOOM_OUT },
                       { "fit-page", icon::PAGE }, { "show-invisible", icon::EYE_OPEN }, { "octave-up", icon::ARROW_UP },
                       { "octave-down", icon::ARROW_DOWN }, { "toggle-break-beams", icon::BEAM_NONE }, { "auto-beams", icon::AUTO_TEXT },
                       { "pause", icon::PAUSE }, { "stop", icon::STOP }, { "loop", icon::LOOP }, { "metronome", icon::METRONOME },
                       { "count-in", icon::COUNT_IN }, { "text-bold", icon::TEXT_BOLD }, { "text-italic", icon::TEXT_ITALIC },
                       { "text-underline", icon::TEXT_UNDERLINE }, { "text-strike", icon::TEXT_STRIKE },
                       { "text-subscript", icon::TEXT_SUBSCRIPT }, { "text-superscript", icon::TEXT_SUPERSCRIPT },
                       { "text-frame", icon::FRAME_SQUARE }, { "text-align-left", icon::TEXT_ALIGN_LEFT },
                       { "text-align-center", icon::TEXT_ALIGN_CENTER }, { "text-align-right", icon::TEXT_ALIGN_RIGHT },
                       { "add-expression", icon::TEXT_ITALIC },
                       { "add-rehearsal-mark", icon::FRAME_SQUARE }, { "toggle-visible", icon::EYE_CLOSED },
                       { "add-spacer-down", icon::SPACER }, { "add-vertical-frame", icon::VERTICAL_FRAME },
                       { "style", icon::SETTINGS_COG }, { "page-settings", icon::ORIENTATION_PORTRAIT },
                       { "insert-measure", icon::INSERT_ONE_MEASURE } };
        for (const auto& g : glyphs) {
            action(g.id).icon = g.code;
        }
        action("show-invisible").checked = [this]() { return m_showInvisible; };
        action("show-formatting").checked = [this]() { return m_showFormatting; };
        action("show-frames").checked = [this]() { return m_showFrames; };
        action("play-while-editing").checked = [this]() { return m_playWhileEditing; };
        action("just-intonation").checked = [this]() { return m_justIntonation; };

        for (size_t i = 0; i < m_actions.size(); ++i) {
            m_actions[i].menuId = ID_ACTION_FIRST + static_cast<int>(i);
        }
    }

    Action& action(const std::string& id)
    {
        for (Action& a : m_actions) {
            if (a.id == id) {
                return a;
            }
        }
        static Action none;
        return none;
    }

    //! The help text of a menu item: the action's help and its shortcuts
    wxString helpText(const Action& a) const
    {
        const wxString keys = shortcuts::join(m_keymap.shortcutsFor(a.id));
        return keys.empty() ? a.help : a.help + wxT("    [") + keys + wxT("]");
    }

    void buildMenus()
    {
        std::map<wxString, wxMenu*> menus;
        for (const wxChar* name : MENU_ORDER) {
            menus[name] = new wxMenu;
        }
        std::map<wxString, wxMenu*> submenus;
        for (const Action& a : m_actions) {
            if (!a.inMenu) {
                continue;
            }
            wxMenu* menu = nullptr;
            const wxString top = a.category.BeforeFirst(wxT('/'));
            if (a.category.Find(wxT('/')) != wxNOT_FOUND) {
                wxMenu*& sub = submenus[a.category];
                if (!sub) {
                    sub = new wxMenu;
                    if (top != wxT("Add")) { // (its submenus follow each other)
                        menus[top]->AppendSeparator();
                    }
                    menus[top]->Append(wxID_ANY, a.category.AfterFirst(wxT('/')), sub);
                }
                menu = sub;
            } else {
                menu = menus[top];
                // separators: before the shortcuts item, and between groups of the Notes menu
                if ((a.id == "keyboard-shortcuts" || a.id == "quit" || a.id == "delete-measures" || a.id == "system-break" || a.id == "auto-verse-numbers" || a.id == "palettes" || a.id == "fit-width" || a.id == "pitch-up"
                     || a.id == "sharp" || a.id == "escape" || a.id == "extend-next-chord")
                    && menu->GetMenuItemCount() > 0) {
                    menu->AppendSeparator();
                }
            }
            if (a.checked) {
                menu->AppendCheckItem(a.menuId, a.label, helpText(a));
            } else {
                menu->Append(a.menuId, a.label, helpText(a));
            }
        }
        wxMenuBar* bar = new wxMenuBar;
        for (const wxChar* name : MENU_ORDER) {
            bar->Append(menus[name], wxString(name) == wxT("Format") ? wxString(wxT("F&ormat")) : wxString(wxT("&")) + name); // Alt+F: File
        }
        SetMenuBar(bar);
    }

    //! Toolbar tooltip: the label and the first shortcut, as MuseScore's ("Quarter note (5)")
    wxString toolTip(const Action& a) const
    {
        const std::vector<wxString> keys = m_keymap.shortcutsFor(a.id);
        const wxString label = shortcuts::plainLabel(a.label);
        return keys.empty() ? label : label + wxT(" (") + keys.front() + wxT(")");
    }

    struct ToolBar {
        ToolBar(const char* i, const wxString& c, int r, wxToolBar* b)
            : id(i), caption(c), row(r), bar(b) {}
        std::string id;
        wxString caption;
        int row;        // where it is at first
        wxToolBar* bar;
    };

    ToolBar* toolBar(const std::string& id)
    {
        for (ToolBar& b : m_bars) {
            if (b.id == id) {
                return &b;
            }
        }
        return nullptr;
    }

    //! The toolbars of commands with icons (all but the standard one). Those with no
    //! glyph in the icon font have a drawing, or the notation itself.
    void buildToolBars()
    {
        static const struct {
            const char* id;
            const wxChar* caption;
            int row;
            std::vector<const char*> tools;     // actions; "": a separator
        } BARS[] = {
            { "player", wxT("Playback"), PLAYER_ROW, { "play-from-start", "play", "pause", "stop", "", "loop", "metronome", "count-in", "", "*position", "",
                                                 "*tempo", "*volume", "", "play-while-editing", "just-intonation" } },
            { "text-format", wxT("Text Format"), 4, { "*style", "*font", "*size", "text-larger", "text-smaller", "", "text-bold", "text-italic",
                                                      "text-underline", "text-strike", "", "text-subscript", "text-superscript", "",
                                                      "text-align-left", "text-align-center", "text-align-right", "", "text-color",
                                                      "text-frame", "text-clear" } },
            { "view", wxT("View"), 0, { "zoom-out", "zoom-in", "fit-width", "fit-page", "", "show-invisible", "", "palettes", "properties" } },
            { "note-input", wxT("Note Input"), 1, { "note-input", "follow-soprano", "", "duration-64", "duration-32", "duration-16", "duration-8", "duration-4",
                                                    "duration-2", "duration-1", "duration-breve", "", "dot", "rest", "", "flat", "natural",
                                                    "sharp", "", "tie", "slur", "", "triplet", "flip", "", "voice-1", "voice-2", "voice-3",
                                                    "voice-4" } },
            { "note-tools", wxT("Note Tools"), 2, { "double-flat", "double-sharp", "", "octave-up", "octave-down", "", "double-stem",
                                                    "toggle-break-beams", "auto-beams", "implode" } },
            { "layout", wxT("Layout"), 2, { "system-break", "page-break", "", "add-spacer-down", "add-vertical-frame", "", "toggle-visible",
                                            "mark-chorus-start", "", "style", "page-settings", "convert-to-slides" } },
            { "measures", wxT("Measures"), 2, { "append-measure", "insert-measure", "delete-measures", "", "split-measure",
                                                "split-measure-system-break", "join-measures" } },
            { "text", wxT("Text"), 3, { "lyrics", "", "add-staff-text", "add-system-text", "add-tempo", "add-expression",
                                        "add-rehearsal-mark" } },
            { "notation", wxT("Notation"), 3, { "add-fermata", "add-breath-comma", "add-caesura", "", "add-staccato", "add-tenuto",
                                                "add-accent", "add-marcato", "", "add-dynamic-p", "add-dynamic-mf", "add-dynamic-f",
                                                "add-crescendo", "add-diminuendo", "", "add-barline-double", "add-barline-final",
                                                "add-barline-start-repeat", "add-barline-end-repeat", "", "add-segno", "add-coda",
                                                "add-volta-1", "add-volta-2" } },
        };
        // the pictures of some, by other names
        static const std::map<std::string, std::string> PICTURES = {
            { "system-break", "layout-system-break" }, { "page-break", "layout-page-break" },
            { "add-staff-text", "staff-text" }, { "add-system-text", "system-text" },
        };
        const bool paletteMode = g_forcePaletteMode || wxDisplayDepth() <= 8;
        const wxColour ink = wxSystemSettings::GetColour(wxSYS_COLOUR_BTNTEXT);
        for (const auto& b : BARS) {
            wxToolBar* bar = new wxToolBar(this, wxID_ANY, wxDefaultPosition, wxDefaultSize, TOOLBAR_STYLE);
            bar->SetToolBitmapSize(wxSize(icons::BOX, icons::BOX));
            for (const std::string id : b.tools) {
                if (id.empty()) {
                    bar->AddSeparator();
                    continue;
                }
                if (id[0] == '*') {
                    addBarControls(bar, id);
                    continue;
                }
                const Action& a = action(id);
                const auto picture = PICTURES.find(id);
                const std::string name = picture != PICTURES.end() ? picture->second : id.compare(0, 4, "add-") == 0 ? id.substr(4) : id;
                const wxColour colour = id.compare(0, 6, "voice-") == 0 ? VOICE_COLOURS[id[6] - '1'] : ink;
                wxBitmap normal, disabled;
                icons::make(a.icon ? icons::glyph(a.icon) : icons::named(name), colour, paletteMode, normal, disabled);
                bar->AddTool(a.menuId, shortcuts::plainLabel(a.label), normal, disabled, a.checked ? wxITEM_CHECK : wxITEM_NORMAL,
                             toolTip(a), helpText(a));
            }
            bar->Realize();
            m_bars.push_back(ToolBar(b.id, b.caption, b.row, bar));
        }
    }

    //! The controls (not buttons) of the playback and the text format toolbars
    void addBarControls(wxToolBar* bar, const std::string& id)
    {
        auto combo = [&](int comboId, int width, long style) {
            wxComboBox* c = new wxComboBox(bar, comboId, wxEmptyString, wxDefaultPosition, wxSize(width, -1), 0, NULL, style);
            bar->AddControl(c);
            return c;
        };
        if (id == "*position") {
            m_positionSlider = new wxSlider(bar, ID_POSITION, 0, 0, POSITION_STEPS, wxDefaultPosition, wxSize(150, SLIDER_HEIGHT), wxSL_HORIZONTAL);
            m_positionSlider->SetToolTip(wxT("Where the music is"));
            bar->AddControl(m_positionSlider);
            m_positionText = new wxStaticText(bar, wxID_ANY, wxT("00:00 / 00:00   000.0"), wxDefaultPosition, wxSize(140, -1),
                                              wxALIGN_LEFT | wxST_NO_AUTORESIZE);
            m_positionText->SetToolTip(wxT("Time / length, and measure.beat"));
            bar->AddControl(m_positionText);
        } else if (id == "*tempo") {
            m_tempoCombo = combo(ID_TEMPO, 75, wxCB_DROPDOWN | wxTE_PROCESS_ENTER);
            for (int percent : { 25, 50, 60, 70, 75, 80, 90, 100, 110, 120, 125, 150, 200 }) {
                m_tempoCombo->Append(wxString::Format(wxT("%d%%"), percent));
            }
            m_tempoCombo->SetValue(wxT("100%"));
            m_tempoCombo->SetToolTip(wxT("Tempo, of the score's"));
        } else if (id == "*volume") {
            m_volumeSlider = new wxSlider(bar, ID_VOLUME, m_volume, 0, 100, wxDefaultPosition, wxSize(80, SLIDER_HEIGHT), wxSL_HORIZONTAL);
            m_volumeSlider->SetToolTip(wxT("Volume"));
            bar->AddControl(m_volumeSlider);
        } else if (id == "*style") {
            m_textStyleChoice = new wxChoice(bar, ID_TEXT_STYLE, wxDefaultPosition, wxSize(125, -1));
            for (const std::string& name : noqt::textStyles()) {
                m_textStyleChoice->Append(fromUtf8(name));
            }
            m_textStyleChoice->SetToolTip(wxT("Text style"));
            bar->AddControl(m_textStyleChoice);
        } else if (id == "*font") {
            m_fontCombo = combo(ID_FONT, 150, wxCB_DROPDOWN | wxTE_PROCESS_ENTER);
            for (const std::string& family : noqt::fontFamilies()) {
                m_fontCombo->Append(fromUtf8(family));
            }
            m_fontCombo->SetToolTip(wxT("Font"));
        } else if (id == "*size") {
            m_fontSizeCombo = combo(ID_FONT_SIZE, 60, wxCB_DROPDOWN | wxTE_PROCESS_ENTER);
            for (double size : TEXT_SIZES) {
                m_fontSizeCombo->Append(sizeText(size));
            }
            m_fontSizeCombo->SetToolTip(wxT("Font size"));
        }
    }

    static wxString sizeText(double size)
    {
        return size == std::floor(size) ? wxString::Format(wxT("%d"), static_cast<int>(size)) : wxString::Format(wxT("%g"), size);
    }

    // --- Text format toolbar ------------------------------------------------------------

    void formatText(const std::function<void(noqt::Document&)>& change)
    {
        if (!m_doc) {
            return;
        }
        const size_t revision = m_doc->revision();
        change(*m_doc);
        afterChange(m_doc->revision() != revision);
        showMessage();
        m_textFormat = m_doc->textFormat();
    }

    void stepTextSize(int step)
    {
        const double now = m_textFormat.size;
        double next = now;
        if (step > 0) {
            next = now + 8.0; // beyond the list
            for (double size : TEXT_SIZES) {
                if (size > now + 0.01) {
                    next = size;
                    break;
                }
            }
        } else {
            next = now - 1.0;
            for (double size : TEXT_SIZES) {
                if (size < now - 0.01) {
                    next = size;
                }
            }
        }
        formatText([next](noqt::Document& d) { d.setTextSize(next); });
    }

    void chooseTextColor()
    {
        wxColourData data;
        data.SetColour(wxColour(fromUtf8(m_textFormat.color)));
        data.SetChooseFull(true);
        wxColourDialog dlg(this, &data);
        if (dlg.ShowModal() == wxID_OK) {
            const std::string color = toUtf8(dlg.GetColourData().GetColour().GetAsString(wxC2S_HTML_SYNTAX));
            formatText([&color](noqt::Document& d) { d.setTextColor(color); });
        }
    }

    //! The text toolbar's controls show the text at the cursor, or the selected ones
    void updateTextFormat()
    {
        const size_t signature = m_doc ? m_doc->selectionSignature() : 0;
        if (signature != m_textSignature || !m_doc || m_doc->isEditingText()) {
            m_textFormat = m_doc ? m_doc->textFormat() : noqt::TextFormat();
            m_textSignature = signature;
        }
        const noqt::TextFormat& f = m_textFormat;
        // what is typed in a box stays until the score has the keyboard again
        const bool refresh = m_refreshTextBoxes;
        m_refreshTextBoxes = false;
        for (wxWindow* w : { static_cast<wxWindow*>(m_textStyleChoice), static_cast<wxWindow*>(m_fontCombo),
                             static_cast<wxWindow*>(m_fontSizeCombo) }) {
            if (w->IsEnabled() != f.available) {
                w->Enable(f.available);
            }
        }
        if (m_textStyleChoice->GetSelection() != (f.available ? f.style : -1)) {
            m_textStyleChoice->SetSelection(f.available ? f.style : wxNOT_FOUND);
        }
        const wxString font = f.available ? fromUtf8(f.font) : wxString();
        if ((refresh || font != m_shownFont) && m_fontCombo->GetValue() != font) {
            m_fontCombo->SetValue(font);
        }
        const wxString size = f.available && f.size > 0.0 ? sizeText(f.size) : wxString();
        if ((refresh || size != m_shownSize) && m_fontSizeCombo->GetValue() != size) {
            m_fontSizeCombo->SetValue(size);
        }
        m_shownFont = font;
        m_shownSize = size;
    }

    void OnCanvasFocus(wxFocusEvent& event)
    {
        m_refreshTextBoxes = true;
        event.Skip();
    }

    void OnTextStyle(wxCommandEvent& e)
    {
        const int style = e.GetSelection();
        formatText([style](noqt::Document& d) { d.setTextStyle(style); });
        m_canvas->SetFocus();
    }

    void applyFont(const wxString& family)
    {
        // a name typed: only one there is
        for (const std::string& f : noqt::fontFamilies()) {
            if (fromUtf8(f).CmpNoCase(family) == 0) {
                if (f != m_textFormat.font) {
                    formatText([&f](noqt::Document& d) { d.setTextFont(f); });
                }
                m_canvas->SetFocus();
                return;
            }
        }
        wxBell();
        SetStatusText(wxT("There is no font of that name"), 0);
        m_canvas->SetFocus(); // (the box shows the font again)
    }

    void OnFontSelected(wxCommandEvent& e) { applyFont(e.GetString()); }
    void OnFontEntered(wxCommandEvent&) { applyFont(m_fontCombo->GetValue()); }

    void applyFontSize(const wxString& text)
    {
        double size = 0.0;
        if (text.ToDouble(&size) && size >= 1.0 && size <= 400.0) {
            if (std::abs(size - m_textFormat.size) > 1e-6) { // (some systems send Enter twice)
                formatText([size](noqt::Document& d) { d.setTextSize(size); });
            }
        } else {
            wxBell();
        }
        m_canvas->SetFocus();
    }

    void OnFontSizeSelected(wxCommandEvent& e) { applyFontSize(e.GetString()); }
    void OnFontSizeEntered(wxCommandEvent&) { applyFontSize(m_fontSizeCombo->GetValue()); }

    void toggleBar(const std::string& id)
    {
        if (ToolBar* bar = toolBar(id)) {
            wxAuiPaneInfo& pane = m_aui.GetPane(bar->bar);
            pane.Show(!pane.IsShown());
            m_aui.Update();
        }
    }

    //! After the shortcuts changed
    void updateMenuHelp()
    {
        for (const Action& a : m_actions) {
            if (a.inMenu) {
                GetMenuBar()->SetHelpString(a.menuId, helpText(a));
            }
            for (ToolBar& b : m_bars) {
                if (b.bar->FindById(a.menuId)) {
                    b.bar->SetToolShortHelp(a.menuId, toolTip(a));
                    b.bar->SetToolLongHelp(a.menuId, helpText(a));
                }
            }
        }
    }

    //! Keys while a lyric is edited, as MuseScore's: typed characters go into it;
    //! Space, -, _ and Enter move on to the next note, syllable or verse (Ctrl+Space and
    //! Ctrl+- type a space or hyphen in the lyric instead); arrows past
    //! the ends of a lyric move to the next one. Other Ctrl/Alt keys end the edit
    //! and then work as usual (false: passed on to the shortcuts).
    bool textKey(wxKeyEvent& event, bool isChar)
    {
        using TK = noqt::Document::TextKey;
        using LM = noqt::Document::LyricsMove;
        const size_t revision = m_doc->revision();
        const bool lyrics = m_doc->isEditingLyrics();
        const bool shift = event.ShiftDown();
        const bool ctrl = event.ControlDown();
        if (!isChar) {
            // a key in the text, or (where it doesn't apply, as at the end of a lyric) a move
            auto key = [&](TK k, bool hasMove, LM move) {
                if (!m_doc->textKey(k, shift, ctrl) && lyrics && hasMove) {
                    m_doc->lyricsMove(move);
                }
            };
            switch (event.GetKeyCode()) {
            case WXK_ESCAPE: m_doc->endEditText();
                break;
            case WXK_LEFT: case WXK_NUMPAD_LEFT: key(TK::Left, true, LM::Prev);
                break;
            case WXK_RIGHT: case WXK_NUMPAD_RIGHT: key(TK::Right, true, LM::Next);
                break;
            case WXK_UP: case WXK_NUMPAD_UP: key(TK::Up, true, LM::VerseUp);
                break;
            case WXK_DOWN: case WXK_NUMPAD_DOWN: key(TK::Down, true, LM::VerseDown);
                break;
            case WXK_HOME: case WXK_NUMPAD_HOME: key(TK::Home, false, LM::Prev);
                break;
            case WXK_END: case WXK_NUMPAD_END: key(TK::End, false, LM::Next);
                break;
            case WXK_BACK: key(TK::Backspace, true, LM::Prev);
                break;
            case WXK_DELETE: case WXK_NUMPAD_DELETE: key(TK::Delete, false, LM::Next);
                break;
            case WXK_RETURN: case WXK_NUMPAD_ENTER:
                if (lyrics) {
                    m_doc->lyricsMove(LM::NextVerse); // as a typewriter: the start of the next verse
                } else {
                    m_doc->textKey(TK::Enter, shift, ctrl);
                }
                break;
            case WXK_SPACE:
                if (!ctrl || event.AltDown()) {
                    return false; // comes as EVT_CHAR
                }
                m_doc->insertText(" "); // a space in the lyric, as MuseScore's Ctrl+Space
                break;
            case WXK_CONTROL: case WXK_ALT: case WXK_SHIFT: case WXK_MENU:
                return false; // (Windows: pressed on its own, or on the way to Ctrl+B...)
            default:
                if (ctrl && !event.AltDown() && !shift) {
                    // as MuseScore, only in an edited text
                    using TT = noqt::Document::TextToggle;
                    const int k = event.GetKeyCode();
                    if (k == 'B' || k == 'I' || k == 'U') {
                        m_doc->toggleTextFormat(k == 'B' ? TT::Bold : k == 'I' ? TT::Italic : TT::Underline);
                        break;
                    }
                    if (k == 'A') {
                        m_doc->textSelectAll();
                        break;
                    }
                    if (lyrics && (k == '-' || k == WXK_SUBTRACT || k == WXK_NUMPAD_SUBTRACT)) {
                        m_doc->insertText("-"); // a hyphen in the lyric, as MuseScore's Ctrl+- (not zoom out)
                        break;
                    }
                }
                if (ctrl || event.AltDown()) {
                    m_doc->endEditText(); // e.g. Ctrl+S, Ctrl+Z: as MuseScore, the edit ends first
                    afterChange(m_doc->revision() != revision);
                }
                return false; // a typed character comes as EVT_CHAR
            }
        } else {
#if wxUSE_UNICODE
            const int c = event.GetUnicodeKey();
#else
            const int c = event.GetKeyCode();
#endif
            if ((c == wxT(' ') || (c == wxT('-') && lyrics)) && ctrl) {
                return true; // already inserted (some systems also send the character)
            } else if (c == wxT(' ') && lyrics) {
                // (wxGTK doesn't tell Shift with a typed space: the keyboard does)
                const bool shifted = shift || wxGetKeyState(WXK_SHIFT);
                m_doc->lyricsMove(shifted && m_shiftSpaceBack ? LM::PrevWord : LM::NextWord);
            } else if (c == wxT('-') && lyrics) {
                m_doc->lyricsMove(LM::NextSyllable);
            } else if (c == wxT('_') && lyrics) {
                m_doc->lyricsMove(LM::Melisma);
            } else if (c >= 32 && c != 127) {
                m_doc->insertText(toUtf8(wxString(static_cast<wxChar>(c))));
            } else {
                return false;
            }
        }
        afterChange(m_doc->revision() != revision);
        return true;
    }

    bool runShortcut(const wxString& shortcut)
    {
        if (m_doc && m_doc->isDraggingHandle()) {
            return true; // nothing else while dragging
        }
        if (handleKey(shortcut)) {
            return true;
        }
        const std::string id = m_keymap.actionFor(shortcut);
        if (id.empty()) {
            return false;
        }
        Action& a = action(id);
        if (!a.run || (a.enabled && !a.enabled())) {
            return false;
        }
        a.run();
        return true;
    }

    //! While a slur, tie, stem or beam is selected: the arrows move its current handle,
    //! Tab chooses another, Home puts it back, as in MuseScore's edit mode
    bool handleKey(wxString key)
    {
        if (!m_doc || m_doc->handles().empty()) {
            return false;
        }
        auto modifier = [&key](const wxChar* name) {
            const wxString prefix = wxString(name) + wxT("+");
            if (key.StartsWith(prefix) && key.length() > prefix.length()) {
                key = key.Mid(prefix.length());
                return true;
            }
            return false;
        };
        const bool ctrl = modifier(wxT("Ctrl"));
        const bool alt = modifier(wxT("Alt"));
        const bool shift = modifier(wxT("Shift"));
        using HK = noqt::Document::HandleKey;
        HK k;
        if (key == wxT("Left")) {
            k = HK::Left;
        } else if (key == wxT("Right")) {
            k = HK::Right;
        } else if (key == wxT("Up")) {
            k = HK::Up;
        } else if (key == wxT("Down")) {
            k = HK::Down;
        } else if (key == wxT("Tab") && !ctrl && !alt) {
            k = shift ? HK::PrevHandle : HK::NextHandle;
        } else if (key == wxT("Home") && !ctrl && !alt && !shift) {
            k = HK::Home;
        } else {
            return false;
        }
        const size_t revision = m_doc->revision();
        if (!m_doc->handleKey(k, shift, ctrl, alt)) {
            return false;
        }
        afterChange(m_doc->revision() != revision);
        return true;
    }

    void OnAction(wxCommandEvent& event)
    {
        const int i = event.GetId() - ID_ACTION_FIRST;
        if (i >= 0 && i < static_cast<int>(m_actions.size())) {
            Action& a = m_actions[static_cast<size_t>(i)];
            if (a.run && (!a.enabled || a.enabled())) {
                a.run();
            }
            // a toolbar click mustn't leave the keys going to the toolbar
            if (m_canvas) {
                m_canvas->SetFocus();
            }
        }
    }

    void OnUpdateAction(wxUpdateUIEvent& event)
    {
        const int i = event.GetId() - ID_ACTION_FIRST;
        if (i >= 0 && i < static_cast<int>(m_actions.size())) {
            const Action& a = m_actions[static_cast<size_t>(i)];
            event.Enable(!a.enabled || a.enabled());
            if (a.checked) {
                event.Check(a.checked());
            }
        }
    }

    void editShortcuts()
    {
        ShortcutsDialog dlg(this, m_actions, m_keymap, shortcutsFilePath());
        if (dlg.ShowModal() != wxID_OK) {
            return;
        }
        m_keymap = dlg.keymap();
        wxString error;
        if (!m_keymap.save(shortcutsFilePath(), m_actions, error)) {
            wxMessageBox(error, APP_NAME, wxOK | wxICON_ERROR, this);
        }
        updateMenuHelp();
        m_canvas->SetFocus();
    }

    // --- Score commands -----------------------------------------------------------

    void execute(noqt::Command command)
    {
        if (!m_doc) {
            return;
        }
        const size_t revision = m_doc->revision();
        const std::vector<int> pitchesBefore = m_doc->selectedPitches();
        const uintptr_t selectionBefore = m_doc->selectionId();
        m_doc->execute(command);
        afterChange(m_doc->revision() != revision);
        showMessage();
        // Sound the notes when the selected notes changed: entered, moved to (even if of
        // the same pitch), re-pitched
        if (m_doc->selectedPitches() != pitchesBefore || m_doc->selectionId() != selectionBefore) {
            playSelection();
        }
    }

    // --- Sound ----------------------------------------------------------------------

    audio::Output& audioOutput()
    {
        if (!m_audio) {
            m_audio = audio::Output::create();
        }
        return *m_audio;
    }

    //! The selected notes, briefly (Play Notes While Editing)
    void playSelection()
    {
        if (!m_playWhileEditing || m_playing || !m_doc) {
            return;
        }
        const std::vector<int> pitches = m_doc->selectedPitches();
        if (pitches.empty()) {
            return;
        }
        std::vector<audio::Tone> tones;
        for (int pitch : pitches) {
            audio::Tone t;
            t.duration = PREVIEW_SECONDS;
            t.pitch = pitch;
            tones.push_back(t);
        }
        tune(tones);
        audioOutput().play(audio::render(tones)); // no sound: no message while editing
    }

    void tune(std::vector<audio::Tone>& tones) const
    {
        if (m_justIntonation) {
            audio::tuneJust(tones);
        }
    }

    // --- Playing ---------------------------------------------------------------------
    // Times are the score's (as noqt::Playback's), in seconds at its own tempo

    void preparePlayback()
    {
        m_playback = m_doc->playback();
        m_playbackRevision = m_doc->revision();
        m_loopStart = m_playback.rangeEnd > 0.0 ? m_playback.start : 0.0;
        m_loopEnd = m_playback.rangeEnd > 0.0 ? m_playback.rangeEnd : m_playback.length;
    }

    //! Another score
    void forgetPlayback()
    {
        m_playback = noqt::Playback();
        m_playbackRevision = static_cast<size_t>(-1);
        m_positionSignature = 0;
        m_textSignature = 0;
    }

    void togglePlay()
    {
        if (m_playing) {
            stopPlaying();
            return;
        }
        if (!m_doc) {
            return;
        }
        const bool paused = m_paused;
        preparePlayback();
        startPlaying(paused ? m_pausedAt : m_playback.start, true);
    }

    //! Plays from a time on, with the clicks before it if there are to be some
    bool startPlaying(double from, bool countIn)
    {
        const double end = m_loop ? m_loopEnd : m_playback.length;
        if (m_playback.notes.empty() || (from >= end && m_loop && m_loopStart >= end)) {
            stopPlaying();
            SetStatusText(wxT("Nothing to play"), 0);
            return false;
        }
        if (from >= end - 0.01) {
            from = m_loop ? m_loopStart : 0.0;
        }
        std::vector<audio::Tone> tones;
        tones.reserve(m_playback.notes.size());
        for (const noqt::PlayNote& n : m_playback.notes) {
            audio::Tone t;
            t.start = n.start;
            t.duration = n.duration;
            t.pitch = n.pitch;
            tones.push_back(t);
        }
        tune(tones);

        // the clicks before: a measure's
        double lead = 0.0;
        std::vector<audio::Tone> clicks;
        auto click = [this, &clicks](double time, bool first) {
            audio::Tone t;
            t.start = time;
            t.duration = 0.05;
            t.pitch = first ? 98 : 91;
            t.volume = 0.8;
            clicks.push_back(t);
        };
        if (countIn && m_countIn) {
            const auto beat = beatAt(from);
            if (beat != m_playback.beats.end()) {
                int count = 0;
                for (const noqt::PlayBeat& b : m_playback.beats) {
                    count = std::max(count, b.beat);
                }
                for (int i = 0; i < count; ++i) {
                    click(i * beat->duration / m_speed, i == 0);
                }
                lead = count * beat->duration / m_speed;
            }
        }
        if (m_metronome) {
            for (const noqt::PlayBeat& b : m_playback.beats) {
                if (b.time >= from - 1e-6 && b.time < end - 1e-6) {
                    click(lead + (b.time - from) / m_speed, b.beat == 1);
                }
            }
        }

        std::vector<audio::Tone> part = clicks;
        for (const audio::Tone& t : tones) {
            const double a = std::max(t.start, from), z = std::min(t.start + t.duration, end);
            if (z > a + 1e-6) {
                audio::Tone p = t;
                p.start = lead + (a - from) / m_speed;
                p.duration = (z - a) / m_speed;
                part.push_back(p);
            }
        }
        if (part.empty()) {
            stopPlaying();
            return false;
        }
        std::vector<int16_t> samples;
        {
            wxBusyCursor busy;
            samples = audio::render(part);
            // not past the end (the last notes' fade): so a loop goes on in time
            const size_t length = static_cast<size_t>((lead + (end - from) / m_speed) * audio::SAMPLE_RATE);
            if (m_loop && length > 0) {
                samples.resize(length, 0);
            }
            const double volume = m_volume * m_volume / 10000.0;
            for (int16_t& sample : samples) {
                sample = static_cast<int16_t>(sample * volume);
            }
        }
        if (!audioOutput().play(std::move(samples))) {
            m_playing = false;
            m_playTimer.Stop();
            const std::string error = audioOutput().error();
            wxMessageBox(error.empty() ? wxString(wxT("The score can't be played.")) : fromUtf8(error), APP_NAME,
                         wxOK | wxICON_WARNING, this);
            return false;
        }
        m_playing = true;
        m_paused = false;
        m_playFrom = from;
        m_playLead = lead;
        m_playSpeed = m_speed;
        m_playTimer.Start(30);
        updatePlayCursor();
        return true;
    }

    //! The last beat by a time
    std::vector<noqt::PlayBeat>::const_iterator beatAt(double time) const
    {
        const auto& beats = m_playback.beats;
        auto it = std::upper_bound(beats.begin(), beats.end(), time + 1e-6,
                                   [](double t, const noqt::PlayBeat& b) { return t < b.time; });
        return it == beats.begin() ? it : it - 1;
    }

    //! Where the music is
    double playTime()
    {
        if (!m_playing) {
            return m_paused ? m_pausedAt : m_doc ? m_doc->selectionTime() : 0.0;
        }
        return m_playFrom + std::max(0.0, audioOutput().position() - m_playLead) * m_playSpeed;
    }

    //! Goes on from where it is, after a setting changed
    void replay()
    {
        if (m_playing) {
            startPlaying(playTime(), false);
        }
    }

    void pause()
    {
        if (m_playing) {
            const double at = playTime();
            silence();
            m_paused = true;
            m_pausedAt = at;
            m_pausedSelection = m_doc->selectionSignature();
        } else if (m_paused) {
            togglePlay();
        }
    }

    //! Plays from there, or from there when Play is pressed
    void seek(double time)
    {
        if (!m_doc) {
            return;
        }
        if (m_playing) {
            startPlaying(time, false);
            return;
        }
        if (m_playbackRevision != m_doc->revision()) {
            preparePlayback();
        }
        m_paused = true;
        m_pausedAt = time;
        m_pausedSelection = m_doc->selectionSignature();
        showPlayCursor(time);
    }

    void silence()
    {
        m_playing = false;
        m_playTimer.Stop();
        audioOutput().stop();
    }

    void stopPlaying()
    {
        if (!m_playing && !m_paused) {
            return;
        }
        m_paused = false;
        if (m_playing) {
            silence();
        }
        m_positionSignature = static_cast<size_t>(-1); // shown again when idle
        m_canvas->setPlayCursor(false);
    }

    void updatePlayCursor()
    {
        showPlayCursor(playTime());
    }

    void showPlayCursor(double t)
    {
        // the last chord started by now
        const auto& positions = m_playback.positions;
        auto it = std::upper_bound(positions.begin(), positions.end(), t + 1e-6,
                                   [](double time, const noqt::PlayPosition& p) { return time < p.time; });
        if (it == positions.begin()) {
            return;
        }
        --it;
        m_canvas->setPlayCursor(true, it->cursor);
        noqt::PageRect view = it->cursor;
        view.width = 1.0;
        m_canvas->showRect(view);
    }

    void OnPlayTimer(wxTimerEvent&)
    {
        if (!m_playing) {
            return;
        }
        if (!audioOutput().isPlaying()) {
            if (!m_loop || !startPlaying(m_loopStart, false)) {
                stopPlaying();
            }
            return;
        }
        updatePlayCursor();
        showPosition();
    }

    static wxString timeText(double seconds)
    {
        const int t = static_cast<int>(std::max(0.0, seconds));
        return wxString::Format(wxT("%d:%02d"), t / 60, t % 60);
    }

    //! The position slider and text
    void showPosition()
    {
        if (!m_doc) {
            m_positionText->SetLabel(wxEmptyString);
            m_positionSlider->SetValue(0);
            return;
        }
        if (m_seeking) {
            return;
        }
        showPositionText(playTime());
        const int step = m_playback.length > 0.0 ? static_cast<int>(playTime() / m_playback.length * POSITION_STEPS + 0.5) : 0;
        if (m_positionSlider->GetValue() != step) {
            m_positionSlider->SetValue(step);
        }
    }

    void showPositionText(double time)
    {
        wxString text = timeText(time / m_speed) + wxT(" / ") + timeText(m_playback.length / m_speed);
        const auto beat = beatAt(time);
        if (beat != m_playback.beats.end()) {
            text += wxString::Format(wxT("    %d.%d"), beat->measure, beat->beat);
        }
        if (m_positionText->GetLabel() != text) {
            m_positionText->SetLabel(text);
        }
    }

    //! When idle: the toolbar as the score and the selection are now
    void updatePlayer()
    {
        if (!m_doc) {
            m_paused = false;
            if (!m_positionText->GetLabel().empty()) {
                showPosition();
            }
            return;
        }
        // the slider let go
        if (m_seeking && !wxGetMouseState().LeftDown()) {
            m_seeking = false;
            seek(m_positionSlider->GetValue() * m_playback.length / POSITION_STEPS);
            m_canvas->SetFocus();
        }
        if (m_volumeMoved && !wxGetMouseState().LeftDown()) {
            m_volumeMoved = false;
            replay();
            m_canvas->SetFocus();
        }
        if (m_playing) {
            return;
        }
        // something else was selected: that is where to play from
        if (m_paused && m_doc->selectionSignature() != m_pausedSelection) {
            stopPlaying();
        }
        const size_t signature = m_doc->selectionSignature();
        if (m_playbackRevision != m_doc->revision() && !m_doc->isEditingText() && !m_playerTimer.IsRunning()) {
            m_playerTimer.Start(400, true); // not at every key
        }
        if (signature != m_positionSignature || m_paused) {
            m_positionSignature = signature;
            showPosition();
        }
    }

    void OnPlayerTimer(wxTimerEvent&)
    {
        if (m_doc && !m_playing && m_playbackRevision != m_doc->revision()) {
            preparePlayback();
            showPosition();
        }
    }

    void OnPositionSlider(wxCommandEvent&)
    {
        m_seeking = true;
        showPositionText(m_positionSlider->GetValue() * m_playback.length / POSITION_STEPS);
        wxWakeUpIdle();
    }

    void OnVolumeSlider(wxCommandEvent&)
    {
        m_volume = m_volumeSlider->GetValue();
        m_volumeMoved = true;
        wxWakeUpIdle();
    }

    void applyTempo(wxString text)
    {
        text.Replace(wxT("%"), wxEmptyString);
        double percent = 0.0;
        if (text.Trim().Trim(false).ToDouble(&percent) && percent >= 10.0 && percent <= 400.0) {
            const double at = m_playing ? playTime() : 0.0;
            m_speed = percent / 100.0;
            if (m_playing) {
                startPlaying(at, false);
            }
        } else {
            wxBell();
        }
        m_tempoCombo->SetValue(wxString::Format(wxT("%d%%"), static_cast<int>(m_speed * 100 + 0.5)));
        showPosition();
        m_canvas->SetFocus();
    }

    void OnTempoSelected(wxCommandEvent& e) { applyTempo(e.GetString()); }
    void OnTempoEntered(wxCommandEvent&) { applyTempo(m_tempoCombo->GetValue()); }

    //! Switches an on/off setting, remembered in settings.ini
    void toggleSetting(bool& setting, const wxString& key)
    {
        setting = !setting;
        wxFileName::Mkdir(wxStandardPaths::Get().GetUserDataDir(), 0777, wxPATH_MKDIR_FULL);
        wxFileConfig settings(wxEmptyString, wxEmptyString, settingsFilePath(), wxEmptyString, wxCONFIG_USE_LOCAL_FILE);
        settings.Write(key, setting);
        settings.Flush();
    }

    void undoRedo(bool undo)
    {
        if (m_doc && (undo ? m_doc->undo() : m_doc->redo())) {
            afterChange(true);
        }
    }

    //! After a command: render again if the score changed, keep the selection or
    //! the note input position in view
    //! Why the last command did nothing, if it says
    void showMessage()
    {
        const std::string message = m_doc->takeMessage();
        if (!message.empty()) {
            SetStatusText(fromUtf8(message), 0);
            wxBell();
        }
    }

    void addNotation(const std::string& id)
    {
        const size_t revision = m_doc->revision();
        m_doc->add(id);
        afterChange(m_doc->revision() != revision);
        showMessage();
    }

    void applyPalette(const std::string& id)
    {
        if (!m_doc) {
            return;
        }
        if (m_doc->canAdd(id)) {
            addNotation(id);
        } else {
            SetStatusText(wxT("Select where to add it first, or drag it onto the score"), 0);
        }
        m_canvas->SetFocus();
    }

    void dropPalette(const std::string& id, const wxPoint& screen)
    {
        size_t page = 0;
        double x = 0.0, y = 0.0;
        if (m_doc && m_canvas->pagePositionAt(screen, page, x, y)) {
            const size_t revision = m_doc->revision();
            m_doc->addAt(id, page, x, y);
            afterChange(m_doc->revision() != revision);
            showMessage();
        }
        m_canvas->SetFocus();
    }

    void addOtherTimeSignature()
    {
        const wxString text = wxGetTextFromUser(wxT("Time signature (such as 7/4):"), wxT("Time Signature"), wxT("4/4"), this);
        long n = 0, d = 0;
        if (text.empty()) {
            return;
        }
        if (!text.BeforeFirst(wxT('/')).Trim().ToLong(&n) || !text.AfterFirst(wxT('/')).Trim(false).ToLong(&d)) {
            n = d = 0; // refused, with a message
        }
        const size_t revision = m_doc->revision();
        m_doc->addTimeSignature(static_cast<int>(n), static_cast<int>(d));
        afterChange(m_doc->revision() != revision);
        showMessage();
    }

    void splitMeasures()
    {
        if (!m_splitAsked) {
            m_split.unit = m_doc->selectedMeasureBeatUnit();
        }
        SplitMeasuresDialog dlg(this, m_split);
        if (dlg.ShowModal() != wxID_OK) {
            return;
        }
        m_split = dlg.options(); // for the next line of the hymn
        m_splitAsked = true;
        const size_t revision = m_doc->revision();
        m_doc->splitMeasures(m_split);
        afterChange(m_doc->revision() != revision);
        showMessage();
    }

    //! A panel at the side, which folds into a strip
    struct Side {
        wxPanel* pane = nullptr;
        PaneStrip* strip = nullptr;
    };

    void showSide(Side& side, bool show)
    {
        m_aui.GetPane(side.pane).Show(show);
        m_aui.GetPane(side.strip).Hide();
        m_aui.Update();
        m_canvas->SetFocus();
    }

    bool sideShown(const Side& side)
    {
        return side.pane && (m_aui.GetPane(side.pane).IsShown() || collapsed(side));
    }

    bool collapsed(const Side& side)
    {
        return side.strip && m_aui.GetPane(side.strip).IsShown();
    }

    //! Folds the panel into a narrow strip on its side of the window, or opens it again
    void collapseSide(Side& side, bool collapse)
    {
        wxAuiPaneInfo& pane = m_aui.GetPane(side.pane);
        wxAuiPaneInfo& strip = m_aui.GetPane(side.strip);
        if (collapse && pane.IsDocked()) {
            strip.Direction(pane.dock_direction);
        }
        pane.Show(!collapse);
        strip.Show(collapse);
        side.strip->onRight = strip.dock_direction == wxAUI_DOCK_RIGHT;
        m_aui.Update();
        m_canvas->SetFocus();
    }

    void searchPalettes()
    {
        if (collapsed(m_palettesSide)) {
            collapseSide(m_palettesSide, false);
        } else if (!sideShown(m_palettesSide)) {
            showSide(m_palettesSide, true);
        }
        m_focusPaletteSearch = true; // (not under the menu's event, which gives the score the focus)
        wxWakeUpIdle();
    }

    //! The panel, with a Collapse button above its contents
    void buildSide(Side& side, const std::string& collapseAction, const wxString& label, std::function<wxWindow*(wxWindow*)> contents)
    {
        side.pane = new wxPanel(this, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxTAB_TRAVERSAL);
        wxButton* collapse = new wxButton(side.pane, action(collapseAction).menuId, wxT("<<  Collapse"), wxDefaultPosition,
                                          wxDefaultSize, wxNO_BORDER | wxBU_EXACTFIT);
        wxBoxSizer* sizer = new wxBoxSizer(wxVERTICAL);
        sizer->Add(collapse, 0, wxALIGN_RIGHT);
        sizer->Add(contents(side.pane), 1, wxEXPAND);
        side.pane->SetSizer(sizer);
        collapse->Connect(wxEVT_COMMAND_BUTTON_CLICKED, wxCommandEventHandler(MainFrame::OnAction), NULL, this);
        side.strip = new PaneStrip(this, label, [this, &side]() { collapseSide(side, false); });
    }

    void buildSidePanes()
    {
        buildSide(m_palettesSide, "collapse-palettes", wxT("Palettes"), [this](wxWindow* parent) -> wxWindow* {
            return m_palettes = new PalettePanel(parent);
        });
        buildSide(m_propertiesSide, "collapse-properties", wxT("Properties"), [this](wxWindow* parent) -> wxWindow* {
            return m_properties = new PropertiesPanel(parent);
        });
    }

    //! The toolbars and the panels can be dragged to other places, or out of the
    //! window; where they are is remembered
    void dockPanes()
    {
        m_aui.SetManagedWindow(this);
        m_aui.SetFlags(wxAUI_MGR_DEFAULT & ~wxAUI_MGR_TRANSPARENT_HINT & ~wxAUI_MGR_VENETIAN_BLINDS_HINT | wxAUI_MGR_RECTANGLE_HINT);
        m_aui.SetDockSizeConstraint(0.5, 0.5);
        std::map<int, int> rowEnd;
        for (ToolBar& b : m_bars) {
            const wxSize size = b.bar->GetBestSize();
            m_aui.AddPane(b.bar, wxAuiPaneInfo().Name(fromUtf8(b.id)).Caption(b.caption).ToolbarPane().Top().Row(b.row)
                          .Position(rowEnd[b.row]).LeftDockable(false).RightDockable(false).BestSize(size));
            if (b.row == PLAYER_ROW) {
                m_aui.GetPane(b.bar).Bottom().Row(0);
            }
            rowEnd[b.row] += size.x + TOOLBAR_GAP;
        }
        auto side = [this](Side& s, const wxString& name, const wxString& caption, int position) {
            m_aui.AddPane(s.pane, wxAuiPaneInfo().Name(name).Caption(caption).Left().Layer(0).Position(position)
                          .BestSize(PROPERTIES_WIDTH, 400).MinSize(180, 120).FloatingSize(PROPERTIES_WIDTH, 560).CloseButton(true)
                          .TopDockable(false).BottomDockable(false));
            m_aui.AddPane(s.strip, wxAuiPaneInfo().Name(name + wxT("-strip")).CaptionVisible(false).Left().Layer(1).Position(position)
                          .BestSize(STRIP_WIDTH, 100).MinSize(STRIP_WIDTH, 60).Floatable(false).Movable(false).PaneBorder(false).Hide());
        };
        side(m_palettesSide, wxT("palettes"), wxT("Palettes"), 0);
        side(m_propertiesSide, wxT("properties"), wxT("Properties"), 1);
        m_aui.AddPane(m_canvas, wxAuiPaneInfo().Name(wxT("score")).CenterPane().PaneBorder(false));
        m_aui.Update();
        m_defaultLayout = m_aui.SavePerspective();
        if (!m_savedLayout.empty()) {
            loadLayout(m_savedLayout);
        }
    }

    void loadLayout(const wxString& layout)
    {
        // a layout of an earlier version doesn't know the newer panes: these stay as they are
        std::vector<wxAuiPaneInfo> newer;
        wxAuiPaneInfoArray& panes = m_aui.GetAllPanes();
        for (size_t i = 0; i < panes.GetCount(); ++i) {
            if (layout.Find(wxT("name=") + panes[i].name + wxT(";")) == wxNOT_FOUND) {
                newer.push_back(panes[i]);
            }
        }
        m_aui.LoadPerspective(layout, false);
        for (const wxAuiPaneInfo& info : newer) {
            m_aui.GetPane(info.name) = info;
        }
        for (ToolBar& b : m_bars) {
            m_aui.GetPane(b.bar).BestSize(b.bar->GetBestSize()); // (it may have had fewer buttons)
        }
        m_aui.GetPane(m_canvas).Show();
        for (Side* side : { &m_palettesSide, &m_propertiesSide }) {
            side->strip->onRight = m_aui.GetPane(side->strip).dock_direction == wxAUI_DOCK_RIGHT;
        }
        m_aui.Update();
    }

    void saveLayout()
    {
        wxFileName::Mkdir(wxStandardPaths::Get().GetUserDataDir(), 0777, wxPATH_MKDIR_FULL);
        wxFileConfig settings(wxEmptyString, wxEmptyString, settingsFilePath(), wxEmptyString, wxCONFIG_USE_LOCAL_FILE);
        settings.Write(wxT("WindowLayout"), m_aui.SavePerspective());
        settings.Write(wxT("Export/Format"), static_cast<long>(m_export.format));
        settings.Write(wxT("Export/Dpi"), static_cast<long>(m_export.picture.dpi));
        settings.Write(wxT("Export/Transparent"), m_export.picture.transparent);
        settings.Write(wxT("Export/Grayscale"), m_export.picture.grayscale);
        settings.Write(wxT("Export/Trim"), m_export.picture.trim);
        settings.Write(wxT("Export/TrimMargin"), static_cast<long>(m_export.picture.trimMargin));
        settings.Write(wxT("Presentation/Pptx"), m_presentation.pptx);
        settings.Write(wxT("Presentation/Ppt"), m_presentation.ppt);
        settings.Write(wxT("Presentation/Pdf"), m_presentation.pdf);
        settings.Write(wxT("Presentation/Png"), m_presentation.png);
        settings.Write(wxT("Presentation/ChorusOnce"), m_presentation.chorusOnce);
        settings.Write(wxT("Presentation/Dpi"), static_cast<long>(m_presentation.dpi));
        settings.Write(wxT("Presentation/Font"), fromUtf8(m_presentation.font));
        settings.Write(wxT("Presentation/HeaderSize"), static_cast<long>(m_presentation.headerSize));
        settings.Write(wxT("Presentation/CreditsSize"), static_cast<long>(m_presentation.creditsSize));
        settings.Write(wxT("FoldedProperties"), m_properties->foldedSections());
        settings.Write(wxT("Volume"), static_cast<long>(m_volume));
        settings.Write(wxT("OpenPalettes"), m_palettes->openSections());
        settings.Flush();
    }

    // --- Export, slides ---------------------------------------------------------------

    void readExportSettings(wxFileConfig& settings)
    {
        long format = m_export.format, dpi = static_cast<long>(m_export.picture.dpi), margin = m_export.picture.trimMargin;
        settings.Read(wxT("Export/Format"), &format, format);
        settings.Read(wxT("Export/Dpi"), &dpi, dpi);
        settings.Read(wxT("Export/Transparent"), &m_export.picture.transparent, true);
        settings.Read(wxT("Export/Grayscale"), &m_export.picture.grayscale, false);
        settings.Read(wxT("Export/Trim"), &m_export.picture.trim, false);
        settings.Read(wxT("Export/TrimMargin"), &margin, margin);
        m_export.format = format >= 0 && format <= 2 ? static_cast<int>(format) : 0;
        m_export.picture.dpi = std::min(std::max(dpi, 32L), 1200L);
        m_export.picture.trimMargin = static_cast<int>(std::min(std::max(margin, 0L), 1000L));

        noqt::PresentationOptions& p = m_presentation;
        long pdpi = static_cast<long>(p.dpi), header = static_cast<long>(p.headerSize), credits = static_cast<long>(p.creditsSize);
        wxString font = fromUtf8(p.font);
        settings.Read(wxT("Presentation/Pptx"), &p.pptx, p.pptx);
        settings.Read(wxT("Presentation/Ppt"), &p.ppt, p.ppt);
        settings.Read(wxT("Presentation/Pdf"), &p.pdf, p.pdf);
        settings.Read(wxT("Presentation/Png"), &p.png, p.png);
        settings.Read(wxT("Presentation/ChorusOnce"), &p.chorusOnce, p.chorusOnce);
        settings.Read(wxT("Presentation/Dpi"), &pdpi, pdpi);
        settings.Read(wxT("Presentation/Font"), &font, font);
        settings.Read(wxT("Presentation/HeaderSize"), &header, header);
        settings.Read(wxT("Presentation/CreditsSize"), &credits, credits);
        p.dpi = std::min(std::max(pdpi, 50L), 1200L);
        p.font = font.empty() ? p.font : toUtf8(font);
        p.headerSize = std::min(std::max(header, 4L), 72L);
        p.creditsSize = std::min(std::max(credits, 4L), 72L);
    }

    void exportScore()
    {
        const int pageCount = static_cast<int>(m_doc->pageCount());
        if (pageCount < 1) {
            return;
        }
        ExportDialog dlg(this, m_export, pageCount);
        if (dlg.ShowModal() != wxID_OK) {
            return;
        }
        m_export = dlg.settings();
        const int first = m_export.allPages ? 1 : m_export.firstPage;
        const int last = m_export.allPages ? pageCount : m_export.lastPage;
        static const wxChar* const EXTENSIONS[] = { wxT("pdf"), wxT("png"), wxT("svg") };
        const wxString ext = EXTENSIONS[m_export.format];
        const bool pictures = m_export.format != ExportSettings::Pdf;

        wxFileName name(m_path.empty() ? documentName() : m_path);
        name.SetExt(ext);
        wxFileDialog files(this, pictures ? wxT("Export Pictures (the page number is added to the name)") : wxT("Export"), m_lastDir,
                           name.GetFullName(), wxString::Format(wxT("%s files (*.%s)|*.%s"), ext.Upper().c_str(), ext.c_str(), ext.c_str()),
                           pictures ? wxFD_SAVE : wxFD_SAVE | wxFD_OVERWRITE_PROMPT);
        if (files.ShowModal() != wxID_OK) {
            return;
        }
        wxFileName chosen(files.GetPath());
        if (chosen.GetExt().Lower() != ext) {
            // (a name may have dots of its own)
            chosen.SetFullName(chosen.GetFullName() + wxT(".") + ext);
        }

        // pictures: "Name-1.png", "Name-2.png"... as MuseScore's
        std::vector<wxString> paths;
        wxArrayString existing;
        if (pictures) {
            for (int p = first; p <= last; ++p) {
                wxFileName file(chosen);
                file.SetName(chosen.GetName() + wxString::Format(wxT("-%d"), p));
                paths.push_back(file.GetFullPath());
                if (wxFileName::FileExists(file.GetFullPath())) {
                    existing.Add(file.GetFullName());
                }
            }
            if (!existing.empty()) {
                wxString list = existing[0];
                if (existing.size() > 1) {
                    list += wxString::Format(wxT(" and %d more"), static_cast<int>(existing.size()) - 1);
                }
                if (wxMessageBox(list + wxT("\n\nalready there. Replace?"), APP_NAME, wxYES_NO | wxICON_QUESTION, this) != wxYES) {
                    return;
                }
            }
        }
        m_lastDir = chosen.GetPath();
        std::string error;
        bool ok = true;
        wxString done = chosen.GetFullName();
        {
            wxBusyCursor busy;
            if (!pictures) {
                ok = m_doc->exportPdf(toUtf8(chosen.GetFullPath()), static_cast<size_t>(first - 1), static_cast<size_t>(last - 1), error);
            }
            for (size_t i = 0; ok && i < paths.size(); ++i) {
                SetStatusText(wxString::Format(wxT("Exporting page %d of %d..."), first + static_cast<int>(i), last), 0);
                GetStatusBar()->Update();
                const size_t page = static_cast<size_t>(first - 1) + i;
                ok = m_export.format == ExportSettings::Png ? m_doc->exportPng(toUtf8(paths[i]), page, m_export.picture, error)
                     : m_doc->exportSvg(toUtf8(paths[i]), page, error);
                done = wxFileName(paths[i]).GetFullName();
            }
        }
        if (!ok) {
            wxMessageBox(wxT("Can't export ") + done + wxT("\n\n") + fromUtf8(error), APP_NAME, wxOK | wxICON_ERROR, this);
            updateStatus();
            return;
        }
        SetStatusText(paths.size() > 1 ? wxString::Format(wxT("Exported %d pictures"), static_cast<int>(paths.size())) : wxT("Exported ") + done, 0);
    }

    //! File > Export Presentation (a slides score), as tools/hymnal/slides2ppt
    void exportPresentation()
    {
        if (!m_doc || !m_doc->isSlides()) {
            return;
        }
        const wxString title = fromUtf8(m_doc->slidesTitle());
        PresentationDialog dlg(this, m_presentation, m_path.empty() ? m_lastDir : wxFileName(m_path).GetPath(), title);
        if (dlg.ShowModal() != wxID_OK) {
            return;
        }
        m_presentation = dlg.options();
        const wxString folder = dlg.folder();
        if (!wxFileName::DirExists(folder)) {
            wxMessageBox(wxT("There's no folder\n\n") + folder, APP_NAME, wxOK | wxICON_ERROR, this);
            return;
        }
        std::vector<std::string> written;
        std::string error;
        bool ok = false;
        {
            wxBusyCursor busy;
            SetStatusText(wxT("Making the presentation..."), 0);
            GetStatusBar()->Update();
            ok = m_doc->exportPresentation(m_presentation, toUtf8(folder), written, error);
        }
        updateStatus();
        if (!ok) {
            wxMessageBox(wxT("Can't make the presentation\n\n") + fromUtf8(error), APP_NAME, wxOK | wxICON_ERROR, this);
            return;
        }
        m_lastDir = folder;
        SetStatusText(written.size() == 1 ? wxT("Exported ") + wxFileName(fromUtf8(written[0])).GetFullName()
                      : wxString::Format(wxT("Exported %d files to "), static_cast<int>(written.size())) + folder, 0);
    }

    void convertToSlides()
    {
        SlidesDialog dlg(this, m_doc->slidesInfo(), m_slides, m_slidesSize);
        if (dlg.ShowModal() != wxID_OK) {
            return;
        }
        noqt::SlidesOptions options;
        if (!dlg.read(options)) {
            return;
        }
        m_slides = options; // for the rest of the session
        m_slidesSize = dlg.size();
        static const wxChar* const SUFFIXES[] = { wxT(" 16x9"), wxT(" 4x3"), wxT(" slides") };
        wxFileName name(m_path.empty() ? documentName() : m_path);
        wxFileDialog files(this, wxT("Save the Slides As"), m_lastDir, name.GetName() + SUFFIXES[m_slidesSize] + wxT(".mscz"),
                           wxT("MuseScore files (*.mscz)|*.mscz"), wxFD_SAVE | wxFD_OVERWRITE_PROMPT);
        if (files.ShowModal() != wxID_OK) {
            return;
        }
        wxString path = files.GetPath();
        if (wxFileName(path).GetExt().Lower() != wxT("mscz")) {
            path += wxT(".mscz");
        }
        if (!m_path.empty() && wxFileName(path).SameAs(wxFileName(m_path))) {
            wxMessageBox(wxT("That would replace the score itself. Choose another name for the slides."), APP_NAME,
                         wxOK | wxICON_WARNING, this);
            return;
        }
        std::string error;
        bool ok = false;
        {
            wxBusyCursor busy;
            SetStatusText(wxT("Making the slides..."), 0);
            GetStatusBar()->Update();
            ok = m_doc->saveSlides(options, toUtf8(path), error);
        }
        m_canvas->documentChanged();
        updateStatus();
        if (!ok) {
            wxMessageBox(wxT("Can't make the slides\n\n") + fromUtf8(error), APP_NAME, wxOK | wxICON_ERROR, this);
            return;
        }
        // opened, as in MuseScore; this score is saved first if need be
        const wxString original = m_path;
        if (confirmDiscard()) {
            if (openFile(path) && !original.empty()) {
                // File > Close on the slides opens this score again (to make the other size next)
                m_slidesDoc = m_doc.get();
                m_slidesOrigin = original;
            }
        } else {
            SetStatusText(wxT("Saved ") + wxFileName(path).GetFullName(), 0);
        }
    }

    // --- Style, score properties -----------------------------------------------------

    void editStyle(const wxString& page)
    {
        StyleDialog dlg(this, *m_doc, page.empty() ? m_stylePage : page, [this]() { afterChange(true); });
        const bool keep = dlg.ShowModal() == wxID_OK;
        m_stylePage = dlg.page();
        m_doc->endStyleEdit(keep);
        afterChange(true);
    }

    void editScoreProperties()
    {
        ScorePropertiesDialog dlg(this, m_doc->scoreProperties());
        if (dlg.ShowModal() == wxID_OK) {
            m_doc->setScoreProperties(dlg.properties(), dlg.fillTitleFrame());
            afterChange(true);
        }
    }

    void loadStyle()
    {
        wxFileDialog dlg(this, wxT("Load Style"), m_lastDir, wxEmptyString, wxT("Style files (*.mss)|*.mss|All files (*.*)|*.*"),
                         wxFD_OPEN | wxFD_FILE_MUST_EXIST);
        std::string error;
        if (dlg.ShowModal() != wxID_OK) {
            return;
        }
        if (!m_doc->loadStyle(toUtf8(dlg.GetPath()), error)) {
            wxMessageBox(wxT("Can't load ") + dlg.GetPath() + wxT("\n\n") + fromUtf8(error), APP_NAME, wxOK | wxICON_ERROR, this);
        }
        afterChange(true);
    }

    void saveStyle()
    {
        wxFileDialog dlg(this, wxT("Save Style"), m_lastDir, documentName() + wxT(".mss"), wxT("Style files (*.mss)|*.mss"),
                         wxFD_SAVE | wxFD_OVERWRITE_PROMPT);
        std::string error;
        if (dlg.ShowModal() == wxID_OK && !m_doc->saveStyle(toUtf8(dlg.GetPath()), error)) {
            wxMessageBox(wxT("Can't save ") + dlg.GetPath() + wxT("\n\n") + fromUtf8(error), APP_NAME, wxOK | wxICON_ERROR, this);
        }
    }

    void toggleShown(bool& shown, const wxString& name)
    {
        toggleSetting(shown, name);
        applyShown();
        if (m_doc) {
            m_canvas->documentChanged();
        }
    }

    void applyShown()
    {
        // (a newly opened score shows everything)
        if (m_doc) {
            m_doc->setAutoVerseNumbers(m_autoVerseNumbers);
            m_doc->setFollowSoprano(m_followSoprano);
            m_doc->setShown(m_showInvisible, m_showFormatting, m_showFrames);
        }
    }

    // --- Right-click menus ----------------------------------------------------------

    //! The commands for what is selected (or, editing a text, for the text), at a
    //! client position of the score. Items are the menus' actions, so they work and are
    //! enabled as there.
    void showContextMenu(const wxPoint& at)
    {
        if (!m_doc) {
            return;
        }
        m_textFormat = m_doc->textFormat(); // (the text items show it)
        wxMenu menu;
        auto item = [this](wxMenu& m, const char* id) {
            const Action& a = action(id);
            if (!a.run) {
                return;
            }
            if (a.checked) {
                m.AppendCheckItem(a.menuId, a.label, helpText(a));
                m.Check(a.menuId, a.checked());
            } else {
                m.Append(a.menuId, a.label, helpText(a));
            }
            m.Enable(a.menuId, !a.enabled || a.enabled());
        };
        auto items = [&item](wxMenu& m, std::initializer_list<const char*> ids) {
            for (const char* id : ids) {
                item(m, id);
            }
        };
        auto separator = [](wxMenu& m) {
            const size_t n = m.GetMenuItemCount();
            if (n > 0 && !m.FindItemByPosition(n - 1)->IsSeparator()) {
                m.AppendSeparator();
            }
        };
        // the actions of a menu category ("Notes/Duration"...), as a submenu
        auto submenu = [this](wxMenu& m, const wxString& label, const wxString& category) {
            wxMenu* sub = new wxMenu;
            for (const Action& a : m_actions) {
                if (a.category == category && a.inMenu) {
                    if (a.checked) {
                        sub->AppendCheckItem(a.menuId, a.label, helpText(a));
                        sub->Check(a.menuId, a.checked());
                    } else {
                        sub->Append(a.menuId, a.label, helpText(a));
                    }
                    sub->Enable(a.menuId, !a.enabled || a.enabled());
                }
            }
            m.Append(wxID_ANY, label, sub);
        };
        // Add: lyrics and the notation of the Add menu's submenus
        auto addMenu = [this, &item](wxMenu& m) {
            wxMenu* add = new wxMenu;
            item(*add, "lyrics");
            std::map<wxString, wxMenu*> subs;
            for (const Action& a : m_actions) {
                if (!a.inMenu || !a.category.StartsWith(wxT("Add/"))) {
                    continue;
                }
                wxMenu*& sub = subs[a.category];
                if (!sub) {
                    sub = new wxMenu;
                    add->Append(wxID_ANY, a.category.AfterFirst(wxT('/')), sub);
                }
                sub->Append(a.menuId, a.label, helpText(a));
                sub->Enable(a.menuId, !a.enabled || a.enabled());
            }
            m.Append(wxID_ANY, wxT("&Add"), add);
        };
        auto clipboard = [&](bool cut) {
            if (cut) {
                item(menu, "cut");
            }
            items(menu, { "copy", "paste", "delete" });
        };
        auto look = [&]() {
            separator(menu);
            items(menu, { "select-similar", "select-similar-staff" });
            separator(menu);
            items(menu, { "toggle-visible", "reset-shapes" });
            separator(menu);
            item(menu, "properties");
        };

        const std::string kind = m_doc->selectionKind();
        if (m_doc->isEditingText()) {
            submenu(menu, wxT("&Text Format"), wxT("Format/Text"));
            separator(menu);
            item(menu, "finish-text");
        } else if (kind == "Note" || kind == "Rest") {
            const bool note = kind == "Note";
            clipboard(true);
            separator(menu);
            if (note) {
                items(menu, { "pitch-up", "pitch-down", "octave-up", "octave-down" });
                separator(menu);
            }
            submenu(menu, wxT("D&uration"), wxT("Notes/Duration"));
            items(menu, { "dot", "double-duration", "halve-duration" });
            if (note) {
                wxMenu* accidentals = new wxMenu;
                items(*accidentals, { "sharp", "flat", "natural", "double-sharp", "double-flat" });
                menu.Append(wxID_ANY, wxT("A&ccidental"), accidentals);
            }
            submenu(menu, wxT("&Voice"), wxT("Notes/Voice"));
            separator(menu);
            if (note) {
                items(menu, { "tie", "slur", "flip", "double-stem", "implode" });
                separator(menu);
            }
            items(menu, { "toggle-break-beams", "auto-beams" });
            separator(menu);
            addMenu(menu);
            look();
        } else if (kind == "range" || kind == "list") {
            clipboard(true);
            if (kind == "range") {
                item(menu, "time-delete");
                separator(menu);
                wxMenu* measures = new wxMenu;
                items(*measures, { "insert-measure", "insert-measures", "append-measures", "delete-measures", "split-measure",
                                   "split-measures-at", "join-measures" });
                menu.Append(wxID_ANY, wxT("&Measures"), measures);
                items(menu, { "system-break", "page-break" });
                separator(menu);
                items(menu, { "slur", "implode", "double-stem" });
                submenu(menu, wxT("D&uration"), wxT("Notes/Duration"));
                submenu(menu, wxT("&Voice"), wxT("Notes/Voice"));
                separator(menu);
                addMenu(menu);
            } else {
                separator(menu);
                item(menu, "flip");
            }
            look();
        } else if (kind == "Lyrics" || kind == "Text") {
            item(menu, "edit-text");
            separator(menu);
            clipboard(true);
            separator(menu);
            submenu(menu, wxT("&Text Format"), wxT("Format/Text"));
            look();
        } else if (!kind.empty()) {
            // a slur, tie, stem, beam, articulation, dynamic...
            clipboard(false);
            separator(menu);
            item(menu, "flip");
            look();
        } else {
            items(menu, { "paste", "select-all" });
            separator(menu);
            items(menu, { "append-measures", "insert-measures" });
            separator(menu);
            items(menu, { "style", "page-settings", "score-properties" });
            separator(menu);
            submenu(menu, wxT("S&how"), wxT("View/Show"));
        }
        if (menu.GetMenuItemCount() > 0) {
            m_canvas->PopupMenu(&menu, at);
        }
        updateStatus();
    }

    //! Edits the selected text or lyric (Edit Text, F2), as a double click on it does
    void editSelectedText()
    {
        const std::vector<noqt::PageRect> rects = m_doc->selectionRects();
        if (rects.empty()) {
            return;
        }
        const noqt::PageRect& r = rects.front();
        m_doc->editTextAt(r.page, r.x + r.width / 2, r.y + r.height / 2);
        afterChange(false);
    }

    void startLyrics()
    {
        const size_t revision = m_doc->revision();
        if (!m_doc->startLyrics()) {
            SetStatusText(wxT("Select a note or rest to add lyrics to"), 0);
        }
        afterChange(m_doc->revision() != revision);
    }

    void afterChange(bool scoreChanged)
    {
        if (scoreChanged) {
            stopPlaying(); // what is playing is no longer the score
        }
        if (scoreChanged) {
            m_canvas->documentChanged();
        } else {
            m_canvas->Refresh();
        }
        const noqt::InputCursor cursor = m_doc->inputCursor();
        if (cursor.visible) {
            m_canvas->showRect(cursor.rect);
        } else {
            const std::vector<noqt::PageRect> rects = m_doc->selectionRects();
            if (!rects.empty()) {
                m_canvas->showRect(rects.back());
            }
        }
        updateTitle();
        updateStatus();
    }

    // --- File ---------------------------------------------------------------------

    void updateTitle()
    {
        if (!m_doc) {
            SetTitle(APP_NAME);
            return;
        }
        SetTitle((m_doc->isModified() ? wxT("*") : wxT("")) + documentName() + wxT(" - ") + APP_NAME);
    }

    //! The score's title, else its file name, else "Untitled" (a new score)
    wxString documentName() const
    {
        wxString name = m_doc ? fromUtf8(m_doc->title()) : wxString();
        if (name.empty()) {
            name = wxFileName(m_path).GetName();
        }
        return name.empty() ? wxString(wxT("Untitled")) : name;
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
        // a new score is offered under its title
        wxFileName name(m_path.empty() ? documentName() : m_path);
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
        const wxString name = m_path.empty() ? documentName() : wxFileName(m_path).GetFullName();
        const int answer = wxMessageBox(wxT("Save changes to ") + name + wxT("?"), APP_NAME,
                                        wxYES_NO | wxCANCEL | wxICON_QUESTION, this);
        if (answer == wxYES) {
            return save();
        }
        return answer == wxNO;
    }

    void onNew()
    {
        if (!confirmDiscard()) {
            return;
        }
        NewScoreDialog dlg(this, defaultTemplatePath(), m_lastDir);
        if (dlg.ShowModal() != wxID_OK) {
            return;
        }
        std::string error;
        std::unique_ptr<noqt::Document> doc;
        {
            wxBusyCursor busy;
            doc = noqt::Document::create(dlg.options(), error);
        }
        if (!doc) {
            wxMessageBox(wxT("Can't create the score\n\n") + fromUtf8(error), APP_NAME, wxOK | wxICON_ERROR, this);
            return;
        }
        stopPlaying();
        m_properties->setDocument(nullptr);
        m_canvas->setDocument(nullptr);
        m_doc = std::move(doc);
        forgetSlidesOrigin();
        applyShown();
        m_path.clear(); // File > Save asks for a name
        forgetPlayback();
        m_canvas->setDocument(m_doc.get());
        m_properties->setDocument(m_doc.get());
        updateTitle();
        m_canvas->SetFocus();
    }

    //! Append Measures... / Insert Measures...: asks how many
    void addMeasures(bool beforeSelection)
    {
        if (!m_doc) {
            return;
        }
        const long count = wxGetNumberFromUser(beforeSelection ? wxT("Number of measures to insert before the selection:")
                                               : wxT("Number of measures to add at the end of the score:"),
                                               wxT("Measures:"), beforeSelection ? wxT("Insert Measures") : wxT("Append Measures"),
                                               1, 1, 999, this);
        if (count < 1) {
            return; // cancelled
        }
        const size_t revision = m_doc->revision();
        m_doc->addMeasures(static_cast<int>(count), beforeSelection);
        afterChange(m_doc->revision() != revision);
    }

    void onOpen()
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

    void onCloseScore()
    {
        if (!confirmDiscard()) {
            return;
        }
        const wxString origin = m_doc && m_doc.get() == m_slidesDoc ? m_slidesOrigin : wxString();
        stopPlaying();
        m_properties->setDocument(nullptr);
        m_canvas->setDocument(nullptr);
        m_doc.reset();
        forgetSlidesOrigin();
        m_path.clear();
        updateTitle();
        updateStatus();
        // slides made by Convert to Slides: back to the score they were made from
        if (!origin.empty() && wxFileName::FileExists(origin)) {
            openFile(origin);
        }
    }

    void forgetSlidesOrigin()
    {
        m_slidesDoc = nullptr;
        m_slidesOrigin.clear();
    }

    void OnIdle(wxIdleEvent& event)
    {
        updateTextFormat();
        updatePlayer();
        if (m_focusPaletteSearch) {
            m_focusPaletteSearch = false;
            m_palettes->focusSearch();
        }
        event.Skip();
    }

    void OnCloseWindow(wxCloseEvent& event)
    {
        if (event.CanVeto() && !confirmDiscard()) {
            event.Veto();
            return;
        }
        stopPlaying();
        detach();
        Destroy();
    }

    //! Before the frame goes: its child windows are destroyed after its members, and
    //! still get events then (losing the focus, painting), so they mustn't use the
    //! score or call back any more
    void detach()
    {
        saveLayout();
        m_canvas->onViewChanged = nullptr;
        m_canvas->onShortcut = nullptr;
        m_canvas->onTextKey = nullptr;
        m_canvas->onSelectionChanged = nullptr;
        m_canvas->onEdited = nullptr;
        m_canvas->onContextMenu = nullptr;
        m_properties->onChanged = nullptr;
        m_properties->onDone = nullptr;
        m_properties->setDocument(nullptr);
        m_canvas->setDocument(nullptr);
        m_doc.reset();
        m_aui.UnInit();
    }

    void onAbout()
    {
        wxMessageBox(APP_NAME + wxString::Format(wxT(", build %d"), COMPOSER_BUILD) + wxT("\nBuilt ") + fromUtf8(COMPOSER_BUILT)
                     + wxT("\n\nMuseScore's engraving engine, without Qt.\n")
                     + wxT("Rendering: FreeType\nInterface: ") + wxString(wxVERSION_STRING),
                     wxT("About ") + APP_NAME, wxOK | wxICON_INFORMATION, this);
    }

    // --- View ---------------------------------------------------------------------

    void updateStatus()
    {
        if (m_doc) {
            const int page = m_canvas->visiblePage();
            wxString first = wxString::Format(wxT("Page %d of %d"), page + 1, static_cast<int>(m_doc->pageCount()));
            if (m_doc->isNoteInputMode()) {
                first += wxT("    Note input: ") + fromUtf8(m_doc->inputStateDescription());
            } else if (m_doc->hasSelection()) {
                first += wxT("    Selected: ") + fromUtf8(m_doc->selectionDescription());
                if (!m_doc->handles().empty()) {
                    first += wxT("  (drag the squares; the arrows move the filled one, Tab picks another)");
                }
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

    void OnZoomSelected(wxCommandEvent& e) { applyZoomText(e.GetString()); m_canvas->SetFocus(); }
    void OnZoomEntered(wxCommandEvent&) { applyZoomText(m_zoomCombo->GetValue()); m_canvas->SetFocus(); }

    std::unique_ptr<audio::Output> m_audio; // opened when first needed
    noqt::Playback m_playback;
    bool m_playing = false;
    bool m_playWhileEditing = true;
    bool m_justIntonation = true;
    bool m_autoVerseNumbers = true;
    bool m_shiftSpaceBack = true;       // in lyrics, Shift+Space: the previous note (else as Space)
    bool m_followSoprano = false;       // note input follows the soprano's rhythm (not remembered)
    bool m_showInvisible = true;
    wxAuiManager m_aui;
    wxString m_savedLayout;
    wxString m_defaultLayout;
    wxString m_stylePage;
    ExportSettings m_export;
    noqt::PresentationOptions m_presentation;
    // Convert to Slides opened these slides (still open) from this score, to go back to it on Close
    const noqt::Document* m_slidesDoc = nullptr;
    wxString m_slidesOrigin;
    noqt::SlidesOptions m_slides;  // as last used
    int m_slidesSize = SlidesDialog::Wide;
    PropertiesPanel* m_properties = nullptr;
    PalettePanel* m_palettes = nullptr;
    Side m_palettesSide;
    Side m_propertiesSide;
    bool m_focusPaletteSearch = false;
    size_t m_textSignature = 0;
    wxString m_shownFont, m_shownSize;
    bool m_refreshTextBoxes = true;
    noqt::TextFormat m_textFormat;  // as of the last idle time
    wxChoice* m_textStyleChoice = nullptr;
    wxComboBox* m_fontCombo = nullptr;
    wxComboBox* m_fontSizeCombo = nullptr;
    wxSlider* m_positionSlider = nullptr;
    wxStaticText* m_positionText = nullptr;
    wxComboBox* m_tempoCombo = nullptr;
    wxSlider* m_volumeSlider = nullptr;
    size_t m_playbackRevision = 0;  // of the score m_playback is of
    size_t m_positionSignature = 0;
    double m_playFrom = 0.0, m_playLead = 0.0, m_playSpeed = 1.0; // of what is playing
    double m_speed = 1.0;
    double m_loopStart = 0.0, m_loopEnd = 0.0;
    bool m_loop = false;
    bool m_metronome = false;
    bool m_countIn = false;
    bool m_paused = false;          // or a place to play from was chosen
    double m_pausedAt = 0.0;
    size_t m_pausedSelection = 0;
    bool m_seeking = false;         // the slider is being moved
    bool m_volumeMoved = false;
    int m_volume = 100;
    wxTimer m_playerTimer;
    std::vector<ToolBar> m_bars;
    bool m_showFormatting = true;
    bool m_showFrames = true;
    noqt::SplitMeasuresOptions m_split; // as last used
    bool m_splitAsked = false;
    wxTimer m_playTimer;
    ScoreCanvas* m_canvas = nullptr;
    wxComboBox* m_zoomCombo = nullptr;
    std::unique_ptr<noqt::Document> m_doc;
    wxString m_path;
    wxString m_lastDir;
    std::vector<Action> m_actions;
    Keymap m_keymap;

    DECLARE_EVENT_TABLE()
};

BEGIN_EVENT_TABLE(MainFrame, wxFrame)
    EVT_MENU_RANGE(ID_ACTION_FIRST, ID_ACTION_LAST, MainFrame::OnAction)
    EVT_UPDATE_UI_RANGE(ID_ACTION_FIRST, ID_ACTION_LAST, MainFrame::OnUpdateAction)
    EVT_CLOSE(MainFrame::OnCloseWindow)
    EVT_COMBOBOX(ID_ZOOM_COMBO, MainFrame::OnZoomSelected)
    EVT_TEXT_ENTER(ID_ZOOM_COMBO, MainFrame::OnZoomEntered)
    EVT_TIMER(ID_PLAY_TIMER, MainFrame::OnPlayTimer)
    EVT_TIMER(ID_PLAYER_TIMER, MainFrame::OnPlayerTimer)
    EVT_SLIDER(ID_POSITION, MainFrame::OnPositionSlider)
    EVT_SLIDER(ID_VOLUME, MainFrame::OnVolumeSlider)
    EVT_COMBOBOX(ID_TEMPO, MainFrame::OnTempoSelected)
    EVT_TEXT_ENTER(ID_TEMPO, MainFrame::OnTempoEntered)
    EVT_CHOICE(ID_TEXT_STYLE, MainFrame::OnTextStyle)
    EVT_COMBOBOX(ID_FONT, MainFrame::OnFontSelected)
    EVT_TEXT_ENTER(ID_FONT, MainFrame::OnFontEntered)
    EVT_COMBOBOX(ID_FONT_SIZE, MainFrame::OnFontSizeSelected)
    EVT_TEXT_ENTER(ID_FONT_SIZE, MainFrame::OnFontSizeEntered)
    EVT_IDLE(MainFrame::OnIdle)
END_EVENT_TABLE()

// --- App -------------------------------------------------------------------

class ComposerApp : public wxApp
{
public:
    //! Windows sends the mouse wheel to the window with the focus, wherever the mouse is:
    //! here it goes to the scrolled window under the mouse instead (the score, the palettes,
    //! the properties), as on Linux
    int FilterEvent(wxEvent& event) override
    {
#ifdef __WXMSW__
        if (event.GetEventType() == wxEVT_MOUSEWHEEL && !m_inWheel) {
            wxWindow* target = wxDynamicCast(event.GetEventObject(), wxWindow);
            wxWindow* under = wxFindWindowAtPoint(wxGetMousePosition());
            // (not when the mouse is over the window that has it, e.g. a focused list)
            for (wxWindow* w = under; w && target; w = w->IsTopLevel() ? NULL : w->GetParent()) {
                if (w == target) {
                    return -1;
                }
            }
            for (wxWindow* w = under; w; w = w->IsTopLevel() ? NULL : w->GetParent()) {
                if (wxDynamicCast(w, wxScrolledWindow)) {
                    wxMouseEvent wheel(*static_cast<wxMouseEvent*>(&event));
                    wheel.SetEventObject(w);
                    wheel.SetId(w->GetId());
                    const wxPoint at = w->ScreenToClient(wxGetMousePosition());
                    wheel.m_x = at.x;
                    wheel.m_y = at.y;
                    m_inWheel = true;
                    w->GetEventHandler()->ProcessEvent(wheel);
                    m_inWheel = false;
                    return 1;
                }
            }
        }
#endif
        return -1;
    }

    bool OnInit() override
    {
        // The keyboard shortcuts file goes in this app's user data folder
        SetAppName(wxT("Composer"));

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

private:
    bool m_inWheel = false;
};

IMPLEMENT_APP(ComposerApp)

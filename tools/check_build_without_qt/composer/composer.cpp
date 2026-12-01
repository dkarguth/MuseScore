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
#include <wx/fileconf.h>
#include <wx/filename.h>
#include <wx/numdlg.h>
#include <wx/stdpaths.h>
#include <wx/aui/aui.h>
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
#include "newscoredialog.h"
#include "slidesdialog.h"
#include "splitmeasuresdialog.h"
#include "styledialog.h"
#include "propertiespanel.h"
#include "scorepropertiesdialog.h"
#include "shortcuts.h"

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
// Note input cursor, per voice (MuseScore's voice colours)
const wxColour VOICE_COLOURS[4] = { wxColour(0, 101, 191), wxColour(0, 127, 0), wxColour(197, 63, 0), wxColour(195, 25, 137) };

// Playback position (MuseScore's playback cursor blue)
const wxColour PLAY_CURSOR_COLOUR(51, 153, 255);

const wxString APP_NAME = wxT("Composer");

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

        // Text editing: the cursor (as MuseScore draws it: a bar in the text's colour)
        noqt::PageRect caret;
        if (m_doc->textCursorRect(caret) && caret.page < m_pageRects.size()) {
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

    //! A double click on a lyric edits it, as in MuseScore
    void OnLeftDClick(wxMouseEvent& event)
    {
        if (!m_doc) {
            return;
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
    EVT_KEY_DOWN(ScoreCanvas::OnKeyDown)
    EVT_CHAR(ScoreCanvas::OnChar)
END_EVENT_TABLE()

// --- MainFrame -------------------------------------------------------------

namespace {
// Every action gets a menu/tool id in this range
const int PROPERTIES_WIDTH = 330;
const int STRIP_WIDTH = 18;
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
}

// Icons are drawn at this size (the icon font's design size) in a square bitmap
const int ICON_PIXELS = 16;
const int ICON_BOX = 20;

const long TOOLBAR_STYLE = wxTB_HORIZONTAL | wxTB_FLAT | wxTB_NODIVIDER | wxTB_NOALIGN;

//! A toolbar icon, and its disabled form, from a glyph of the icon font.
//! Windows (wx 2.8 on Windows 2000 has no alpha in toolbars): drawn on the button
//! face colour, with a mask; the disabled form is embossed, as classic Windows
//! greys out icons. Elsewhere: alpha.
void makeIcon(uint32_t code, const wxColour& colour, bool paletteMode, wxBitmap& normal, wxBitmap& disabled)
{
    static const wxString fontPath = fromUtf8(noqt::resourcePath("src/framework/ui/data/MusescoreIcon.ttf"));
    std::vector<uint8_t> coverage;
    noqt::renderGlyph(toUtf8(fontPath), code, ICON_PIXELS, ICON_BOX, coverage); // missing: an empty icon
    if (paletteMode) {
        // no anti-aliasing: blended colours aren't in a 256-colour palette
        for (uint8_t& c : coverage) {
            c = c >= 128 ? 255 : 0;
        }
    }
    auto at = [&coverage](int x, int y) -> int {
        return x < 0 || y < 0 || x >= ICON_BOX || y >= ICON_BOX ? 0 : coverage[static_cast<size_t>(y * ICON_BOX + x)];
    };

#ifdef __WXMSW__
    const wxColour face = wxSystemSettings::GetColour(wxSYS_COLOUR_BTNFACE);
    const unsigned char MASK_R = 255, MASK_G = 0, MASK_B = 255;
    // layers: (colour, dx, dy, threshold): painted in order over the button face
    struct Layer {
        wxColour colour;
        int dx, dy;
        bool solid;
    };
    auto paint = [&](const std::vector<Layer>& layers) {
        wxImage img(ICON_BOX, ICON_BOX, false);
        for (int y = 0; y < ICON_BOX; ++y) {
            for (int x = 0; x < ICON_BOX; ++x) {
                double r = face.Red(), g = face.Green(), b = face.Blue();
                bool ink = false;
                for (const Layer& l : layers) {
                    int a = at(x - l.dx, y - l.dy);
                    if (l.solid) {
                        a = a >= 96 ? 255 : 0;
                    }
                    if (a == 0) {
                        continue;
                    }
                    ink = true;
                    const double t = a / 255.0;
                    r = r * (1 - t) + l.colour.Red() * t;
                    g = g * (1 - t) + l.colour.Green() * t;
                    b = b * (1 - t) + l.colour.Blue() * t;
                }
                if (ink) {
                    img.SetRGB(x, y, static_cast<unsigned char>(r + 0.5), static_cast<unsigned char>(g + 0.5),
                               static_cast<unsigned char>(b + 0.5));
                } else {
                    img.SetRGB(x, y, MASK_R, MASK_G, MASK_B);
                }
            }
        }
        img.SetMaskColour(MASK_R, MASK_G, MASK_B);
        return wxBitmap(img);
    };
    normal = paint({ { colour, 0, 0, false } });
    disabled = paint({ { wxSystemSettings::GetColour(wxSYS_COLOUR_3DHIGHLIGHT), 1, 1, true },
                       { wxSystemSettings::GetColour(wxSYS_COLOUR_3DSHADOW), 0, 0, true } });
#else
    auto paint = [&](const wxColour& c, double opacity) {
        wxImage img(ICON_BOX, ICON_BOX, false);
        img.InitAlpha();
        for (int y = 0; y < ICON_BOX; ++y) {
            for (int x = 0; x < ICON_BOX; ++x) {
                img.SetRGB(x, y, c.Red(), c.Green(), c.Blue());
                img.SetAlpha(x, y, static_cast<unsigned char>(at(x, y) * opacity + 0.5));
            }
        }
        return wxBitmap(img);
    };
    normal = paint(colour, 1.0);
    disabled = paint(wxSystemSettings::GetColour(wxSYS_COLOUR_GRAYTEXT), 0.6);
#endif
}
}

class MainFrame : public wxFrame
{
public:
    MainFrame()
        : wxFrame(NULL, wxID_ANY, APP_NAME, wxDefaultPosition, wxSize(900, 1000))
    {
        wxString foldedProperties;
        m_lastDir = defaultScoresDir();
        m_playTimer.SetOwner(this, ID_PLAY_TIMER);
        {
            wxFileConfig settings(wxEmptyString, wxEmptyString, settingsFilePath(), wxEmptyString, wxCONFIG_USE_LOCAL_FILE);
            settings.Read(wxT("PlayWhileEditing"), &m_playWhileEditing, true);
            settings.Read(wxT("JustIntonation"), &m_justIntonation, true);
            settings.Read(wxT("AutoVerseNumbers"), &m_autoVerseNumbers, true);
            settings.Read(wxT("ShowInvisible"), &m_showInvisible, true);
            readExportSettings(settings);
            settings.Read(wxT("WindowLayout"), &m_savedLayout, wxEmptyString);
            settings.Read(wxT("FoldedProperties"), &foldedProperties, wxEmptyString);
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

        // Toolbars, one per row above the score (in the sizer, not the frame's
        // own toolbar, so View > Toolbars can hide each)
        wxToolBar* tb = new wxToolBar(this, wxID_ANY, wxDefaultPosition, wxDefaultSize, TOOLBAR_STYLE);
        m_standardBar = tb;
        auto artTool = [this, tb](const char* id, const wxArtID& art) {
            const Action& a = action(id);
            tb->AddTool(a.menuId, shortcuts::plainLabel(a.label), wxArtProvider::GetBitmap(art, wxART_TOOLBAR), wxNullBitmap,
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

        m_noteInputBar = buildNoteInputBar();

        const int widths[] = { -1, 190, 80 };
        CreateStatusBar(3);
        SetStatusWidths(3, widths);

        m_canvas = new ScoreCanvas(this);
        buildPropertiesPane();
        m_properties->setFoldedSections(foldedProperties);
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
        applyShown();
        m_path = path;
        m_lastDir = wxFileName(path).GetPath();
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
        add("properties", wxT("View"), wxT("P&roperties"), wxT("Show or hide the properties of what is selected"), wxT("F8"),
            [this]() { showProperties(!propertiesShown()); });
        add("collapse-properties", wxT("View"), wxT("&Collapse Properties"), wxT("Fold the properties panel into a strip, or unfold it"),
            wxT("Shift+F8"), [this]() { collapseProperties(!collapsed()); }, [this]() { return propertiesShown(); });
        add("toolbar-standard", wxT("View/Toolbars"), wxT("&Standard"), wxT("Show or hide the standard toolbar"), wxT(""),
            [this]() { toggleBar(m_standardBar); });
        add("toolbar-note-input", wxT("View/Toolbars"), wxT("&Note Input"), wxT("Show or hide the note input toolbar"), wxT(""),
            [this]() { toggleBar(m_noteInputBar); });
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
            wxT("Type lyrics under the selected note (Space: next note, Ctrl+Space: a space, -: next syllable, _: hold, Enter: next verse)"),
            wxT("Ctrl+L"), [this]() { startLyrics(); }, [this]() { return m_doc && m_doc->hasSelection(); });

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
                [this, id]() { addNotation(id); }, [this, id]() { return m_doc && m_doc->canAdd(id); });
            if (id == "time-cut") {
                add("add-time-other", wxT("Add/Time Signature"), wxT("&Other..."), wxT("Add another time signature"), wxT(""),
                    [this]() { addOtherTimeSignature(); }, [this]() { return m_doc && m_doc->hasSelection(); });
            }
        }

        add("auto-verse-numbers", wxT("Add"), wxT("Number &Verses Automatically"),
            wxT("New lyrics on the first note of the song start with the verse's number"), wxT(""),
            [this]() { toggleSetting(m_autoVerseNumbers, wxT("AutoVerseNumbers")); applyShown(); });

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
        add("split-measures-at", wxT("Measures"), wxT("Split Measures A&t..."),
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
        cmd("mark-chorus-start", wxT("Format"), wxT("Mark &Chorus Start"),
            wxT("The chorus starts at the selected note or rest"), wxT(""), noqt::Command::MarkChorusStart);
        add("convert-to-slides", wxT("Format"), wxT("Convert to Sl&ides..."),
            wxT("Make a score for slides, with the music once per verse"), wxT(""), [this]() { convertToSlides(); }, hasScore);
        cmd("fill-title-frame", wxT("Format"), wxT("&Fill Title Frame"),
            wxT("Write the title, composer and lyricist of the score's properties in the title frame"), wxT(""),
            noqt::Command::FillTitleFrame);

        add("play", wxT("Play"), wxT("&Play / Stop"), wxT("Play from the selection (or the start), or stop playing"), wxT("Space"),
            [this]() { togglePlay(false); }, hasScore);
        add("play-from-start", wxT("Play"), wxT("Play from the &Start"), wxT("Play the score from the beginning"), wxT("Ctrl+Space"),
            [this]() { stopPlaying(); togglePlay(true); }, hasScore);
        add("play-while-editing", wxT("Play"), wxT("Play Notes While &Editing"),
            wxT("Sound the notes entered, selected or changed"), wxT(""), [this]() { toggleSetting(m_playWhileEditing, wxT("PlayWhileEditing")); });
        add("just-intonation", wxT("Play"), wxT("&Just Intonation"),
            wxT("Tune each chord pure, as singers do, instead of in equal temperament"), wxT(""),
            [this]() { toggleSetting(m_justIntonation, wxT("JustIntonation")); });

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
        action("properties").checked = [this]() { return propertiesShown(); };
        action("collapse-properties").checked = [this]() { return collapsed(); };
        action("show-invisible").checked = [this]() { return m_showInvisible; };
        action("show-formatting").checked = [this]() { return m_showFormatting; };
        action("show-frames").checked = [this]() { return m_showFrames; };
        action("play-while-editing").checked = [this]() { return m_playWhileEditing; };
        action("just-intonation").checked = [this]() { return m_justIntonation; };
        action("toolbar-standard").checked = [this]() { return m_standardBar && m_aui.GetPane(m_standardBar).IsShown(); };
        action("toolbar-note-input").checked = [this]() { return m_noteInputBar && m_aui.GetPane(m_noteInputBar).IsShown(); };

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
                if ((a.id == "keyboard-shortcuts" || a.id == "quit" || a.id == "delete-measures" || a.id == "system-break" || a.id == "auto-verse-numbers" || a.id == "properties" || a.id == "fit-width" || a.id == "pitch-up"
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

    //! MuseScore's note input toolbar: note input, durations, dot, rest, accidentals, tie, voices
    wxToolBar* buildNoteInputBar()
    {
        wxToolBar* bar = new wxToolBar(this, wxID_ANY, wxDefaultPosition, wxDefaultSize, TOOLBAR_STYLE);
        bar->SetToolBitmapSize(wxSize(ICON_BOX, ICON_BOX));
        const bool paletteMode = g_forcePaletteMode || wxDisplayDepth() <= 8;
        auto tool = [this, bar, paletteMode](const char* id, const wxColour& colour) {
            const Action& a = action(id);
            wxBitmap normal, disabled;
            makeIcon(a.icon, colour, paletteMode, normal, disabled);
            bar->AddTool(a.menuId, shortcuts::plainLabel(a.label), normal, disabled, a.checked ? wxITEM_CHECK : wxITEM_NORMAL,
                         toolTip(a), helpText(a));
        };
        const wxColour ink = wxSystemSettings::GetColour(wxSYS_COLOUR_BTNTEXT);
        tool("note-input", ink);
        bar->AddSeparator();
        for (const char* id : { "duration-64", "duration-32", "duration-16", "duration-8", "duration-4", "duration-2", "duration-1",
                                "duration-breve" }) {
            tool(id, ink);
        }
        bar->AddSeparator();
        tool("dot", ink);
        tool("rest", ink);
        bar->AddSeparator();
        tool("flat", ink);
        tool("natural", ink);
        tool("sharp", ink);
        bar->AddSeparator();
        tool("tie", ink);
        tool("slur", ink);
        bar->AddSeparator();
        tool("triplet", ink);
        tool("flip", ink);
        bar->AddSeparator();
        for (int v = 0; v < 4; ++v) {
            tool(("voice-" + std::to_string(v + 1)).c_str(), VOICE_COLOURS[v]);
        }
        bar->Realize();
        return bar;
    }

    void toggleBar(wxToolBar* bar)
    {
        wxAuiPaneInfo& pane = m_aui.GetPane(bar);
        pane.Show(!pane.IsShown());
        m_aui.Update();
    }

    //! After the shortcuts changed
    void updateMenuHelp()
    {
        for (const Action& a : m_actions) {
            if (a.inMenu) {
                GetMenuBar()->SetHelpString(a.menuId, helpText(a));
            }
            for (wxToolBar* bar : { m_standardBar, m_noteInputBar }) {
                if (bar->FindById(a.menuId)) {
                    bar->SetToolShortHelp(a.menuId, toolTip(a));
                    bar->SetToolLongHelp(a.menuId, helpText(a));
                }
            }
        }
    }

    //! Keys while a lyric is edited, as MuseScore's: typed characters go into it;
    //! Space, -, _ and Enter move on to the next note, syllable or verse; arrows past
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
                    m_doc->lyricsMove(LM::AddVerse);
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
            default:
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
            if (c == wxT(' ') && ctrl) {
                return true; // already inserted (some systems also send the character)
            } else if (c == wxT(' ') && lyrics) {
                m_doc->lyricsMove(shift ? LM::PrevWord : LM::NextWord);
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

    void togglePlay(bool fromStart)
    {
        if (m_playing) {
            stopPlaying();
            return;
        }
        if (!m_doc) {
            return;
        }
        m_playback = m_doc->playback(fromStart);
        if (m_playback.notes.empty()) {
            SetStatusText(wxT("Nothing to play"), 0);
            return;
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
        wxBusyCursor busy;
        if (!audioOutput().play(audio::render(tones))) {
            const std::string error = audioOutput().error();
            wxMessageBox(error.empty() ? wxString(wxT("The score can't be played.")) : fromUtf8(error), APP_NAME,
                         wxOK | wxICON_WARNING, this);
            return;
        }
        m_playing = true;
        m_playTimer.Start(30);
        updatePlayCursor();
    }

    void stopPlaying()
    {
        if (!m_playing) {
            return;
        }
        m_playing = false;
        m_playTimer.Stop();
        audioOutput().stop();
        m_canvas->setPlayCursor(false);
    }

    void updatePlayCursor()
    {
        const double t = audioOutput().position();
        // the last chord started by now
        const auto& positions = m_playback.positions;
        auto it = std::upper_bound(positions.begin(), positions.end(), t,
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
            stopPlaying();
            return;
        }
        updatePlayCursor();
    }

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

    void showProperties(bool show)
    {
        m_aui.GetPane(m_propertiesPane).Show(show);
        m_aui.GetPane(m_propertiesStrip).Hide();
        m_aui.Update();
        m_canvas->SetFocus();
    }

    bool propertiesShown()
    {
        return m_propertiesPane && (m_aui.GetPane(m_propertiesPane).IsShown() || collapsed());
    }

    bool collapsed()
    {
        return m_propertiesStrip && m_aui.GetPane(m_propertiesStrip).IsShown();
    }

    //! Folds the properties panel into a narrow strip on its side of the window
    void collapseProperties(bool collapse)
    {
        wxAuiPaneInfo& pane = m_aui.GetPane(m_propertiesPane);
        wxAuiPaneInfo& strip = m_aui.GetPane(m_propertiesStrip);
        if (collapse && pane.IsDocked()) {
            strip.Direction(pane.dock_direction);
        }
        pane.Show(!collapse);
        strip.Show(collapse);
        m_stripButton->SetLabel(strip.dock_direction == wxAUI_DOCK_RIGHT ? wxT("<") : wxT(">"));
        m_aui.Update();
        m_canvas->SetFocus();
    }

    void buildPropertiesPane()
    {
        m_propertiesPane = new wxPanel(this, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxTAB_TRAVERSAL);
        m_properties = new PropertiesPanel(m_propertiesPane);
        wxButton* collapse = new wxButton(m_propertiesPane, action("collapse-properties").menuId, wxT("<<  Collapse"), wxDefaultPosition,
                                          wxDefaultSize, wxNO_BORDER | wxBU_EXACTFIT);
        wxBoxSizer* sizer = new wxBoxSizer(wxVERTICAL);
        sizer->Add(collapse, 0, wxALIGN_RIGHT);
        sizer->Add(m_properties, 1, wxEXPAND);
        m_propertiesPane->SetSizer(sizer);

        m_propertiesStrip = new wxPanel(this, wxID_ANY, wxDefaultPosition, wxSize(STRIP_WIDTH, 100));
        m_stripButton = new wxButton(m_propertiesStrip, action("collapse-properties").menuId, wxT(">"), wxDefaultPosition,
                                     wxSize(STRIP_WIDTH, 60));
        m_stripButton->SetToolTip(wxT("Show the properties panel"));
        wxBoxSizer* strip = new wxBoxSizer(wxVERTICAL);
        strip->Add(m_stripButton, 0, wxEXPAND);
        m_propertiesStrip->SetSizer(strip);
        for (wxButton* b : { collapse, m_stripButton }) {
            b->Connect(wxEVT_COMMAND_BUTTON_CLICKED, wxCommandEventHandler(MainFrame::OnAction), NULL, this);
        }
    }

    //! The toolbars and the properties panel can be dragged to other places, or out
    //! of the window; where they are is remembered
    void dockPanes()
    {
        m_aui.SetManagedWindow(this);
        m_aui.SetFlags(wxAUI_MGR_DEFAULT & ~wxAUI_MGR_TRANSPARENT_HINT & ~wxAUI_MGR_VENETIAN_BLINDS_HINT | wxAUI_MGR_RECTANGLE_HINT);
        m_aui.SetDockSizeConstraint(0.5, 0.5);
        m_aui.AddPane(m_standardBar, wxAuiPaneInfo().Name(wxT("standard")).Caption(wxT("Standard")).ToolbarPane().Top().Row(0)
                      .LeftDockable(false).RightDockable(false).BestSize(m_standardBar->GetBestSize()));
        m_aui.AddPane(m_noteInputBar, wxAuiPaneInfo().Name(wxT("note-input")).Caption(wxT("Note Input")).ToolbarPane().Top().Row(1)
                      .LeftDockable(false).RightDockable(false).BestSize(m_noteInputBar->GetBestSize()));
        m_aui.AddPane(m_propertiesPane, wxAuiPaneInfo().Name(wxT("properties")).Caption(wxT("Properties")).Left().Layer(0)
                      .BestSize(PROPERTIES_WIDTH, 500).MinSize(180, 120).FloatingSize(PROPERTIES_WIDTH, 560).CloseButton(true)
                      .TopDockable(false).BottomDockable(false));
        m_aui.AddPane(m_propertiesStrip, wxAuiPaneInfo().Name(wxT("properties-strip")).CaptionVisible(false).Left().Layer(1)
                      .BestSize(STRIP_WIDTH, 100).MinSize(STRIP_WIDTH, 60).Fixed().Floatable(false).Movable(false).PaneBorder(false).Hide());
        m_aui.AddPane(m_canvas, wxAuiPaneInfo().Name(wxT("score")).CenterPane().PaneBorder(false));
        m_aui.Update();
        m_defaultLayout = m_aui.SavePerspective();
        if (!m_savedLayout.empty()) {
            loadLayout(m_savedLayout);
        }
    }

    void loadLayout(const wxString& layout)
    {
        m_aui.LoadPerspective(layout, false);
        m_aui.GetPane(m_canvas).Show();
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
        settings.Write(wxT("FoldedProperties"), m_properties->foldedSections());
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
        if (confirmDiscard()) {
            openFile(path);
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
            m_doc->setShown(m_showInvisible, m_showFormatting, m_showFrames);
        }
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
        applyShown();
        m_path.clear(); // File > Save asks for a name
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
        stopPlaying();
        m_properties->setDocument(nullptr);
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
        m_properties->onChanged = nullptr;
        m_properties->onDone = nullptr;
        m_properties->setDocument(nullptr);
        m_canvas->setDocument(nullptr);
        m_doc.reset();
        m_aui.UnInit();
    }

    void onAbout()
    {
        wxMessageBox(APP_NAME + wxT("\n\nMuseScore's engraving engine, without Qt.\n")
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
    bool m_showInvisible = true;
    wxAuiManager m_aui;
    wxString m_savedLayout;
    wxString m_defaultLayout;
    wxString m_stylePage;
    ExportSettings m_export;
    noqt::SlidesOptions m_slides;  // as last used
    int m_slidesSize = SlidesDialog::Wide;
    PropertiesPanel* m_properties = nullptr;
    wxPanel* m_propertiesPane = nullptr;
    wxPanel* m_propertiesStrip = nullptr;
    wxButton* m_stripButton = nullptr;
    bool m_showFormatting = true;
    bool m_showFrames = true;
    noqt::SplitMeasuresOptions m_split; // as last used
    bool m_splitAsked = false;
    wxTimer m_playTimer;
    ScoreCanvas* m_canvas = nullptr;
    wxToolBar* m_standardBar = nullptr;
    wxToolBar* m_noteInputBar = nullptr;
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
END_EVENT_TABLE()

// --- App -------------------------------------------------------------------

class ComposerApp : public wxApp
{
public:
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
};

IMPLEMENT_APP(ComposerApp)

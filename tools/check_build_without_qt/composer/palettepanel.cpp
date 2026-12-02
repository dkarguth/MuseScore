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
#include "palettepanel.h"

#include <algorithm>

#include <wx/dcbuffer.h>
#include <wx/image.h>

#include "noqtengine.h"
#include "palette.h"
#include "shortcuts.h"

extern bool g_forcePaletteMode;

namespace {
wxString fromUtf8(const std::string& s)
{
    return wxString(s.c_str(), wxConvUTF8);
}

const int HEADER_HEIGHT = 22;
const int SCROLL_STEP = 12;
const int DRAG_DISTANCE = 6;
}

//! The cells, drawn (not controls: there are too many)
class PaletteCells : public wxScrolledWindow
{
public:
    PaletteCells(PalettePanel* panel)
        : wxScrolledWindow(panel, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxVSCROLL | wxFULL_REPAINT_ON_RESIZE), m_panel(panel)
    {
        SetBackgroundStyle(wxBG_STYLE_CUSTOM);
        SetScrollRate(0, SCROLL_STEP);
        for (const noqt::Addable& a : noqt::addables()) {
            m_names[a.id] = shortcuts::plainLabel(fromUtf8(a.label));
        }
    }

    // a click leaves the keyboard with the score
    bool AcceptsFocus() const override { return false; }

    std::set<std::string> open;

    void setFilter(const wxString& words)
    {
        m_filter = words.Lower();
        Scroll(0, 0);
        relayout();
    }

    void relayout()
    {
        m_items.clear();
        m_hover = -1;
        const int width = GetClientSize().x;
        int y = 0;
        const std::vector<noqt::PaletteSection>& sections = noqt::paletteSections();
        for (size_t s = 0; s < sections.size(); ++s) {
            const noqt::PaletteSection& section = sections[s];
            const wxString name = fromUtf8(section.name);
            std::vector<std::string> cells;
            for (const std::string& id : section.cells) {
                if (m_filter.empty() || matches(name + wxT(" ") + m_names[id])) {
                    cells.push_back(id);
                }
            }
            if (cells.empty()) {
                continue;
            }
            Item header;
            header.section = s;
            header.rect = wxRect(0, y, width, HEADER_HEIGHT);
            m_items.push_back(header);
            y += HEADER_HEIGHT;
            if (m_filter.empty() && !open.count(section.name)) {
                continue;
            }
            const int columns = std::max(1, width / section.cellWidth);
            const int cellWidth = std::max(width / columns, 8);
            for (size_t i = 0; i < cells.size(); ++i) {
                Item cell;
                cell.section = s;
                cell.id = cells[i];
                const int column = static_cast<int>(i) % columns;
                cell.rect = wxRect(column * cellWidth, y + static_cast<int>(i) / columns * section.cellHeight, cellWidth,
                                   section.cellHeight);
                m_items.push_back(cell);
            }
            y += (static_cast<int>(cells.size()) + columns - 1) / columns * section.cellHeight + 4;
        }
        SetVirtualSize(width, y);
        Refresh();
    }

private:
    struct Item {
        size_t section = 0;
        std::string id;     // empty: the section's header
        wxRect rect;        // unscrolled
    };

    bool matches(const wxString& text) const
    {
        const wxString lower = text.Lower();
        wxString rest = m_filter;
        while (!rest.empty()) {
            const wxString word = rest.BeforeFirst(wxT(' '));
            rest = rest.AfterFirst(wxT(' '));
            if (lower.Find(word) == wxNOT_FOUND) {
                return false;
            }
        }
        return true;
    }

    int itemAt(const wxPoint& p) const
    {
        int x, y;
        CalcUnscrolledPosition(p.x, p.y, &x, &y);
        for (size_t i = 0; i < m_items.size(); ++i) {
            if (m_items[i].rect.Contains(x, y)) {
                return static_cast<int>(i);
            }
        }
        return -1;
    }

    void refreshItem(int i)
    {
        if (i >= 0 && i < static_cast<int>(m_items.size())) {
            wxRect r = m_items[static_cast<size_t>(i)].rect;
            CalcScrolledPosition(r.x, r.y, &r.x, &r.y);
            RefreshRect(r, false);
        }
    }

    const wxBitmap& picture(const Item& item)
    {
        const bool paletteMode = g_forcePaletteMode || wxDisplayDepth() <= 8;
        const wxColour ink = wxSystemSettings::GetColour(wxSYS_COLOUR_WINDOWTEXT);
        const wxColour paper = wxSystemSettings::GetColour(wxSYS_COLOUR_WINDOW);
        if (paletteMode != m_paletteMode || ink != m_ink || paper != m_paper) {
            m_pictures.clear();
            m_paletteMode = paletteMode;
            m_ink = ink;
            m_paper = paper;
        }
        const int w = item.rect.width - 1, h = item.rect.height - 1;
        const std::pair<size_t, std::string> key(item.section, item.id);
        wxBitmap& bitmap = m_pictures[key];
        if (!bitmap.IsOk() || bitmap.GetWidth() != w || bitmap.GetHeight() != h) {
            std::vector<uint8_t> coverage;
            noqt::renderPaletteCell(noqt::paletteSections()[item.section], item.id, w, h, coverage);
            wxImage img(w, h, false);
            unsigned char* p = img.GetData();
            for (size_t i = 0; i < coverage.size(); ++i) {
                const int a = coverage[i];
                *p++ = static_cast<unsigned char>((ink.Red() * a + paper.Red() * (255 - a)) / 255);
                *p++ = static_cast<unsigned char>((ink.Green() * a + paper.Green() * (255 - a)) / 255);
                *p++ = static_cast<unsigned char>((ink.Blue() * a + paper.Blue() * (255 - a)) / 255);
            }
            if (paletteMode) {
                noqt::reduceToStaticPalette(img.GetData(), w, h, w * 3);
            }
            bitmap = wxBitmap(img);
        }
        return bitmap;
    }

    void OnPaint(wxPaintEvent&)
    {
        wxAutoBufferedPaintDC dc(this);
        DoPrepareDC(dc);
        const wxColour paper = wxSystemSettings::GetColour(wxSYS_COLOUR_WINDOW);
        dc.SetBackground(wxBrush(paper));
        dc.Clear();
        wxRect visible(wxPoint(0, 0), GetClientSize());
        CalcUnscrolledPosition(visible.x, visible.y, &visible.x, &visible.y);
        wxFont bold = GetFont();
        bold.SetWeight(wxFONTWEIGHT_BOLD);
        for (size_t i = 0; i < m_items.size(); ++i) {
            const Item& item = m_items[i];
            const wxRect& r = item.rect;
            if (!r.Intersects(visible)) {
                continue;
            }
            if (item.id.empty()) {
                const std::string& name = noqt::paletteSections()[item.section].name;
                const bool shown = !m_filter.empty() || open.count(name);
                dc.SetPen(*wxTRANSPARENT_PEN);
                dc.SetBrush(wxBrush(wxSystemSettings::GetColour(wxSYS_COLOUR_BTNFACE)));
                dc.DrawRectangle(r);
                dc.SetPen(wxPen(wxSystemSettings::GetColour(wxSYS_COLOUR_BTNHIGHLIGHT)));
                dc.DrawLine(r.x, r.y, r.GetRight() + 1, r.y);
                dc.SetPen(wxPen(wxSystemSettings::GetColour(wxSYS_COLOUR_BTNSHADOW)));
                dc.DrawLine(r.x, r.GetBottom(), r.GetRight() + 1, r.GetBottom());
                const wxColour text = wxSystemSettings::GetColour(wxSYS_COLOUR_BTNTEXT);
                dc.SetPen(wxPen(text));
                dc.SetBrush(wxBrush(text));
                const int cy = r.y + r.height / 2;
                if (shown) {
                    wxPoint t[3] = { wxPoint(6, cy - 2), wxPoint(14, cy - 2), wxPoint(10, cy + 2) };
                    dc.DrawPolygon(3, t);
                } else {
                    wxPoint t[3] = { wxPoint(8, cy - 4), wxPoint(8, cy + 4), wxPoint(12, cy) };
                    dc.DrawPolygon(3, t);
                }
                dc.SetFont(bold);
                dc.SetTextForeground(text);
                int w, h;
                const wxString label = fromUtf8(name);
                dc.GetTextExtent(label, &w, &h);
                dc.DrawText(label, 20, cy - h / 2);
                continue;
            }
            dc.DrawBitmap(picture(item), r.x, r.y, false);
            dc.SetBrush(*wxTRANSPARENT_BRUSH);
            dc.SetPen(wxPen(wxSystemSettings::GetColour(wxSYS_COLOUR_BTNFACE)));
            dc.DrawLine(r.GetRight(), r.y, r.GetRight(), r.GetBottom() + 1);
            dc.DrawLine(r.x, r.GetBottom(), r.GetRight() + 1, r.GetBottom());
            if (static_cast<int>(i) == m_hover) {
                dc.SetPen(wxPen(wxSystemSettings::GetColour(wxSYS_COLOUR_HIGHLIGHT), static_cast<int>(i) == m_pressed ? 2 : 1));
                dc.DrawRectangle(r.x, r.y, r.width - 1, r.height - 1);
            }
        }
    }

    void OnEraseBackground(wxEraseEvent&) {}

    void OnSize(wxSizeEvent& event)
    {
        if (GetClientSize().x != m_width) {
            m_width = GetClientSize().x;
            relayout();
        }
        event.Skip();
    }

    void hover(int i)
    {
        if (i == m_hover) {
            return;
        }
        refreshItem(m_hover);
        m_hover = i;
        refreshItem(m_hover);
        if (i >= 0 && !m_items[static_cast<size_t>(i)].id.empty()) {
            const std::string& id = m_items[static_cast<size_t>(i)].id;
            SetToolTip(m_panel->toolTip ? m_panel->toolTip(id) : m_names[id]);
        } else {
            SetToolTip(NULL);
        }
    }

    void OnMotion(wxMouseEvent& event)
    {
        if (m_pressed < 0) {
            hover(itemAt(event.GetPosition()));
            return;
        }
        const wxPoint moved = event.GetPosition() - m_pressedAt;
        if (!m_dragging && (abs(moved.x) > DRAG_DISTANCE || abs(moved.y) > DRAG_DISTANCE)) {
            m_dragging = true;
        }
        if (m_dragging) {
            const bool ok = m_panel->canDrop && m_panel->canDrop(ClientToScreen(event.GetPosition()));
            SetCursor(wxCursor(ok ? wxCURSOR_BULLSEYE : wxCURSOR_NO_ENTRY));
        }
    }

    void OnLeave(wxMouseEvent&)
    {
        if (m_pressed < 0) {
            hover(-1);
        }
    }

    void OnLeftDown(wxMouseEvent& event)
    {
        const int i = itemAt(event.GetPosition());
        if (i < 0) {
            return;
        }
        const Item& item = m_items[static_cast<size_t>(i)];
        if (item.id.empty()) {
            const std::string name = noqt::paletteSections()[item.section].name;
            if (m_filter.empty()) {
                if (!open.erase(name)) {
                    open.insert(name);
                }
                relayout();
            }
            return;
        }
        m_pressed = i;
        m_pressedAt = event.GetPosition();
        m_dragging = false;
        hover(i);
        refreshItem(i);
        CaptureMouse();
    }

    void OnLeftUp(wxMouseEvent& event)
    {
        if (m_pressed < 0) {
            return;
        }
        const std::string id = m_items[static_cast<size_t>(m_pressed)].id;
        const bool dragged = m_dragging;
        const bool inside = itemAt(event.GetPosition()) == m_pressed && wxRect(GetClientSize()).Contains(event.GetPosition());
        release();
        if (dragged && !inside) {
            const wxPoint screen = ClientToScreen(event.GetPosition());
            if (m_panel->onDrop && m_panel->canDrop && m_panel->canDrop(screen)) {
                m_panel->onDrop(id, screen);
            }
        } else if (inside && m_panel->onApply) {
            m_panel->onApply(id);
        }
    }

    void release()
    {
        const int i = m_pressed;
        m_pressed = -1;
        m_dragging = false;
        SetCursor(wxNullCursor);
        if (HasCapture()) {
            ReleaseMouse();
        }
        refreshItem(i);
    }

    void OnCaptureLost(wxMouseCaptureLostEvent&)
    {
        release();
    }

    PalettePanel* m_panel;
    std::map<std::string, wxString> m_names;
    std::vector<Item> m_items;
    std::map<std::pair<size_t, std::string>, wxBitmap> m_pictures;
    wxString m_filter;
    int m_width = -1;
    int m_hover = -1;
    int m_pressed = -1;
    wxPoint m_pressedAt;
    bool m_dragging = false;
    bool m_paletteMode = false;
    wxColour m_ink;
    wxColour m_paper;

    DECLARE_EVENT_TABLE()
};

BEGIN_EVENT_TABLE(PaletteCells, wxScrolledWindow)
EVT_PAINT(PaletteCells::OnPaint)
EVT_ERASE_BACKGROUND(PaletteCells::OnEraseBackground)
EVT_SIZE(PaletteCells::OnSize)
EVT_MOTION(PaletteCells::OnMotion)
EVT_LEAVE_WINDOW(PaletteCells::OnLeave)
EVT_LEFT_DOWN(PaletteCells::OnLeftDown)
EVT_LEFT_UP(PaletteCells::OnLeftUp)
EVT_MOUSE_CAPTURE_LOST(PaletteCells::OnCaptureLost)
END_EVENT_TABLE()

PalettePanel::PalettePanel(wxWindow* parent)
    : wxPanel(parent, wxID_ANY)
{
    m_search = new wxSearchCtrl(this, wxID_ANY);
    m_search->SetDescriptiveText(wxT("Search"));
    m_search->ShowSearchButton(true);
    m_search->ShowCancelButton(true);
    m_cells = new PaletteCells(this);
    wxBoxSizer* sizer = new wxBoxSizer(wxVERTICAL);
    sizer->Add(m_search, 0, wxEXPAND | wxALL, 3);
    sizer->Add(m_cells, 1, wxEXPAND);
    SetSizer(sizer);
    m_search->Connect(wxEVT_COMMAND_TEXT_UPDATED, wxCommandEventHandler(PalettePanel::OnSearch), NULL, this);
    m_search->Connect(wxEVT_COMMAND_SEARCHCTRL_CANCEL_BTN, wxCommandEventHandler(PalettePanel::OnCancelSearch), NULL, this);
    // (on the text inside too: the search control is made of several windows on Windows)
    m_search->Connect(wxEVT_KEY_DOWN, wxKeyEventHandler(PalettePanel::OnSearchKey), NULL, this);
    const wxWindowList& inside = m_search->GetChildren();
    for (wxWindowList::compatibility_iterator n = inside.GetFirst(); n; n = n->GetNext()) {
        n->GetData()->Connect(wxEVT_KEY_DOWN, wxKeyEventHandler(PalettePanel::OnSearchKey), NULL, this);
    }
}

void PalettePanel::OnSearch(wxCommandEvent&)
{
    m_cells->setFilter(m_search->GetValue().Trim().Trim(false));
}

void PalettePanel::OnCancelSearch(wxCommandEvent&)
{
    m_search->SetValue(wxEmptyString);
    m_cells->setFilter(wxEmptyString);
    if (onDone) {
        onDone();
    }
}

void PalettePanel::OnSearchKey(wxKeyEvent& event)
{
    if (event.GetKeyCode() == WXK_ESCAPE) {
        wxCommandEvent none;
        OnCancelSearch(none);
        return;
    }
    event.Skip();
}

wxString PalettePanel::openSections() const
{
    wxString s;
    for (const std::string& section : m_cells->open) {
        s += fromUtf8(section) + wxT("\n");
    }
    return s;
}

void PalettePanel::setOpenSections(const wxString& sections)
{
    m_cells->open.clear();
    wxString rest = sections;
    while (!rest.empty()) {
        const wxString section = rest.BeforeFirst(wxT('\n'));
        rest = rest.AfterFirst(wxT('\n'));
        if (!section.empty()) {
            m_cells->open.insert(std::string(section.mb_str(wxConvUTF8)));
        }
    }
    m_cells->relayout();
}

void PalettePanel::scrollBy(int steps)
{
    int x, y;
    m_cells->GetViewStart(&x, &y);
    m_cells->Scroll(-1, std::max(0, y + steps));
}

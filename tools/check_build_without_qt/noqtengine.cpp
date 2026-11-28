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

#include "noqtengine.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <map>
#include <set>

#include <ft2build.h>
#include FT_FREETYPE_H

#include "global/modularity/ioc.h"

#include "draw/bufferedpaintprovider.h"
#include "draw/painter.h"
#include "draw/internal/fontprovider.h"
#include "draw/internal/fontsdatabase.h"
#include "draw/internal/fontsengine.h"

#include "engraving/compat/engravingcompat.h"
#include "engraving/compat/mscxcompat.h"
#include "engraving/compat/scoreaccess.h"
#include "engraving/dom/masterscore.h"
#include "engraving/dom/note.h"
#include "engraving/dom/rest.h"
#include "engraving/dom/repeatlist.h"
#include "engraving/dom/tie.h"
#include "engraving/dom/box.h"
#include "engraving/dom/part.h"
#include "engraving/dom/factory.h"
#include "engraving/dom/key.h"
#include "engraving/dom/sig.h"
#include "engraving/dom/text.h"
#include "engraving/dom/timesig.h"
#include "engraving/infrastructure/mscio.h"
#include "engraving/dom/chord.h"
#include "engraving/dom/input.h"
#include "engraving/dom/measure.h"
#include "engraving/dom/segment.h"
#include "engraving/dom/staff.h"
#include "engraving/editing/undo.h"
#include "engraving/dom/measure.h"
#include "engraving/dom/page.h"
#include "engraving/dom/stafftype.h"
#include "engraving/dom/system.h"
#include "engraving/infrastructure/smufl.h"
#include "engraving/internal/engravingfontsprovider.h"
#include "engraving/rendering/score/paint.h"
#include "engraving/infrastructure/mscwriter.h"
#include "engraving/rw/mscsaver.h"
#include "global/io/buffer.h"
#include "global/io/file.h"
#include "global/types/translatablestring.h"
#include "engraving/rendering/score/scorerenderer.h"
#include "engraving/rendering/single/singlerenderer.h"
#include "engraving/rendering/editmode/editmoderenderer.h"
#include "engraving/style/defaultstyle.h"

#include "applicationstub.h"
#include "engravingconfigurationstub.h"
#include "raster.h"
#include "stdfilesystem.h"
#include "svgexport.h"

using namespace muse;
using namespace muse::draw;
using namespace mu::engraving;

static const std::string MODULE = "noqtengine";

// Folder laid out like the source tree with the engine's resources (see EngineOptions)
static std::string g_resourceRoot;

static void setupFonts(const std::shared_ptr<IFontsDatabase>& fdb, const std::shared_ptr<EngravingFontsProvider>& efp)
{
    // Same list as EngravingModule::onInit
    fdb->addFont(FontDataKey(u"Edwin", false, false), ":/fonts/edwin/Edwin-Roman.otf");
    fdb->addFont(FontDataKey(u"Edwin", false, true), ":/fonts/edwin/Edwin-Italic.otf");
    fdb->addFont(FontDataKey(u"Edwin", true, false), ":/fonts/edwin/Edwin-Bold.otf");
    fdb->addFont(FontDataKey(u"Edwin", true, true), ":/fonts/edwin/Edwin-BdIta.otf");

    auto addMusicFont = [fdb, efp](const std::string& name, const FontDataKey& key, const io::path_t& filePath) {
        fdb->addFont(key, filePath);
        efp->addInternalFont(name, key.family().id().toStdString(), filePath);
    };

    addMusicFont("Bravura", FontDataKey(u"Bravura"), ":/fonts/bravura/Bravura.otf");
    fdb->addFont(FontDataKey(u"Bravura Text"), ":/fonts/bravura/BravuraText.otf");
    addMusicFont("Leland", FontDataKey(u"Leland"), ":/fonts/leland/Leland.otf");
    fdb->addFont(FontDataKey(u"Leland Text"), ":/fonts/leland/LelandText.otf");
    addMusicFont("Emmentaler", FontDataKey(u"MScore"), ":/fonts/mscore/MScore.otf");
    fdb->addFont(FontDataKey(u"MScore Text"), ":/fonts/mscore/MScoreText.otf");
    addMusicFont("Gonville", FontDataKey(u"Gootville"), ":/fonts/gootville/Gootville.otf");
    fdb->addFont(FontDataKey(u"Gootville Text"), ":/fonts/gootville/GootvilleText.otf");
    addMusicFont("MuseJazz", FontDataKey(u"MuseJazz"), ":/fonts/musejazz/MuseJazz.otf");
    fdb->addFont(FontDataKey(u"MuseJazz Text"), ":/fonts/musejazz/MuseJazzText.otf");
    addMusicFont("Petaluma", FontDataKey(u"Petaluma"), ":/fonts/petaluma/Petaluma.otf");
    fdb->addFont(FontDataKey(u"Petaluma Text"), ":/fonts/petaluma/PetalumaText.otf");
    addMusicFont("Finale Maestro", FontDataKey(u"Finale Maestro"), ":/fonts/finalemaestro/FinaleMaestro.otf");
    fdb->addFont(FontDataKey(u"Finale Maestro Text"), ":/fonts/finalemaestro/FinaleMaestroText.otf");
    addMusicFont("Finale Broadway", FontDataKey(u"Finale Broadway"), ":/fonts/finalebroadway/FinaleBroadway.otf");
    fdb->addFont(FontDataKey(u"Finale Broadway Text"), ":/fonts/finalebroadway/FinaleBroadwayText.otf");

    fdb->addFont(FontDataKey(u"FreeSerif"), ":/fonts/FreeSerif.ttf");
    fdb->addFont(FontDataKey(u"FreeSerif", true, false), ":/fonts/FreeSerifBold.ttf");
    fdb->addFont(FontDataKey(u"FreeSerif", false, true), ":/fonts/FreeSerifItalic.ttf");
    fdb->addFont(FontDataKey(u"FreeSerif", true, true), ":/fonts/FreeSerifBoldItalic.ttf");
    fdb->addFont(FontDataKey(u"FreeSans"), ":/fonts/FreeSans.ttf");
    fdb->addFont(FontDataKey(u"MScoreTabulature"), ":/fonts/mscoreTab.ttf");
    fdb->addFont(FontDataKey(u"MscoreBC"), ":/fonts/mscore-BC.ttf");
    fdb->addFont(FontDataKey(u"Campania"), ":/fonts/campania/Campania.otf");

    fdb->setDefaultFont(Font::Type::Unknown, FontDataKey(u"Edwin"));
    fdb->setDefaultFont(Font::Type::Text, FontDataKey(u"Edwin"));
    fdb->setDefaultFont(Font::Type::Tablature, FontDataKey(u"FreeSerif"));
    fdb->setDefaultFont(Font::Type::MusicSymbolText, FontDataKey(u"Bravura Text"));
    fdb->setDefaultFont(Font::Type::MusicSymbol, FontDataKey(u"Bravura"));
    efp->setFallbackFont("Bravura");

    Smufl::init();
    efp->loadAllFonts();
}

//! System fonts by family: (bold, italic) -> file. Qt normally provides this
//! (via fontconfig on Linux); MuseScore's own font database only knows fonts
//! registered explicitly.
using SystemFonts = std::map<std::string, std::map<std::pair<bool, bool>, std::string> >;

static SystemFonts scanSystemFonts()
{
    SystemFonts fonts;
    FT_Library lib = nullptr;
    FT_Init_FreeType(&lib);

    std::vector<std::filesystem::path> dirs;
#ifdef _WIN32
    // %SystemRoot%\Fonts (C:\WINNT\Fonts on Windows 2000). No <windows.h>:
    // its macros (DrawText, GetObject...) clash with engine names.
    if (const wchar_t* sysRoot = _wgetenv(L"SystemRoot")) {
        dirs.push_back(std::filesystem::path(sysRoot) / L"Fonts");
    }
#else
    dirs = { "/usr/share/fonts", "/usr/local/share/fonts" };
    if (const char* home = std::getenv("HOME")) {
        dirs.push_back(std::filesystem::path(home) / ".local/share/fonts");
        dirs.push_back(std::filesystem::path(home) / ".fonts");
    }
#endif

    for (const auto& dir : dirs) {
        std::error_code ec;
        for (const auto& e : std::filesystem::recursive_directory_iterator(dir, ec)) {
            const std::string ext = e.path().extension().u8string();
            if (ext != ".ttf" && ext != ".otf" && ext != ".TTF" && ext != ".OTF") {
                continue;
            }
            FT_Face face = nullptr;
            // FreeType opens files with narrow (ANSI) paths; font folders are ASCII
            if (FT_New_Face(lib, e.path().string().c_str(), 0, &face) != 0) {
                continue;
            }
            if (face->family_name) {
                const bool bold = face->style_flags & FT_STYLE_FLAG_BOLD;
                const bool italic = face->style_flags & FT_STYLE_FLAG_ITALIC;
                // Families like DejaVu put condensed/light faces under the same family
                // name; like fontconfig, prefer the normal width and weight.
                const std::string style = face->style_name ? face->style_name : "";
                const bool unusual = style.find("Condensed") != std::string::npos || style.find("Narrow") != std::string::npos
                                     || style.find("Light") != std::string::npos || style.find("Thin") != std::string::npos
                                     || style.find("Black") != std::string::npos || style.find("Semi") != std::string::npos
                                     || style.find("Extra") != std::string::npos;
                auto& styles = fonts[face->family_name];
                const auto key = std::make_pair(bold, italic);
                if (!unusual) {
                    styles[key] = e.path().u8string();
                } else {
                    styles.emplace(key, e.path().u8string()); // only if nothing better yet
                }
            }
            FT_Done_Face(face);
        }
    }
    FT_Done_FreeType(lib);
    return fonts;
}

//! Registers `family` with the files of `files` (all four styles, falling back to regular)
static void addFamily(const std::shared_ptr<IFontsDatabase>& fdb, const std::string& family,
                      const std::map<std::pair<bool, bool>, std::string>& files)
{
    auto regular = files.find({ false, false });
    for (bool bold : { false, true }) {
        for (bool italic : { false, true }) {
            auto it = files.find({ bold, italic });
            if (it == files.end()) {
                it = regular != files.end() ? regular : files.begin();
            }
            fdb->addFont(FontDataKey(Font::FontFamily(family), bold, italic), io::path_t(it->second));
        }
    }
}

bool noqt::initEngine(const EngineOptions& options, std::string& error, EngineInfo* info)
{
    static bool inited = false;
    if (inited) {
        error = "engine already initialised";
        return false;
    }

    auto ioc = muse::modularity::globalIoc();

    // File system: std::filesystem, with ":/" resources mapped through the source tree's .qrc files
    auto fileSystem = std::make_shared<StdFileSystem>();
    const std::string root = options.resourceRoot.empty() ? std::string(MU_SOURCE_ROOT) : options.resourceRoot;
    g_resourceRoot = root;
    if (!fileSystem->addQrc(root + "/src/engraving/engraving.qrc")) {
        error = "engine resources not found in " + root;
        return false;
    }
    std::error_code ec;
    for (const auto& e : std::filesystem::directory_iterator(std::filesystem::u8path(root + "/src/engraving/data/fonts"), ec)) {
        if (e.path().extension() == ".qrc") {
            fileSystem->addQrc(e.path().u8string());
        }
    }
    ioc->registerExport<io::IFileSystem>(MODULE, fileSystem);

    // Fonts: MuseScore's FreeType/HarfBuzz engine instead of QFontProvider
    auto fontsDatabase = std::make_shared<FontsDatabase>();
    auto fontsEngine = std::make_shared<FontsEngine>(nullptr);
    auto fontProvider = std::make_shared<FontProvider>(nullptr);
    ioc->registerExport<IFontsDatabase>(MODULE, fontsDatabase);
    ioc->registerExport<IFontsEngine>(MODULE, fontsEngine);
    ioc->registerExport<IFontProvider>(MODULE, fontProvider);
    fontsEngine->init();

    auto engravingFonts = std::make_shared<EngravingFontsProvider>(nullptr);
    ioc->registerExport<IEngravingFontsProvider>(MODULE, engravingFonts);
    setupFonts(fontsDatabase, engravingFonts);

    // System fonts (families the app already registered keep the app's files)
    static const std::set<std::string> appFamilies = { "Edwin", "FreeSerif", "FreeSans", "Bravura", "Bravura Text", "Leland",
                                                       "Leland Text", "Campania" };
    const SystemFonts systemFonts = scanSystemFonts();
    for (const auto& f : systemFonts) {
        if (!appFamilies.count(f.first)) {
            addFamily(fontsDatabase, f.first, f.second);
        }
    }
    if (info) {
        info->systemFontFamilies = systemFonts.size();
    }
    for (const auto& sub : options.substitutes) {
        auto it = systemFonts.find(sub.installed);
        if (it == systemFonts.end()) {
            error = "substitute: font family not installed: " + sub.installed;
            return false;
        }
        addFamily(fontsDatabase, sub.missing, it->second);
    }

    ioc->registerExport<IEngravingConfiguration>(MODULE, std::make_shared<EngravingConfigurationStub>());
    // Version and revision, which the score writer records in saved files
    ioc->registerExport<IApplication>(MODULE, std::make_shared<ApplicationStub>());

    // Layout engines (EngravingModule::registerExports)
    ioc->registerExport<rendering::IScoreRenderer>(MODULE, new rendering::score::ScoreRenderer());
    ioc->registerExport<rendering::ISingleRenderer>(MODULE, new rendering::single::SingleRenderer());
    ioc->registerExport<rendering::IEditModeRenderer>(MODULE, new rendering::editmode::EditModeRenderer());

    DefaultStyle::instance()->init(io::path_t(), io::path_t(), SizeF(210.0 / INCH, 297.0 / INCH));
    StaffType::initStaffTypes(Color::BLACK);

    inited = true;
    return true;
}

// --- Document ---------------------------------------------------------------

struct noqt::Document::Impl {
    MasterScore* score = nullptr;
    std::vector<std::shared_ptr<DrawData> > pages; // recorded drawing, one per page
    mutable std::unique_ptr<PageRasterizer> rasterizer;
    size_t savedUndoIndex = 0; // undo stack position when opened or last saved
    size_t revision = 0;       // counts repaint()s

    ~Impl() { delete score; }

    //! Paints each page into recorded draw commands; exports and renders replay them.
    //! Painted as for printing: selection is shown by the UI, not in the page.
    void repaint()
    {
        pages.clear();
        ++revision;
        for (size_t pi = 0; pi < score->pages().size(); ++pi) {
            auto provider = std::make_shared<BufferedPaintProvider>();
            {
                Painter painter(provider, "page");
                rendering::IScoreRenderer::ScorePaintOptions opt;
                opt.isSetViewport = false;
                opt.isMultiPage = false;
                opt.isPrinting = true;
                opt.fromPage = static_cast<int>(pi);
                opt.toPage = static_cast<int>(pi);
                rendering::score::Paint::paintScore(&painter, score, opt);
                painter.endDraw();
            }
            pages.push_back(provider->drawData());
        }
    }
};

noqt::Document::Document()
    : m(std::make_unique<Impl>())
{
}

noqt::Document::~Document() = default;

std::unique_ptr<noqt::Document> noqt::Document::open(const std::string& path, std::string& error)
{
    std::unique_ptr<Document> doc(new Document());
    MasterScore* score = compat::ScoreAccess::createMasterScoreWithBaseStyle(nullptr);
    doc->m->score = score;
    Ret ret = compat::loadMsczOrMscx(score, io::path_t(path), false);
    if (!ret) {
        error = ret.toString();
        return nullptr;
    }
    // As the app does when opening a file (project/internal/notationproject.cpp):
    // compatibility fixes for files from older versions around the first layout
    // (e.g. no title frame padding before 4.6), and capo
    compat::EngravingCompat::doPreLayoutCompatIfNeeded(score);
    score->updateCapo(/* ignoreNotationUpdate */ true);
    for (Score* s : score->scoreList()) {
        s->doLayout();
    }
    compat::EngravingCompat::doPostLayoutCompatIfNeeded(score);

    doc->m->savedUndoIndex = score->undoStack()->currentIndex();
    doc->m->repaint();
    return doc;
}

std::string noqt::Document::title() const
{
    return m->score->metaTag(u"workTitle").toStdString();
}

size_t noqt::Document::staffCount() const
{
    return m->score->nstaves();
}

size_t noqt::Document::measureCount() const
{
    return m->score->nmeasures();
}

size_t noqt::Document::pageCount() const
{
    return m->pages.size();
}

noqt::PageInfo noqt::Document::page(size_t index) const
{
    PageInfo info;
    if (index >= m->score->pages().size()) {
        return info;
    }
    const Page* page = m->score->pages().at(index);
    const RectF bbox = page->ldata()->bbox();
    info.width = bbox.width();
    info.height = bbox.height();
    info.systems = page->systems().size();
    for (const System* sys : page->systems()) {
        info.measures += sys->measures().size();
    }
    return info;
}

bool noqt::Document::writeSvg(size_t page, const std::string& path, RenderStats& stats) const
{
    if (page >= m->pages.size()) {
        return false;
    }
    const PageInfo info = this->page(page);
    return ::writeSvg(*m->pages[page], SizeF(info.width, info.height), path, stats);
}

void noqt::Document::renderRgb(size_t page, double scale, double originX, double originY,
                               uint8_t* rgb, int width, int height, int stride, RenderStats& stats) const
{
    if (page >= m->pages.size()) {
        return;
    }
    if (!m->rasterizer) {
        m->rasterizer = std::make_unique<PageRasterizer>();
    }
    m->rasterizer->render(*m->pages[page], scale, originX, originY, rgb, width, height, stride, stats);
}

bool noqt::Document::save(const std::string& path, std::string& error)
{
    // Written to memory first, then to disk through IFileSystem (as hymnal::saveAsMscz)
    io::Buffer buffer;
    MscWriter::Params params;
    params.filePath = io::path_t(path);
    params.mode = MscIoMode::Zip;
    params.device = &buffer;

    bool ok = false;
    {
        MscWriter writer(params);
        if (writer.open()) {
            MscSaver saver(m->score->iocContext());
            ok = saver.writeMscz(m->score, writer, /*createThumbnail*/ false);
            writer.close();
            ok = ok && !writer.hasError();
        }
    }
    if (!ok) {
        error = "can't write the score";
        return false;
    }
    Ret ret = io::File::writeFile(io::path_t(path), buffer.data());
    if (!ret) {
        error = ret.toString();
        return false;
    }
    m->savedUndoIndex = m->score->undoStack()->currentIndex();
    return true;
}

// --- Editing ------------------------------------------------------------------

namespace {
const Page* pageOf(const EngravingItem* e)
{
    const EngravingItem* p = e->findAncestor(ElementType::PAGE);
    return p ? toPage(p) : nullptr;
}

size_t pageIndex(const MasterScore* score, const Page* page)
{
    const auto& pages = score->pages();
    for (size_t i = 0; i < pages.size(); ++i) {
        if (pages.at(i) == page) {
            return i;
        }
    }
    return SIZE_MAX;
}
}

bool noqt::Document::selectAt(size_t pageIdx, double x, double y)
{
    MasterScore* score = m->score;
    score->deselectAll();
    if (pageIdx >= score->pages().size()) {
        return false;
    }
    Page* page = score->pages().at(pageIdx);

    // Like NotationInteraction::hitElements: everything near the point, topmost first
    const double tolerance = score->style().spatium() * 0.3;
    const RectF area(x - tolerance, y - tolerance, 2 * tolerance, 2 * tolerance);
    EngravingItem* best = nullptr;
    double bestArea = 0.0;
    for (EngravingItem* e : page->items(area)) {
        if (!e->selectable() || !e->visible() || e->isPage() || e->isSystem() || e->isStaffLines()) {
            continue;
        }
        const RectF b = e->pageBoundingRect();
        const double a = b.width() * b.height();
        if (!best || e->z() > best->z() || (e->z() == best->z() && a < bestArea)) {
            best = e;
            bestArea = a;
        }
    }
    if (!best) {
        return false;
    }
    score->select(best, SelectType::SINGLE, best->staffIdx());
    if (!score->inputState().noteEntryMode()) {
        score->inputState().update(score->selection()); // as the app on selection changes
    }
    return true;
}

void noqt::Document::clearSelection()
{
    m->score->deselectAll();
}

bool noqt::Document::hasSelection() const
{
    return !m->score->selection().elements().empty();
}

std::vector<noqt::PageRect> noqt::Document::selectionRects() const
{
    std::vector<PageRect> rects;
    for (const EngravingItem* e : m->score->selection().elements()) {
        const size_t pi = pageIndex(m->score, pageOf(e));
        if (pi == SIZE_MAX) {
            continue;
        }
        const RectF b = e->pageBoundingRect();
        rects.push_back({ pi, b.x(), b.y(), b.width(), b.height() });
    }
    return rects;
}

std::string noqt::Document::selectionDescription() const
{
    const Selection& sel = m->score->selection();
    if (sel.isRange()) {
        int first = -1, last = -1;
        for (const EngravingItem* e : sel.elements()) {
            if (const Measure* measure = e->findMeasure()) {
                const int no = measure->no() + 1;
                first = first < 0 ? no : std::min(first, no);
                last = std::max(last, no);
            }
        }
        if (first > 0) {
            return first == last ? "Measure " + std::to_string(first)
                   : "Measures " + std::to_string(first) + "-" + std::to_string(last);
        }
    }
    const EngravingItem* e = m->score->selection().element();
    if (!e) {
        const size_t n = m->score->selection().elements().size();
        return n ? std::to_string(n) + " elements" : std::string();
    }
    std::string d = e->typeName();
    if (e->isNote()) {
        d += " " + toNote(e)->tpcUserName(false, true).toStdString();
    } else if (e->isTextBase()) {
        d += " \"" + toTextBase(e)->plainText().toStdString() + "\"";
    }
    return d;
}

namespace {
bool isNoteCommand(noqt::Command c)
{
    return c >= noqt::Command::NoteC && c <= noqt::Command::NoteB;
}

bool isChordCommand(noqt::Command c)
{
    return c >= noqt::Command::ChordC && c <= noqt::Command::ChordB;
}

bool isDurationCommand(noqt::Command c)
{
    return c >= noqt::Command::Duration64 && c <= noqt::Command::DurationBreve;
}

bool isVoiceCommand(noqt::Command c)
{
    return c >= noqt::Command::Voice1 && c <= noqt::Command::Voice4;
}

//! Note input toolbar commands: with nothing selected they start note input, as
//! MuseScore's (NotationActionController::padNote, toggleAccidental)
bool startsNoteInput(noqt::Command c)
{
    switch (c) {
    case noqt::Command::Dot:
    case noqt::Command::Rest:
    case noqt::Command::Sharp:
    case noqt::Command::Flat:
    case noqt::Command::Natural:
        return true;
    default:
        break;
    }
    return isDurationCommand(c);
}

Pad durationPad(noqt::Command c)
{
    switch (c) {
    case noqt::Command::Duration64: return Pad::NOTE64;
    case noqt::Command::Duration32: return Pad::NOTE32;
    case noqt::Command::Duration16: return Pad::NOTE16;
    case noqt::Command::Duration8: return Pad::NOTE8;
    case noqt::Command::Duration4: return Pad::NOTE4;
    case noqt::Command::Duration2: return Pad::NOTE2;
    case noqt::Command::Duration1: return Pad::NOTE1;
    default: break;
    }
    return Pad::NOTE0; // breve
}

//! The note input start position: the selection, else the first note or rest (as
//! NotationNoteInput::resolveNoteInputStartPosition without a view to look at)
EngravingItem* inputStartElement(MasterScore* score)
{
    EngravingItem* el = score->selection().element();
    if (!el) {
        el = score->selection().firstChordRest();
    }
    if (!el || (!el->isChordRest() && !el->isNote())) {
        el = score->searchNote(Fraction(0, 1), 0);
    }
    if (el && el->isChord()) {
        Chord* chord = toChord(el);
        el = chord->selectedNote() ? chord->selectedNote() : chord->upNote();
    }
    return el;
}
}

bool noqt::Document::isNoteInputMode() const
{
    return m->score->inputState().noteEntryMode();
}

bool noqt::Document::canExecute(Command command) const
{
    const bool active = hasSelection() || isNoteInputMode();
    switch (command) {
    case Command::ToggleNoteInput:
        return true;
    case Command::AppendMeasure:
        return true;
    case Command::InsertMeasure:
    case Command::DeleteMeasures:
        return hasSelection();
    case Command::Escape:
        return active;
    case Command::ChordC: case Command::ChordD: case Command::ChordE: case Command::ChordF:
    case Command::ChordG: case Command::ChordA: case Command::ChordB:
        return isNoteInputMode() || (m->score->selection().element() && m->score->selection().element()->isNote());
    default:
        break;
    }
    // Letters (and toolbar commands) start note input if needed, from the
    // selection or the start of the score
    return isNoteCommand(command) || startsNoteInput(command) || active;
}

bool noqt::Document::execute(Command command)
{
    MasterScore* score = m->score;
    if (!canExecute(command)) {
        return false;
    }
    InputState& is = score->inputState();
    switch (command) {
    case Command::AppendMeasure:
        return addMeasures(1, false);
    case Command::InsertMeasure:
        return addMeasures(1, true);
    case Command::DeleteMeasures:
        return deleteSelectedMeasures();
    default:
        break;
    }

    const size_t before = score->undoStack()->currentIndex();

    // As the app: a selection change outside note input sets the input state from it
    auto selectionChanged = [&]() {
        if (!is.noteEntryMode()) {
            is.update(score->selection());
        }
    };
    auto startNoteInput = [&]() {
        // as NotationNoteInput::startNoteInput, by note name
        EngravingItem* el = inputStartElement(score);
        if (!el) {
            return false;
        }
        score->select(el, SelectType::SINGLE, el->staffIdx());
        is.update(score->selection());
        const TDuration d(is.duration());
        if (!d.isValid() || d.isZero() || d.type() == DurationType::V_MEASURE) {
            is.setDuration(TDuration(DurationType::V_QUARTER));
        }
        is.setAccidentalType(AccidentalType::NONE);
        is.setRest(false);
        is.setNoteEntryMode(true);
        is.setNoteEntryMethod(NoteEntryMethod::BY_NOTE_NAME);
        return true;
    };
    auto endNoteInput = [&]() {
        // as NotationNoteInput::endNoteInput
        is.setNoteEntryMode(false);
        is.setSlur(nullptr);
        is.update(score->selection());
    };
    auto undoable = [&](const char* name, const std::function<void()>& edit) {
        score->startCmd(TranslatableString("undoableAction", name));
        edit();
        score->endCmd();
    };

    if (startsNoteInput(command) && !is.noteEntryMode() && score->selection().isNone() && !startNoteInput()) {
        return false;
    }

    switch (command) {
    case Command::NextChord: score->move(u"next-chord");
        break;
    case Command::PrevChord: score->move(u"prev-chord");
        break;
    case Command::NextMeasure: score->move(u"next-measure");
        break;
    case Command::PrevMeasure: score->move(u"prev-measure");
        break;
    case Command::NextStaff: score->move(u"next-track");
        break;
    case Command::PrevStaff: score->move(u"prev-track");
        break;
    case Command::ExtendNextChord: score->selectMove(u"select-next-chord");
        break;
    case Command::ExtendPrevChord: score->selectMove(u"select-prev-chord");
        break;
    case Command::ExtendNextMeasure: score->selectMove(u"select-next-measure");
        break;
    case Command::ExtendPrevMeasure: score->selectMove(u"select-prev-measure");
        break;
    case Command::UpInChord:
    case Command::DownInChord: {
        // as NotationInteraction::moveChordNoteSelection
        EngravingItem* current = score->selection().element();
        if (!current || !(current->isNote() || current->isRest())) {
            return false;
        }
        EngravingItem* e = command == Command::UpInChord ? score->upAlt(current) : score->downAlt(current);
        if (!e || e == current) {
            return false;
        }
        score->select(e, SelectType::SINGLE, e->staffIdx());
        break;
    }
    case Command::Escape:
        if (is.noteEntryMode()) {
            endNoteInput();
        } else {
            score->deselectAll();
        }
        break;

    case Command::PitchUp:
    case Command::PitchDown:
    case Command::OctaveUp:
    case Command::OctaveDown: {
        // as NotationInteraction::movePitch
        const bool up = command == Command::PitchUp || command == Command::OctaveUp;
        const bool octave = command == Command::OctaveUp || command == Command::OctaveDown;
        undoable("Change pitch", [&]() { score->upDown(up, octave ? UpDownMode::OCTAVE : UpDownMode::CHROMATIC); });
        break;
    }
    case Command::Delete:
        undoable("Delete", [&]() { score->cmdDeleteSelection(); });
        break;
    case Command::Sharp:
    case Command::Flat:
    case Command::Natural: {
        const AccidentalType type = command == Command::Sharp ? AccidentalType::SHARP
                                    : command == Command::Flat ? AccidentalType::FLAT : AccidentalType::NATURAL;
        undoable("Toggle accidental", [&]() { score->toggleAccidental(type); });
        break;
    }
    case Command::Tie:
        // both start their own undoable command
        if (is.noteEntryMode()) {
            score->cmdAddTie();
        } else {
            score->cmdToggleTie();
        }
        break;
    case Command::Dot:
        undoable("Toggle augmentation dot", [&]() { score->padToggle(Pad::DOT); });
        break;
    case Command::Rest:
        if (is.noteEntryMode()) {
            score->cmdEnterRest(is.duration()); // starts its own undoable command
        } else {
            undoable("Enter rest", [&]() { score->padToggle(Pad::REST); });
        }
        break;

    case Command::ToggleNoteInput:
        if (is.noteEntryMode()) {
            endNoteInput();
        } else if (!startNoteInput()) {
            return false;
        }
        break;

    default:
        if (isDurationCommand(command)) {
            undoable("Set duration", [&]() { score->padToggle(durationPad(command)); });
        } else if (isVoiceCommand(command)) {
            const voice_idx_t voice = static_cast<voice_idx_t>(static_cast<int>(command) - static_cast<int>(Command::Voice1));
            if (is.noteEntryMode()) {
                is.setVoice(voice); // as NotationNoteInput::setCurrentVoice
            } else {
                undoable("Change voice", [&]() { score->changeSelectedElementsVoice(voice); });
            }
        } else if (isNoteCommand(command) || isChordCommand(command)) {
            // as NotationNoteInput::addNote: steps 0-6 are C-B
            const bool chord = isChordCommand(command);
            const int step = static_cast<int>(command) - static_cast<int>(chord ? Command::ChordC : Command::NoteC);
            if (!is.noteEntryMode() && !startNoteInput()) {
                return false;
            }
            // as NotationActionController::handleNoteAction: the octave follows the previous note
            // (or, adding to a chord, goes above its top note)
            NoteInputParams params;
            if (!score->resolveNoteInputParams(step, chord, params)) {
                return false;
            }
            undoable(chord ? "Add note to chord" : "Enter note", [&]() { score->cmdAddPitch(params, chord, false); });
        }
        break;
    }

    selectionChanged();
    if (score->undoStack()->currentIndex() != before) {
        m->repaint();
    }
    return true;
}

noqt::InputCursor noqt::Document::inputCursor() const
{
    InputCursor cursor;
    const InputState& is = m->score->inputState();
    const Segment* seg = is.segment();
    if (!is.noteEntryMode() || !seg || is.track() == muse::nidx) {
        return cursor;
    }
    const System* system = seg->measure() ? seg->measure()->system() : nullptr;
    const staff_idx_t staffIdx = track2staff(is.track());
    if (!system || staffIdx >= system->staves().size()) {
        return cursor;
    }
    const size_t pi = pageIndex(m->score, system->page());
    if (pi == SIZE_MAX) {
        return cursor;
    }
    // A bar over the staff, a little wider than a notehead, from 2 spaces above to 2 below
    const double sp = m->score->staff(staffIdx)->spatium(seg->tick());
    const double staffTop = system->staffYpage(staffIdx); // page coordinates
    const double staffHeight = m->score->staff(staffIdx)->staffHeight(seg->tick());
    cursor.visible = true;
    cursor.voice = static_cast<int>(is.voice());
    cursor.rect = { pi, seg->pageX() - 0.3 * sp, staffTop - 2.0 * sp, 1.8 * sp, staffHeight + 4.0 * sp };
    return cursor;
}

std::string noqt::Document::inputStateDescription() const
{
    const InputState& is = m->score->inputState();
    static const std::map<DurationType, const char*> names = {
        { DurationType::V_BREVE, "Breve" }, { DurationType::V_WHOLE, "Whole" }, { DurationType::V_HALF, "Half" },
        { DurationType::V_QUARTER, "Quarter" }, { DurationType::V_EIGHTH, "Eighth" }, { DurationType::V_16TH, "16th" },
        { DurationType::V_32ND, "32nd" }, { DurationType::V_64TH, "64th" },
    };
    const TDuration d = is.duration();
    auto it = names.find(d.type());
    std::string s = it != names.end() ? it->second : "Duration";
    if (d.dots() == 1) {
        s = "Dotted " + s;
    } else if (d.dots() > 1) {
        s = "Double dotted " + s;
    }
    s += ", voice " + std::to_string(is.voice() + 1);
    switch (is.accidentalType()) {
    case AccidentalType::SHARP: s += ", sharp";
        break;
    case AccidentalType::FLAT: s += ", flat";
        break;
    case AccidentalType::NATURAL: s += ", natural";
        break;
    default:
        break;
    }
    if (is.rest()) {
        s += ", rest";
    }
    return s;
}

noqt::InputStatus noqt::Document::inputStatus() const
{
    // as NoteInputBarModel::updateState
    InputStatus status;
    const MasterScore* score = m->score;
    const InputState& is = score->inputState();
    const Selection& sel = score->selection();
    status.noteInput = is.noteEntryMode();

    static const std::map<DurationType, Command> durations = {
        { DurationType::V_BREVE, Command::DurationBreve }, { DurationType::V_WHOLE, Command::Duration1 },
        { DurationType::V_HALF, Command::Duration2 }, { DurationType::V_QUARTER, Command::Duration4 },
        { DurationType::V_EIGHTH, Command::Duration8 }, { DurationType::V_16TH, Command::Duration16 },
        { DurationType::V_32ND, Command::Duration32 }, { DurationType::V_64TH, Command::Duration64 },
    };
    auto chordRestOf = [](const EngravingItem* e) -> const ChordRest* {
        if (e->isNote()) {
            return toNote(e)->chord();
        }
        return e->isChordRest() ? toChordRest(e) : nullptr;
    };

    DurationType type = DurationType::V_INVALID;
    if (status.noteInput) {
        type = is.duration().type();
        status.rest = is.rest();
        status.voice = static_cast<int>(is.voice());
    } else if (!sel.isNone()) {
        bool first = true;
        bool allRests = !sel.isRange();
        for (const EngravingItem* e : sel.elements()) {
            const int voice = static_cast<int>(e->voice());
            if (first || status.voice == voice) {
                status.voice = voice;
            } else {
                status.voice = -1;
            }
            allRests = allRests && e->isRest();
            const ChordRest* cr = chordRestOf(e);
            if (!cr || sel.isRange()) {
                first = false;
                continue;
            }
            if (first) {
                type = cr->durationType().type();
            } else if (type != cr->durationType().type()) {
                type = DurationType::V_INVALID;
            }
            first = false;
        }
        status.rest = allRests && !sel.elements().empty();
    }
    auto it = durations.find(type);
    if (it != durations.end()) {
        status.hasDuration = true;
        status.duration = it->second;
        status.dots = is.duration().dots();
    }

    switch (is.accidentalType()) {
    case AccidentalType::SHARP: status.accidental = InputStatus::Accidental::Sharp;
        break;
    case AccidentalType::FLAT: status.accidental = InputStatus::Accidental::Flat;
        break;
    case AccidentalType::NATURAL: status.accidental = InputStatus::Accidental::Natural;
        break;
    default:
        break;
    }

    // as NoteInputBarModel::updateTieState
    const std::vector<Note*> notes = sel.noteList();
    status.tie = !notes.empty();
    for (const Note* n : notes) {
        status.tie = status.tie && n->tieFor() != nullptr;
    }
    return status;
}

noqt::Playback noqt::Document::playback(bool fromStart) const
{
    Playback pb;
    MasterScore* score = m->score;
    const RepeatList& repeats = score->repeatList(true); // repeats played out

    // Start: the first time the selection's tick is played
    const int startTick = !fromStart && !score->selection().isNone() ? score->selection().tickStart().ticks() : 0;
    int startUtick = 0;
    for (const RepeatSegment* rs : repeats) {
        if (startTick >= rs->tick && startTick < rs->endTick()) {
            startUtick = startTick + rs->utick - rs->tick;
            break;
        }
    }
    const double t0 = repeats.utick2utime(startUtick);

    for (const RepeatSegment* rs : repeats) {
        const int offset = rs->utick - rs->tick; // tick -> utick in this pass
        for (const Measure* measure : rs->measureList()) {
            const System* system = measure->system();
            for (const Segment* seg = measure->first(SegmentType::ChordRest); seg; seg = seg->next(SegmentType::ChordRest)) {
                const int utick = seg->tick().ticks() + offset;
                if (utick < startUtick) {
                    continue;
                }
                const double time = repeats.utick2utime(utick) - t0;
                bool hasChordRest = false;
                for (track_idx_t track = 0; track < score->ntracks(); ++track) {
                    const EngravingItem* e = seg->element(track);
                    if (!e || !e->isChordRest()) {
                        continue;
                    }
                    hasChordRest = true;
                    if (!e->isChord()) {
                        continue;
                    }
                    for (const Note* note : toChord(e)->notes()) {
                        // tied notes sound once, from the first (unless playback starts in the tie)
                        if (!note->play() || (note->tieBack() && utick > startUtick)) {
                            continue;
                        }
                        const Chord* last = note->lastTiedNote()->chord();
                        const int endTick = std::min(last->tick().ticks() + last->actualTicks().ticks(), rs->endTick());
                        const double end = repeats.utick2utime(endTick + offset) - t0;
                        PlayNote n;
                        n.start = time;
                        n.duration = std::max(0.0, end - time);
                        n.pitch = note->ppitch();
                        n.staff = static_cast<int>(track2staff(track));
                        n.voice = static_cast<int>(track2voice(track));
                        pb.notes.push_back(n);
                        pb.length = std::max(pb.length, end);
                    }
                }
                // The cursor: a line through the system at the chord
                if (hasChordRest && system && !system->staves().empty()) {
                    const size_t pi = pageIndex(score, system->page());
                    if (pi != SIZE_MAX) {
                        const staff_idx_t lastStaff = system->staves().size() - 1;
                        const double sp = score->style().spatium();
                        const double top = system->staffYpage(0) - sp;
                        const double bottom = system->staffYpage(lastStaff) + score->staff(lastStaff)->staffHeight(seg->tick()) + sp;
                        PlayPosition p;
                        p.time = time;
                        p.cursor = { pi, seg->pageX(), top, 0.0, bottom - top };
                        pb.positions.push_back(p);
                    }
                }
            }
        }
    }
    std::stable_sort(pb.positions.begin(), pb.positions.end(),
                     [](const PlayPosition& a, const PlayPosition& b) { return a.time < b.time; });
    return pb;
}

std::vector<int> noqt::Document::selectedPitches() const
{
    std::vector<int> pitches;
    const Selection& sel = m->score->selection();
    if (sel.isNone() || sel.isRange()) {
        return pitches;
    }
    // the whole chord of each selected note (as MuseScore's "Play chord when editing")
    std::vector<const Chord*> chords;
    for (const EngravingItem* e : sel.elements()) {
        if (!e->isNote()) {
            continue;
        }
        const Chord* chord = toNote(e)->chord();
        if (std::find(chords.begin(), chords.end(), chord) != chords.end()) {
            continue;
        }
        chords.push_back(chord);
        for (const Note* n : chord->notes()) {
            if (n->play()) {
                pitches.push_back(n->ppitch());
            }
        }
    }
    return pitches;
}

std::string noqt::resourcePath(const std::string& relative)
{
    const std::string root = g_resourceRoot.empty() ? std::string(MU_SOURCE_ROOT) : g_resourceRoot;
    return root + "/" + relative;
}

bool noqt::renderGlyph(const std::string& fontPath, uint32_t codepoint, int pixelSize, int box, std::vector<uint8_t>& coverage)
{
    // One face per font file, kept for the life of the process
    static FT_Library library = nullptr;
    static std::map<std::string, FT_Face> faces;
    coverage.assign(static_cast<size_t>(box) * static_cast<size_t>(box), 0);
    if (!library && FT_Init_FreeType(&library) != 0) {
        library = nullptr;
        return false;
    }
    FT_Face& face = faces[fontPath];
    if (!face && FT_New_Face(library, fontPath.c_str(), 0, &face) != 0) {
        face = nullptr;
        return false;
    }
    const FT_UInt index = FT_Get_Char_Index(face, codepoint);
    if (index == 0) {
        return false;
    }
    // Scale down until the ink fits the box
    for (int size = pixelSize; size >= 4; --size) {
        FT_Set_Pixel_Sizes(face, 0, static_cast<FT_UInt>(size));
        if (FT_Load_Glyph(face, index, FT_LOAD_DEFAULT) != 0 || FT_Render_Glyph(face->glyph, FT_RENDER_MODE_NORMAL) != 0) {
            return false;
        }
        // Placed as Qt draws centred text: the advance centred across, the line
        // (ascender to descender) centred down, so glyphs of a set (the note
        // values) line up with each other
        const FT_GlyphSlot g = face->glyph;
        const FT_Bitmap& bm = g->bitmap;
        const int w = static_cast<int>(bm.width);
        const int h = static_cast<int>(bm.rows);
        const int ascender = static_cast<int>(face->size->metrics.ascender >> 6);
        const int lineHeight = static_cast<int>((face->size->metrics.ascender - face->size->metrics.descender) >> 6);
        const int advance = static_cast<int>(g->advance.x >> 6);
        const int x0 = (box - advance) / 2 + g->bitmap_left;
        const int y0 = (box - lineHeight) / 2 + ascender - g->bitmap_top;
        if ((x0 < 0 || y0 < 0 || x0 + w > box || y0 + h > box) && size > 4) {
            continue;
        }
        for (int y = 0; y < h; ++y) {
            for (int x = 0; x < w; ++x) {
                const int tx = x0 + x;
                const int ty = y0 + y;
                if (tx >= 0 && ty >= 0 && tx < box && ty < box) {
                    coverage[static_cast<size_t>(ty * box + tx)] = bm.buffer[y * bm.pitch + x];
                }
            }
        }
        return true;
    }
    return false;
}

size_t noqt::Document::revision() const
{
    return m->revision;
}

bool noqt::Document::canUndo() const
{
    return m->score->undoStack()->canUndo();
}

bool noqt::Document::canRedo() const
{
    return m->score->undoStack()->canRedo();
}

bool noqt::Document::undo()
{
    if (!canUndo()) {
        return false;
    }
    m->score->undoRedo(/*undo*/ true, nullptr);
    m->repaint();
    return true;
}

bool noqt::Document::redo()
{
    if (!canRedo()) {
        return false;
    }
    m->score->undoRedo(/*undo*/ false, nullptr);
    m->repaint();
    return true;
}

bool noqt::Document::isModified() const
{
    return m->score->undoStack()->currentIndex() != m->savedUndoIndex;
}

// --- New score, measures ----------------------------------------------------------

namespace {
// As MasterNotation's clearMeasures (notation/internal/masternotation.cpp)
void clearMeasures(MasterScore* masterScore)
{
    for (Score* score : masterScore->scoreList()) {
        for (Part* part : score->parts()) {
            part->removeNonPrimaryInstruments();
        }
        MeasureBaseList* measures = score->measures();
        for (MeasureBase* measure = measures->first(); measure; measure = measure->next()) {
            measure->deleteLater();
        }
        auto spanners = score->spanner();
        for (auto spanner = spanners.begin(); spanner != spanners.end(); ++spanner) {
            score->removeSpanner(spanner->second);
        }
        measures->clear();
    }
    masterScore->setPlaylistDirty();
    masterScore->updateRepeatList();
}

// As MasterNotation's createMeasures, without a pickup measure
void createMeasures(MasterScore* masterScore, const noqt::NewScoreOptions& options)
{
    const Fraction timesig(options.timeNumerator, options.timeDenominator);
    masterScore->sigmap()->add(0, timesig);

    KeySigEvent keySigEvent;
    keySigEvent.setConcertKey(static_cast<Key>(std::clamp(options.keyFifths, -7, 7)));
    for (Staff* staff : masterScore->staves()) {
        staff->keyList()->clear();
    }

    for (int i = 0; i < options.measures; ++i) {
        MeasureBase* measureBase = masterScore->insertMeasure();
        Measure* measure = measureBase && measureBase->isMeasure() ? toMeasure(measureBase) : nullptr;
        if (!measure) {
            break;
        }
        measure->setTimesig(timesig);
        if (i > 0) {
            measure->setTicks(timesig);
            continue;
        }
        measure->adjustToLen(timesig);
        TimeSig* ts = Factory::createTimeSig(masterScore->dummy()->segment());
        ts->setSig(timesig, TimeSigType::NORMAL);
        masterScore->cmdAddTimeSig(measure, /*staffIdx*/ 0, ts, /*local*/ false);
        for (Staff* staff : masterScore->staves()) {
            masterScore->undoChangeKeySig(staff, measure->tick(), keySigEvent);
        }
    }
}

const char* BUILT_IN_TEMPLATE = "/share/templates/02-Choral/04-SATB_Closed_Score/04-SATB_Closed_Score.mscx";

std::string templateFile(const noqt::NewScoreOptions& options)
{
    return options.templatePath.empty() ? g_resourceRoot + BUILT_IN_TEMPLATE : options.templatePath;
}

//! Loads a template score, with the compatibility fixes the app makes when opening a file
MasterScore* loadTemplate(const std::string& path, std::string& error)
{
    MasterScore* score = compat::ScoreAccess::createMasterScoreWithBaseStyle(nullptr);
    Ret ret = compat::loadMsczOrMscx(score, io::path_t(path), false);
    if (!ret) {
        error = "can't read the template " + path + ": " + ret.toString();
        delete score;
        return nullptr;
    }
    compat::EngravingCompat::doPreLayoutCompatIfNeeded(score);
    return score;
}

//! Replaces the words of a text, keeping the formatting tags around them:
//! "<font size="17"/>Song Title" -> "<font size="17"/>Evening Hymn"
String replaceWordsKeepingFormat(const String& xml, const std::string& words)
{
    const std::string s = xml.toStdString();
    size_t start = 0;
    while (start < s.size() && s[start] == '<') {
        const size_t close = s.find('>', start);
        if (close == std::string::npos) {
            break;
        }
        start = close + 1;
    }
    size_t end = s.size();
    while (end > start && s[end - 1] == '>') {
        const size_t open = s.rfind('<', end - 1);
        if (open == std::string::npos || open < start || s.compare(open, 2, "</") != 0) {
            break;
        }
        end = open;
    }
    return String::fromStdString(s.substr(0, start)) + TextBase::plainToXmlText(String::fromStdString(words))
           + String::fromStdString(s.substr(end));
}
}

bool noqt::readTemplateDefaults(const std::string& templatePath, NewScoreOptions& options, std::string& error)
{
    NewScoreOptions withPath;
    withPath.templatePath = templatePath;
    MasterScore* score = loadTemplate(templateFile(withPath), error);
    if (!score) {
        return false;
    }
    if (score->nstaves() > 0) {
        options.keyFifths = static_cast<int>(score->staff(0)->key(Fraction(0, 1)));
    }
    const Fraction timesig = score->sigmap()->timesig(Fraction(0, 1)).nominal();
    if (timesig.numerator() > 0 && timesig.denominator() > 0) {
        options.timeNumerator = timesig.numerator();
        options.timeDenominator = timesig.denominator();
    }
    delete score;
    return true;
}

std::unique_ptr<noqt::Document> noqt::Document::create(const NewScoreOptions& options, std::string& error)
{
    if (options.measures < 1 || options.timeNumerator < 1 || options.timeDenominator < 1) {
        error = "a score needs at least one measure and a valid time signature";
        return nullptr;
    }
    MasterScore* score = loadTemplate(templateFile(options), error);
    if (!score) {
        return nullptr;
    }
    std::unique_ptr<Document> doc(new Document());
    doc->m->score = score;

    // As MasterNotation::setupNewScore / applyOptions, for a score made from a template
    score->undoStack()->setLocked(true);
    score->setMetaTag(u"workTitle", String::fromStdString(options.title));
    score->setMetaTag(u"composer", String::fromStdString(options.composer));
    score->setMetaTag(u"lyricist", String::fromStdString(options.lyricist));

    // The template's title frame: its settings, as the app, and also its texts with their
    // formatting (the app makes new texts in the default style)
    VBox* titleFrame = nullptr;
    std::vector<Text*> titleTexts;
    if (MeasureBase* mb = score->first(); mb && mb->isVBox()) {
        const VBox* tvb = toVBox(mb);
        titleFrame = Factory::createTitleVBox(score->dummy()->system());
        titleFrame->setBoxHeight(tvb->boxHeight());
        titleFrame->setBoxWidth(tvb->boxWidth());
        titleFrame->setTopGap(tvb->topGap());
        titleFrame->setBottomGap(tvb->bottomGap());
        titleFrame->setTopMargin(tvb->topMargin());
        titleFrame->setBottomMargin(tvb->bottomMargin());
        titleFrame->setLeftMargin(tvb->leftMargin());
        titleFrame->setRightMargin(tvb->rightMargin());
        titleFrame->setAutoSizeEnabled(tvb->isAutoSizeEnabled());
        for (EngravingItem* e : tvb->el()) {
            if (e->isText()) {
                titleTexts.push_back(toText(e->clone()));
            }
        }
    }
    score->clearSystemLocks();
    clearMeasures(score);

    auto setPaper = [score](double width, double height) {
        MStyle& style = score->style();
        const double oldWidth = style.styleD(Sid::pageWidth);
        style.set(Sid::pageWidth, width);
        style.set(Sid::pageHeight, height);
        style.set(Sid::pagePrintableWidth, style.styleD(Sid::pagePrintableWidth) + width - oldWidth);
        style.precomputeValues();
    };
    switch (options.paper) {
    case NewScoreOptions::Paper::Letter: setPaper(8.5, 11.0);
        break;
    case NewScoreOptions::Paper::A4: setPaper(210.0 / 25.4, 297.0 / 25.4);
        break;
    case NewScoreOptions::Paper::Template:
        break;
    }

    score->checkChordList();
    createMeasures(score, options);

    const bool hasTitle = !options.title.empty() || !options.composer.empty() || !options.lyricist.empty();
    if (hasTitle || !titleTexts.empty()) {
        MeasureBase* first = score->measures()->first();
        if (!first->isVBox()) {
            if (!titleFrame) {
                titleFrame = Factory::createTitleVBox(score->dummy()->system());
            }
            titleFrame->setTick(Fraction(0, 1));
            titleFrame->setNext(first);
            score->measures()->add(titleFrame);
            for (Text* t : titleTexts) {
                t->setParent(titleFrame);
                titleFrame->add(t);
            }
            titleTexts.clear();
            titleFrame = nullptr; // owned by the score now
        }
        auto setText = [score](TextStyleType type, const std::string& words) {
            if (words.empty()) {
                return; // the template's text stays
            }
            if (Text* item = score->getText(type)) {
                item->setXmlText(replaceWordsKeepingFormat(item->xmlText(), words));
            } else if (TextBase* added = score->addText(type)) {
                added->setPlainText(String::fromStdString(words));
            }
        };
        setText(TextStyleType::TITLE, options.title);
        setText(TextStyleType::COMPOSER, options.composer);
        setText(TextStyleType::LYRICIST, options.lyricist);
    }
    for (Text* t : titleTexts) {
        delete t; // not used
    }
    delete titleFrame; // not used

    score->setUpTempoMap();
    score->autoUpdateSpatium();
    {
        ScoreLoad sl;
        for (Score* s : score->scoreList()) {
            s->doLayout();
        }
    }
    score->undoStack()->setLocked(false);

    doc->m->savedUndoIndex = score->undoStack()->currentIndex();
    doc->m->repaint();
    return doc;
}

bool noqt::Document::addMeasures(int count, bool beforeSelection)
{
    // as NotationInteraction::addBoxes
    MasterScore* score = m->score;
    if (count < 1) {
        return false;
    }
    MeasureBase* before = nullptr;
    if (beforeSelection) {
        const Selection& sel = score->selection();
        if (sel.isRange() && sel.startSegment()) {
            before = sel.startSegment()->measure();
        } else if (!sel.elements().empty()) {
            for (EngravingItem* e : sel.elements()) {
                MeasureBase* mb = e->findMeasureBase();
                if (mb && (!before || mb->index() < before->index())) {
                    before = mb;
                }
            }
        }
        if (!before) {
            return false;
        }
    }
    const size_t undoBefore = score->undoStack()->currentIndex();
    const int firstIndex = before ? before->index() : static_cast<int>(score->measures()->size());

    Score::InsertMeasureOptions insertOptions;
    insertOptions.createEmptyMeasures = false;
    insertOptions.moveSignaturesClef = true;
    insertOptions.needDeselectAll = false;
    score->startCmd(TranslatableString("undoableAction", "Add measures"));
    for (int i = 0; i < count; ++i) {
        // through Score, as the app: MasterScore::insertMeasure hides this overload
        static_cast<Score*>(score)->insertMeasure(ElementType::MEASURE, before, insertOptions);
    }
    score->endCmd();
    if (score->undoStack()->currentIndex() == undoBefore) {
        return false;
    }
    // Select the first new measure, as the app does
    if (MeasureBase* first = score->measure(firstIndex)) {
        score->select(first, SelectType::SINGLE, 0);
    }
    if (!score->inputState().noteEntryMode()) {
        score->inputState().update(score->selection());
    }
    m->repaint();
    return true;
}

bool noqt::Document::deleteSelectedMeasures()
{
    // as NotationInteraction::removeSelectedMeasures
    MasterScore* score = m->score;
    MeasureBase* first = nullptr;
    MeasureBase* last = nullptr;
    for (EngravingItem* e : score->selection().elements()) {
        MeasureBase* mb = e->findMeasureBase();
        if (!mb) {
            continue;
        }
        if (!first || mb->index() < first->index()) {
            first = mb;
        }
        if (!last || mb->index() > last->index()) {
            last = mb;
        }
    }
    if (!first || !last || !first->isMeasure() || !last->isMeasure()) {
        return false;
    }
    // A score needs at least one measure (layout and drawing assume it)
    const int deleting = 1 + toMeasure(last)->measureIndex() - toMeasure(first)->measureIndex();
    if (deleting >= static_cast<int>(score->nmeasures())) {
        return false;
    }
    const size_t undoBefore = score->undoStack()->currentIndex();
    score->select(first, SelectType::REPLACE, 0);
    score->select(last, SelectType::RANGE, 0);
    score->startCmd(TranslatableString("undoableAction", "Delete measures"));
    score->cmdTimeDelete();
    score->endCmd();
    if (score->undoStack()->currentIndex() == undoBefore) {
        return false;
    }
    if (!score->inputState().noteEntryMode()) {
        score->inputState().update(score->selection());
    }
    m->repaint();
    return true;
}

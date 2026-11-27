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

    ~Impl() { delete score; }

    //! Paints each page into recorded draw commands; exports and renders replay them.
    //! Painted as for printing: selection is shown by the UI, not in the page.
    void repaint()
    {
        pages.clear();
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

bool noqt::Document::apply(EditCommand command)
{
    MasterScore* score = m->score;
    if (!hasSelection()) {
        return false;
    }
    const size_t before = score->undoStack()->currentIndex();
    switch (command) {
    case EditCommand::PitchUp:
    case EditCommand::PitchDown:
        // as NotationInteraction::movePitch
        score->startCmd(TranslatableString("undoableAction", "Change pitch"));
        score->upDown(command == EditCommand::PitchUp, UpDownMode::CHROMATIC);
        score->endCmd();
        break;
    }
    if (score->undoStack()->currentIndex() == before) {
        return false;
    }
    m->repaint();
    return true;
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

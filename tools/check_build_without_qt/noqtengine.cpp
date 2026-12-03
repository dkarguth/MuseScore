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
#include "documentimpl.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <map>
#include <set>

#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_SFNT_NAMES_H
#include FT_TRUETYPE_IDS_H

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
#include "engraving/dom/slur.h"
#include "engraving/dom/tuplet.h"
#include "engraving/infrastructure/imimedata.h"
#include "engraving/rw/xmlreader.h"
#include "engraving/dom/box.h"
#include "engraving/dom/part.h"
#include "engraving/dom/factory.h"
#include "engraving/dom/key.h"
#include "engraving/dom/sig.h"
#include "engraving/dom/text.h"
#include "engraving/dom/timesig.h"
#include "engraving/infrastructure/mscio.h"
#include "engraving/dom/chord.h"
#include "engraving/dom/hook.h"
#include "engraving/dom/stem.h"
#include "engraving/dom/input.h"
#include "engraving/dom/drumset.h"
#include "engraving/dom/instrtemplate.h"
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
#include "pdfexport.h"
#include "pngexport.h"
#include "raster.h"
#include "stdfilesystem.h"
#include "svgexport.h"

using namespace muse;
using namespace muse::draw;
using namespace mu::engraving;

static const std::string MODULE = "noqtengine";

// Folder laid out like the source tree with the engine's resources (see EngineOptions)
static std::string g_resourceRoot;
static std::set<std::string> g_fontFamilies; // for fontFamilies()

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

    // Formatting marks (system breaks...), in MuseScore's UI icons
    const std::string icons = g_resourceRoot + "/src/framework/ui/data/MusescoreIcon.ttf";
    fdb->addFont(FontDataKey(u"MusescoreIcon"), io::path_t(icons));
    fdb->setDefaultFont(Font::Type::Icon, FontDataKey(u"MusescoreIcon"));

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

//! The family name Windows programs show (name 1 of the font): FreeType's is the
//! typographic family where there is one, e.g. "DejaVu Sans" for "DejaVu Sans Condensed"
static std::string windowsFamilyName(FT_Face face)
{
    std::string result;
    const FT_UInt count = FT_Get_Sfnt_Name_Count(face);
    for (FT_UInt i = 0; i < count; ++i) {
        FT_SfntName name;
        if (FT_Get_Sfnt_Name(face, i, &name) != 0 || name.name_id != TT_NAME_ID_FONT_FAMILY
            || name.platform_id != TT_PLATFORM_MICROSOFT || name.encoding_id != TT_MS_ID_UNICODE_CS) {
            continue;
        }
        const bool english = name.language_id == TT_MS_LANGID_ENGLISH_UNITED_STATES;
        if (!english && !result.empty()) {
            continue;
        }
        String s; // UTF-16, big endian
        for (FT_UInt k = 0; k + 1 < name.string_len; k += 2) {
            s.append(Char(static_cast<char16_t>((name.string[k] << 8) | name.string[k + 1])));
        }
        result = s.toStdString();
        if (english) {
            break;
        }
    }
    return result;
}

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
                const std::string windowsName = windowsFamilyName(face);
                if (!windowsName.empty() && windowsName != face->family_name) {
                    fonts[windowsName][key] = e.path().u8string();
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
        error = "engine already initialized";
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
    for (const auto& f : systemFonts) {
        if (f.first[0] != '.') {
            g_fontFamilies.insert(f.first);
        }
    }
    for (const char* family : { "Edwin", "FreeSerif", "FreeSans", "Campania", "Leland Text", "Bravura Text" }) {
        g_fontFamilies.insert(family);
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
    Drumset::initDrumset();
    // moving a handle with the arrows, as EngravingModule::onInit (in staff spaces)
    MScore::setNudgeStep(0.1);
    MScore::setNudgeStep10(1.0);  // Ctrl
    MScore::setNudgeStep50(0.01); // Alt
    // Without these, a score's instrument order loses entries when it is saved
    if (!loadInstrumentTemplates(":/engraving/instruments/instruments.xml")
        || !loadInstrumentTemplates(":/engraving/instruments/orders.xml")) {
        error = "instruments not found in " + root;
        return false;
    }

    inited = true;
    return true;
}

// --- Document ---------------------------------------------------------------

void noqt::Document::Impl::repaint()
{
    pages.clear();
    ++revision;
    // the selection's colours mustn't stay in the pages: it changes without a repaint
    std::vector<EngravingItem*> selected;
    for (EngravingItem* e : score->selection().elements()) {
        if (e->selected()) {
            e->setSelected(false);
            selected.push_back(e);
        }
    }
    for (size_t pi = 0; pi < score->pages().size(); ++pi) {
        pages.push_back(paintPage(pi, false));
    }
    for (EngravingItem* e : selected) {
        e->setSelected(true);
    }
}

std::shared_ptr<DrawData> noqt::Document::Impl::paintPage(size_t page, bool printing, const std::function<void(Painter&)>& extra) const
{
    auto provider = std::make_shared<BufferedPaintProvider>();
    {
        Painter painter(provider, "page");
        rendering::IScoreRenderer::ScorePaintOptions opt;
        opt.isSetViewport = false;
        opt.isMultiPage = false;
        opt.isPrinting = printing;
        opt.fromPage = static_cast<int>(page);
        opt.toPage = static_cast<int>(page);
        rendering::score::Paint::paintScore(&painter, score, opt);
        if (extra) {
            extra(painter);
        }
        painter.endDraw();
    }
    return provider->drawData();
}

noqt::Document::Document()
    : m(std::make_unique<Impl>())
{
}

noqt::Document::~Document()
{
    if (m && m->score) {
        noqt::detail::forgetStyleState(m->score);
    }
}

//! What EngravingProject::setupMasterScore does with a score just read. (Without the padding
//! tables, the score's own distances - lyrics, barlines, accidentals... - had no effect.)
static void setupScore(MasterScore* score)
{
    score->createPaddingTable();
    score->connectTies();
    score->undoRemoveStaleTieJumpPoints(false);
    for (Score* s : score->scoreList()) {
        s->setLayoutAll();
        s->createPaddingTable();
    }
}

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
    setupScore(score);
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
    return ::writeSvg(*m->paintPage(page, true), SizeF(info.width, info.height), path, stats);
}

bool noqt::Document::exportPdf(const std::string& path, size_t firstPage, size_t lastPage, std::string& error) const
{
    PdfExporter pdf(title(), m->score->metaTag(u"composer").toStdString());
    RenderStats stats;
    for (size_t i = firstPage; i <= lastPage && i < m->pages.size(); ++i) {
        const PageInfo info = page(i);
        pdf.addPage(*m->paintPage(i, true), SizeF(info.width, info.height), stats);
    }
    const std::string file = pdf.finish();
    const Ret ret = io::File::writeFile(io::path_t(path), ByteArray(file.data(), file.size()));
    if (!ret) {
        error = ret.toString();
    }
    return bool(ret);
}

bool noqt::Document::exportPng(const std::string& path, size_t pageIdx, const PictureOptions& options, std::string& error) const
{
    if (pageIdx >= m->pages.size() || options.dpi < 10 || options.dpi > 2400) {
        error = "no such page, or an unusable resolution";
        return false;
    }
    const PageInfo info = page(pageIdx);
    const double scale = options.dpi / UNITS_PER_INCH;
    RectF area(0, 0, info.width, info.height);
    if (options.trim) {
        // as MuseScore: the box around what is printed, and the margin
        const double margin = options.trimMargin / scale;
        area = m->score->pages().at(pageIdx)->tbbox().adjusted(-margin, -margin, margin, margin);
    }
    PngOptions png;
    png.width = std::max(1, static_cast<int>(std::lround(area.width() * scale)));
    png.height = std::max(1, static_cast<int>(std::lround(area.height() * scale)));
    png.dpi = options.dpi;
    png.transparent = options.transparent;
    png.grayscale = options.grayscale;
    const std::shared_ptr<DrawData> drawing = m->paintPage(pageIdx, true);
    PageRasterizer rasterizer;
    RenderStats stats;
    const std::string file = makePng(png, [&](int y, int count, uint8_t* rgb) {
        rasterizer.render(*drawing, scale, area.x(), area.y() + y / scale, rgb, png.width, count, png.width * 3, stats, false);
    });
    if (file.empty()) {
        error = "can't compress the picture";
        return false;
    }
    const Ret ret = io::File::writeFile(io::path_t(path), ByteArray(file.data(), file.size()));
    if (!ret) {
        error = ret.toString();
    }
    return bool(ret);
}

bool noqt::Document::exportSvg(const std::string& path, size_t pageIdx, std::string& error) const
{
    RenderStats stats;
    if (!writeSvg(pageIdx, path, stats)) {
        error = "can't write the file";
        return false;
    }
    return true;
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
    m->endEditText(); // as MuseScore, anything else ends text editing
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

namespace noqt::detail {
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

using noqt::detail::pageOf;
using noqt::detail::pageIndex;

bool noqt::Document::selectAt(size_t pageIdx, double x, double y, SelectMode mode)
{
    m->endEditText(); // as MuseScore, anything else ends text editing
    MasterScore* score = m->score;
    if (mode == SelectMode::Single) {
        score->deselectAll();
    }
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
        if (!e->selectable() || (!e->visible() && !score->isShowInvisible()) || e->isMeasure() || e->isPage() || e->isSystem() || e->isStaffLines()) {
            continue;
        }
        const RectF b = e->pageBoundingRect();
        const double a = b.width() * b.height();
        // a frame only where there is nothing else
        if (best && best->isBox() != e->isBox()) {
            if (best->isBox()) {
                best = e;
                bestArea = a;
            }
            continue;
        }
        if (!best || e->z() > best->z() || (e->z() == best->z() && a < bestArea)) {
            best = e;
            bestArea = a;
        }
    }
    // a flag covers the end of its stem: the stem instead, so that its length can be dragged
    // (the flag itself has nothing more to edit)
    if (best && best->isHook() && toHook(best)->chord() && toHook(best)->chord()->stem()) {
        best = toHook(best)->chord()->stem();
    }
    staff_idx_t staff = best ? best->staffIdx() : muse::nidx;
    if (!best) {
        best = m->measureAt(pageIdx, x, y, staff); // selects the measure as a range
    }
    if (!best) {
        return false;
    }
    if (mode == SelectMode::Add && best->selected() && !best->isMeasure()) {
        score->deselect(best);
    } else {
        if (mode == SelectMode::Add && score->selection().isRange()) {
            score->selection().setState(SelState::LIST); // as NotationInteraction::doSelect
        }
        const SelectType types[] = { SelectType::SINGLE, SelectType::ADD, SelectType::RANGE };
        score->select(best, types[static_cast<int>(mode)], staff);
    }
    score->update(); // a range selection is completed here
    if (!score->inputState().noteEntryMode()) {
        score->inputState().update(score->selection()); // as the app on selection changes
    }
    return true;
}

void noqt::Document::renderSelection(size_t page, double scale, double originX, double originY,
                                     uint8_t* rgb, int width, int height, int stride) const
{
    const Selection& sel = m->score->selection();
    if (page >= m->pages.size()) {
        return;
    }
    const Page* p = m->score->pages()[page];
    auto provider = std::make_shared<BufferedPaintProvider>();
    {
        Painter painter(provider, "selection");
        rendering::PaintOptions opt; // not printing: selected items in their selection colour
        for (const EngravingItem* e : sel.elements()) {
            if (pageOf(e) == p) {
                rendering::score::Paint::paintItem(painter, e, opt);
            }
        }
        painter.endDraw();
    }
    if (!m->rasterizer) {
        m->rasterizer = std::make_unique<PageRasterizer>();
    }
    RenderStats stats;
    m->rasterizer->render(*provider->drawData(), scale, originX, originY, rgb, width, height, stride, stats, false);
}

bool noqt::Document::isRangeSelection() const
{
    return m->score->selection().isRange();
}

std::vector<noqt::PageRect> noqt::Document::rangeRects() const
{
    // as MuseScore draws a range: per system, a box around the selected staves
    // from the first selected element to the last
    std::vector<PageRect> rects;
    const Selection& sel = m->score->selection();
    if (!sel.isRange()) {
        return rects;
    }
    std::map<const System*, RectF> spans;
    for (const EngravingItem* e : sel.elements()) {
        const EngravingItem* s = e->findAncestor(ElementType::SYSTEM);
        if (!s) {
            continue;
        }
        const RectF b = e->pageBoundingRect();
        auto it = spans.find(toSystem(s));
        if (it == spans.end()) {
            spans[toSystem(s)] = b;
        } else {
            it->second = it->second.united(b);
        }
    }
    const double sp = m->score->style().spatium();
    for (const auto& span : spans) {
        const System* system = span.first;
        const staff_idx_t first = sel.staffStart();
        const staff_idx_t last = sel.staffEnd() - 1;
        if (last >= system->staves().size()) {
            continue;
        }
        const size_t pi = pageIndex(m->score, system->page());
        if (pi == SIZE_MAX) {
            continue;
        }
        const double top = system->staffYpage(first) - sp;
        const double bottom = system->staffYpage(last) + m->score->staff(last)->staffHeight(sel.tickStart()) + sp;
        const double left = span.second.left() - 0.5 * sp;
        const double right = span.second.right() + 0.5 * sp;
        rects.push_back({ pi, left, top, right - left, bottom - top });
    }
    return rects;
}

bool noqt::Document::selectChordRest(size_t staff, size_t n)
{
    m->endEditText(); // as MuseScore, anything else ends text editing
    MasterScore* score = m->score;
    const track_idx_t track = staff2track(static_cast<staff_idx_t>(staff));
    size_t i = 0;
    for (Segment* s = score->firstSegment(SegmentType::ChordRest); s; s = s->next1(SegmentType::ChordRest)) {
        EngravingItem* e = s->element(track);
        if (!e || i++ != n) {
            continue;
        }
        if (e->isChord()) {
            e = toChord(e)->upNote();
        }
        score->select(e, SelectType::SINGLE, e->staffIdx());
        if (!score->inputState().noteEntryMode()) {
            score->inputState().update(score->selection());
        }
        return true;
    }
    return false;
}

void noqt::Document::clearSelection()
{
    m->endEditText(); // as MuseScore, anything else ends text editing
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

uintptr_t noqt::Document::selectionId() const
{
    return reinterpret_cast<uintptr_t>(m->score->selection().element());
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
    if (e->isSlurSegment()) {
        d = "Slur"; // (one piece of it, but people see a slur)
    } else if (e->isTieSegment()) {
        d = "Tie";
    }
    if (e->isNote()) {
        // plain letters: Windows 2000 and XP fonts lack the accidentals
        String name = toNote(e)->tpcUserName(false, true);
        name.replace(u"\u266D", u"b").replace(u"\u266F", u"#");
        name.replace(u"\U0001D12B", u"bb").replace(u"\U0001D12A", u"##").replace(u"\u266E", u"");
        d += " " + name.toStdString();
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
    case noqt::Command::DoubleSharp:
    case noqt::Command::DoubleFlat:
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

bool isTupletCommand(noqt::Command c)
{
    return c >= noqt::Command::Tuplet2 && c <= noqt::Command::Tuplet9;
}

// --- Clipboard: MuseScore's copy format, kept inside the composer -----------------

struct Clipboard {
    std::string mimeType;
    muse::ByteArray data;
};

Clipboard& clipboard()
{
    static Clipboard c;
    return c;
}

class ClipboardMimeData : public IMimeData
{
public:
    std::vector<std::string> formats() const override { return { clipboard().mimeType }; }
    bool hasFormat(const std::string& mimeType) const override { return !clipboard().data.empty() && mimeType == clipboard().mimeType; }
    muse::ByteArray data(const std::string& mimeType) const override
    {
        return hasFormat(mimeType) ? clipboard().data : muse::ByteArray();
    }
    bool hasImage() const override { return false; }
    std::shared_ptr<muse::draw::Pixmap> imageData() const override { return nullptr; }
};

//! As NotationInteraction::doAddSlur: per staff of a range, from its first chord to
//! its last; else from the first selected chord to the last, or to the next one.
//! (MuseScore then lets you drag the end of a single new slur; here it stays on
//! the next chord.) The last slur added, or none.
// --- Following the soprano in note input (Document::setFollowSoprano) ---

//! The soprano's chord or rest (top staff, voice 1) where the next note goes, when
//! input is elsewhere and one starts there; not in a tuplet (its duration is no note value)
ChordRest* sopranoAtInput(MasterScore* score)
{
    const InputState& is = score->inputState();
    if (!is.noteEntryMode() || !is.segment() || is.track() == muse::nidx || is.track() == 0) {
        return nullptr;
    }
    Segment* segment = score->tick2segment(is.tick(), true, SegmentType::ChordRest);
    EngravingItem* e = segment ? segment->element(0) : nullptr;
    if (!e || !e->isChordRest() || toChordRest(e)->tuplet()) {
        return nullptr;
    }
    ChordRest* cr = toChordRest(e);
    const TDuration d = cr->durationType();
    if (!d.isValid() || d.isZero() || d.type() == DurationType::V_MEASURE) {
        return nullptr;
    }
    return cr;
}

//! The chord or rest of a track at a tick, if one starts there
ChordRest* chordRestAt(MasterScore* score, const Fraction& tick, track_idx_t track)
{
    Segment* segment = score->tick2segment(tick, true, SegmentType::ChordRest);
    EngravingItem* e = segment ? segment->element(track) : nullptr;
    return e && e->isChordRest() ? toChordRest(e) : nullptr;
}

//! After a note was entered where the soprano's chord is: the soprano's slurs that
//! end there, from the same place in the entered voice
void followSopranoSlurs(MasterScore* score, const ChordRest* soprano, track_idx_t track)
{
    ChordRest* end = chordRestAt(score, soprano->tick(), track);
    if (!end || !end->isChord()) {
        return;
    }
    std::vector<ChordRest*> starts;
    for (const auto& p : score->spanner()) {
        const Spanner* sp = p.second;
        if (sp->isSlur() && sp->track() == 0 && sp->track2() == 0 && sp->tick2() == soprano->tick() && sp->tick() < sp->tick2()) {
            ChordRest* start = chordRestAt(score, sp->tick(), track);
            if (start && start->isChord() && !start->slur(end)) {
                starts.push_back(start);
            }
        }
    }
    if (starts.empty()) {
        return;
    }
    score->startCmd(TranslatableString("undoableAction", "Add slur"));
    for (ChordRest* start : starts) {
        score->addSlur(start, end, nullptr);
    }
    score->endCmd();
}

//! Enters a note or rest (enter) following the soprano: its duration first, then its
//! ties (the entered notes again, tied, as long as the soprano holds) and slurs
bool enterFollowingSoprano(MasterScore* score, const std::function<void()>& enter)
{
    InputState& is = score->inputState();
    ChordRest* soprano = sopranoAtInput(score);
    if (!soprano) {
        return false;
    }
    const track_idx_t track = is.track();
    const auto before = score->undoStack()->currentIndex();
    is.setDuration(soprano->durationType());
    enter();
    if (score->undoStack()->currentIndex() == before) {
        return true; // (nothing entered)
    }
    followSopranoSlurs(score, soprano, track);
    for (int guard = 0; guard < 64 && soprano->isChord(); ++guard) {
        const Note* top = toChord(soprano)->upNote();
        const Tie* tie = top ? top->tieFor() : nullptr;
        const Note* tiedTo = tie ? tie->endNote() : nullptr;
        ChordRest* next = tiedTo ? tiedTo->chord() : nullptr;
        ChordRest* entered = chordRestAt(score, soprano->tick(), track);
        if (!next || next->tuplet() || next->tick() != is.tick() || !entered || !entered->isChord()) {
            break;
        }
        is.setDuration(next->durationType());
        score->cmdAddTie(); // in note input: the entered notes again, tied (its own command)
        soprano = next;
        followSopranoSlurs(score, soprano, track);
    }
    return true;
}

//! A slur from one chord to another of as many notes: a slur for each pair of notes
//! instead of one for the chords, the top one above and the bottom one below. Each
//! middle one faces the way of the outer note it is nearer (above when as near to
//! both). MuseScore's slurs belong to chords, drawn by its outer notes, so a middle
//! one is drawn as the outer one is and moved onto its notes (as one moved by hand).
void slurChordNotes(MasterScore* score, Slur* slur)
{
    ChordRest* startCR = slur->startCR();
    ChordRest* endCR = slur->endCR();
    if (!startCR || !endCR || startCR == endCR || !startCR->isChord() || !endCR->isChord()) {
        return;
    }
    Chord* start = toChord(startCR);
    Chord* end = toChord(endCR);
    const size_t n = start->notes().size(); // low to high
    if (n < 2 || end->notes().size() != n) {
        return;
    }
    auto setDirection = [](Slur* s, DirectionV d) {
        s->undoChangeProperty(Pid::SLUR_DIRECTION, PropertyValue::fromValue<DirectionV>(d));
    };
    setDirection(slur, DirectionV::UP); // the top notes
    Slur* bottom = score->addSlur(start, end, nullptr);
    if (!bottom) {
        return;
    }
    setDirection(bottom, DirectionV::DOWN);

    struct Middle {
        Slur* slur;
        Slur* outer; // the top or bottom one it is drawn like
        DirectionV direction;
        Note* startNote;
        Note* endNote;
    };
    std::vector<Middle> middles;
    const Note* top = start->upNote();
    const Note* low = start->downNote();
    for (size_t i = 1; i + 1 < n; ++i) {
        Note* note = start->notes().at(i);
        // lines count down the staff: the distance to each outer note
        const int toTop = note->line() - top->line();
        const int toBottom = low->line() - note->line();
        const DirectionV direction = toTop <= toBottom ? DirectionV::UP : DirectionV::DOWN;
        Slur* s = score->addSlur(start, end, nullptr);
        if (!s) {
            continue;
        }
        setDirection(s, direction);
        middles.push_back({ s, direction == DirectionV::UP ? slur : bottom, direction, note, end->notes().at(i) });
    }
    if (middles.empty()) {
        return;
    }

    // Placed by hand: placed automatically, they would be moved off the outer notes they pass
    for (const Middle& m : middles) {
        for (SpannerSegment* segment : m.slur->spannerSegments()) {
            segment->undoChangeProperty(Pid::AUTOPLACE, false);
        }
    }
    // Each end where the outer slur's is, as far from it as its note is from the outer
    // note, with the outer one's curve a little flatter (it passes between the notes).
    // A change of the offsets also changes where layout starts from: corrected until
    // it is there.
    const double CURVE = 0.6;
    auto grip = [](const SpannerSegment* s, Grip g) {
        return toSlurSegment(s)->gripsPositions().at(static_cast<size_t>(g));
    };
    auto move = [](SpannerSegment* s, Pid pid, const PointF& by) {
        s->undoChangeProperty(pid, s->getProperty(pid).value<PointF>() + by);
    };
    for (int pass = 0; pass < 6; ++pass) {
        score->setLayoutAll();
        score->update();
        double worst = 0.0;
        for (const Middle& m : middles) {
            const bool up = m.direction == DirectionV::UP;
            const Note* startAnchor = up ? start->upNote() : start->downNote();
            const Note* endAnchor = up ? end->upNote() : end->downNote();
            const PointF noteStart(0.0, m.startNote->pagePos().y() - startAnchor->pagePos().y());
            const PointF noteEnd(0.0, m.endNote->pagePos().y() - endAnchor->pagePos().y());
            const std::vector<SpannerSegment*>& segments = m.slur->spannerSegments();
            const std::vector<SpannerSegment*>& outer = m.outer->spannerSegments();
            if (segments.empty() || segments.size() != outer.size()) {
                continue;
            }
            // where each grip of each piece should be
            for (size_t i = 0; i < segments.size(); ++i) {
                const PointF shiftStart = i == 0 ? noteStart : PointF();
                const PointF shiftEnd = i + 1 == segments.size() ? noteEnd : PointF();
                const PointF outerStart = grip(outer[i], Grip::START);
                const PointF outerEnd = grip(outer[i], Grip::END);
                const PointF wantStart = outerStart + shiftStart;
                const PointF wantEnd = outerEnd + shiftEnd;
                const std::pair<Grip, Pid> grips[] = {
                    { Grip::START, Pid::SLUR_UOFF1 }, { Grip::BEZIER1, Pid::SLUR_UOFF2 },
                    { Grip::BEZIER2, Pid::SLUR_UOFF3 }, { Grip::END, Pid::SLUR_UOFF4 },
                };
                for (int g = 0; g < 4; ++g) {
                    const double t = g / 3.0;
                    const PointF chordLine = outerStart * (1.0 - t) + outerEnd * t;
                    const PointF height = grip(outer[i], grips[g].first) - chordLine;
                    const PointF want = wantStart * (1.0 - t) + wantEnd * t + height * ((g == 0 || g == 3) ? 1.0 : CURVE);
                    const PointF fix = want - grip(segments[i], grips[g].first);
                    worst = std::max(worst, std::max(std::abs(fix.x()), std::abs(fix.y())));
                    if (std::abs(fix.x()) > 0.01 || std::abs(fix.y()) > 0.01) {
                        move(segments[i], grips[g].second, fix);
                    }
                }
            }
        }
        if (worst < 0.5) { // engraving units: 1/2400 inch
            break;
        }
    }
}

Slur* addSlurs(MasterScore* score)
{
    const Selection& sel = score->selection();
    std::vector<std::pair<ChordRest*, ChordRest*> > spans;
    auto widen = [](EngravingItem* e, ChordRest*& first, ChordRest*& last) {
        if (e->isNote()) {
            e = toNote(e)->chord();
        }
        if (!e->isChord() || toChord(e)->isTrillCueNote()) {
            return;
        }
        ChordRest* cr = toChordRest(e);
        if (!first || cr->tick() < first->tick()) {
            first = cr;
        }
        if (!last || cr->tick() > last->tick()) {
            last = cr;
        }
    };
    if (sel.isRange()) {
        for (track_idx_t track = staff2track(sel.staffStart()); track < staff2track(sel.staffEnd()); ++track) {
            ChordRest* first = nullptr;
            ChordRest* last = nullptr;
            for (EngravingItem* e : sel.uniqueElements()) {
                if (e->track() == track) {
                    widen(e, first, last);
                }
            }
            if (first && first != last) {
                spans.emplace_back(first, last);
            }
        }
    } else {
        ChordRest* first = nullptr;
        ChordRest* last = nullptr;
        for (EngravingItem* e : sel.uniqueElements()) {
            widen(e, first, last);
        }
        if (first) {
            spans.emplace_back(first, last == first ? nullptr : last);
        }
    }
    Slur* added = nullptr;
    for (const auto& span : spans) {
        const Slur* existing = span.first->slur(span.second);
        if (!existing || existing->slurDirection() != DirectionV::AUTO) {
            added = score->addSlur(span.first, span.second, nullptr);
            if (added) {
                slurChordNotes(score, added);
            }
        }
    }
    return added;
}

//! As NotationInteraction::repeatSelection (inside an undoable command)
bool repeatSelection(MasterScore* score)
{
    const Selection& sel = score->selection();
    InputState& is = score->inputState();
    if (is.noteEntryMode() && sel.isSingle()) {
        // the last chord again, at the input position
        EngravingItem* el = sel.element();
        if (!el || is.endOfScore()) {
            return false;
        }
        Chord* chord = nullptr;
        if (el->isNote()) {
            chord = toNote(el)->chord();
        } else if (el->isRest()) {
            for (Segment* s = toRest(el)->segment()->prev1WithElemsOnTrack(el->track()); s;
                 s = s->prev1WithElemsOnTrack(el->track())) {
                if (s->element(el->track())->isChord()) {
                    chord = toChord(s->element(el->track()));
                    break;
                }
            }
        }
        if (!chord) {
            return false;
        }
        const std::vector<Note*> notes = chord->notes();
        for (Note* note : notes) {
            NoteVal nval = note->noteVal();
            score->addPitch(nval, note != notes.front());
        }
        return true;
    }
    if (sel.isList()) {
        return sel.tickStart() == sel.tickEnd() && score->cmdRepeatListSelection();
    }
    if (!sel.isRange() || !sel.canCopy()) {
        return false;
    }
    XmlReader xml(sel.mimeData());
    Segment* end = sel.endSegment();
    if (end && end->segmentType() != SegmentType::ChordRest) {
        end = end->next1(SegmentType::ChordRest);
    }
    if (!end) {
        return false;
    }
    const staff_idx_t staff = sel.staffStart();
    for (track_idx_t track = staff2track(staff); track < staff2track(staff + 1); ++track) {
        if (EngravingItem* e = end->element(track)) {
            ChordRest* cr = toChordRest(e);
            return score->pasteStaff(xml, cr->segment(), cr->staffIdx());
        }
    }
    return false;
}

//! As NotationActionController::putTuplet(count): count notes in the time of the
//! next lower power of two, numbered and bracketed as the score's style says
struct TupletOptions {
    Fraction ratio;
    TupletNumberType numberType = TupletNumberType::SHOW_NUMBER;
    TupletBracketType bracketType = TupletBracketType::AUTO_BRACKET;
};

TupletOptions tupletOptions(const MasterScore* score, int count)
{
    TupletOptions options;
    options.ratio = Fraction(count, 2); // the denominator is found per note (Tuplet::computeTupletDenominator)
    options.bracketType = static_cast<TupletBracketType>(score->style().styleI(Sid::tupletBracketType));
    options.numberType = static_cast<TupletNumberType>(score->style().styleI(Sid::tupletNumberType));
    return options;
}

//! As NotationInteraction::canAddTupletToSelectedChordRests
bool canAddTuplet(const MasterScore* score)
{
    for (ChordRest* cr : score->getSelectedChordRests()) {
        if (cr->isGrace() || (cr->isChord() && toChord(cr)->isTrillCueNote())) {
            continue;
        }
        if (cr->durationType() < TDuration(DurationType::V_512TH) && cr->durationType() != TDuration(DurationType::V_MEASURE)) {
            return false;
        }
    }
    return true;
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
    if (Impl::isEditingCommand(command)) {
        return m->canExecuteEditing(command);
    }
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
    case Command::Copy:
    case Command::Cut:
        return !isNoteInputMode() && hasSelection() && m->score->selection().canCopy();
    case Command::Paste:
        return hasSelection() && !clipboard().data.empty();
    case Command::SelectAll:
        return m->score->firstMeasure() != nullptr;
    case Command::RepeatSelection:
        return hasSelection();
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
    m->endEditText(); // as MuseScore, anything else ends text editing
    MasterScore* score = m->score;
    if (!canExecute(command)) {
        return false;
    }
    InputState& is = score->inputState();
    if (Impl::isEditingCommand(command)) {
        const auto index = score->undoStack()->currentIndex();
        const bool ok = m->executeEditing(command);
        if (!is.noteEntryMode()) {
            is.update(score->selection());
        }
        if (score->undoStack()->currentIndex() != index) {
            m->repaint();
        }
        return ok;
    }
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
    case Command::Natural:
    case Command::DoubleSharp:
    case Command::DoubleFlat: {
        static const std::map<Command, AccidentalType> TYPES = {
            { Command::Sharp, AccidentalType::SHARP }, { Command::Flat, AccidentalType::FLAT },
            { Command::Natural, AccidentalType::NATURAL }, { Command::DoubleSharp, AccidentalType::SHARP2 },
            { Command::DoubleFlat, AccidentalType::FLAT2 },
        };
        const AccidentalType type = TYPES.at(command);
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
            // (cmdEnterRest starts its own undoable command)
            if (!m->followSoprano || !enterFollowingSoprano(score, [&]() { score->cmdEnterRest(is.duration()); })) {
                score->cmdEnterRest(is.duration());
            }
        } else {
            undoable("Enter rest", [&]() { score->padToggle(Pad::REST); });
        }
        break;

    case Command::Copy:
    case Command::Cut:
        // as NotationInteraction::copySelection / cutSelection
        clipboard().mimeType = score->selection().mimeType().toStdString();
        clipboard().data = score->selection().mimeData();
        if (command == Command::Cut) {
            undoable("Cut", [&]() { score->cmdDeleteSelection(); });
        }
        break;
    case Command::Paste: {
        // as NotationInteraction::pasteSelection
        ClipboardMimeData mime;
        score->startCmd(TranslatableString("undoableAction", "Paste"));
        const bool ok = score->cmdPaste(&mime, nullptr, Fraction(1, 1));
        score->endCmd(!ok);
        if (!ok) {
            return false;
        }
        break;
    }
    case Command::SelectAll:
        if (is.noteEntryMode()) {
            endNoteInput();
        }
        score->cmdSelectAll();
        break;
    case Command::RepeatSelection: {
        score->startCmd(TranslatableString("undoableAction", "Repeat selection"));
        const bool ok = repeatSelection(score);
        score->endCmd(!ok);
        if (!ok) {
            return false;
        }
        break;
    }
    case Command::Slur:
        // as NotationActionController::addSlur: in note input, a second press ends the slur
        if (is.noteEntryMode() && is.slur()) {
            score->deselect(is.slur());
            is.setSlur(nullptr);
        } else {
            const bool single = score->selection().isSingle();
            Slur* slur = nullptr;
            undoable("Add slur", [&]() { slur = addSlurs(score); });
            if (!slur) {
                return false;
            }
            if (is.noteEntryMode()) {
                // the slur follows the notes entered (NotationNoteInput::addSlur)
                is.setSlur(slur);
                if (!slur->spannerSegments().empty()) {
                    slur->spannerSegments().front()->setSelected(true);
                }
            } else if (single && !slur->spannerSegments().empty()) {
                // as MuseScore, the new slur is selected (to flip it, delete it...)
                score->select(slur->spannerSegments().front(), SelectType::SINGLE);
            }
        }
        break;
    case Command::Flip:
        undoable("Flip direction", [&]() { score->cmdFlip(); });
        break;
    case Command::DoubleDuration:
    case Command::HalveDuration: {
        // as NotationActionController::double/halveNoteInputDuration
        const bool twice = command == Command::DoubleDuration;
        if (is.noteEntryMode()) {
            undoable(twice ? "Double note input duration" : "Halve note input duration", [&]() {
                if (twice) {
                    score->cmdPadNoteIncreaseTAB();
                } else {
                    score->cmdPadNoteDecreaseTAB();
                }
            });
        } else {
            undoable(twice ? "Double duration" : "Halve duration", [&]() { score->cmdIncDecDuration(twice ? -1 : 1, false); });
        }
        break;
    }

    case Command::ToggleNoteInput:
        if (is.noteEntryMode()) {
            endNoteInput();
        } else if (!startNoteInput()) {
            return false;
        }
        break;

    default:
        if (isTupletCommand(command)) {
            // as NotationActionController::putTuplet
            if (!canAddTuplet(score)) {
                return false;
            }
            const int count = 2 + static_cast<int>(command) - static_cast<int>(Command::Tuplet2);
            const TupletOptions options = tupletOptions(score, count);
            if (is.noteEntryMode()) {
                // NotationNoteInput::addTuplet
                undoable("Add tuplet", [&]() {
                    score->expandVoice();
                    if (ChordRest* cr = is.cr()) {
                        Fraction ratio = options.ratio;
                        ratio.setDenominator(Tuplet::computeTupletDenominator(ratio.numerator(), is.ticks()));
                        score->changeCRlen(cr, is.duration());
                        score->addTuplet(cr, ratio, options.numberType, options.bracketType);
                    }
                });
            } else {
                // NotationInteraction::addTupletToSelectedChordRests
                undoable("Add tuplet", [&]() {
                    for (ChordRest* cr : score->getSelectedChordRests()) {
                        if (!cr->isGrace() && !(cr->isChord() && toChord(cr)->isTrillCueNote())) {
                            Fraction ratio = options.ratio;
                            ratio.setDenominator(Tuplet::computeTupletDenominator(ratio.numerator(), cr->ticks()));
                            score->addTuplet(cr, ratio, options.numberType, options.bracketType);
                        }
                    }
                });
            }
        } else if (isDurationCommand(command)) {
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
            auto enter = [&]() { undoable(chord ? "Add note to chord" : "Enter note", [&]() { score->cmdAddPitch(params, chord, false); }); };
            if (chord || !m->followSoprano || !enterFollowingSoprano(score, enter)) {
                enter();
            }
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
    case AccidentalType::SHARP2: status.accidental = InputStatus::Accidental::DoubleSharp;
        break;
    case AccidentalType::FLAT2: status.accidental = InputStatus::Accidental::DoubleFlat;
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
    status.slur = is.noteEntryMode() && is.slur() != nullptr;
    return status;
}

namespace {
//! Where a measure starts in its time signature: a pickup's, or the second part of a
//! split measure's, isn't at its first beat
Fraction offsetInMeasure(const Measure* measure)
{
    const Fraction nominal = measure->timesig();
    if (measure->ticks() >= nominal) {
        return Fraction(0, 1);
    }
    const Measure* prev = measure->prevMeasure();
    if (!prev) {
        return nominal - measure->ticks();
    }
    if (prev->ticks() < prev->timesig() && prev->timesig() == nominal) {
        const Fraction before = offsetInMeasure(prev) + prev->ticks();
        if (before + measure->ticks() <= nominal) {
            return before;
        }
    }
    return Fraction(0, 1);
}

void addBeats(noqt::Playback& pb, const RepeatList& repeats, const Measure* measure, int offset)
{
    const Fraction sig = measure->timesig();
    const int beatTicks = TimeSigFrac(sig.numerator(), sig.denominator()).beatTicks();
    if (beatTicks <= 0) {
        return;
    }
    const int into = offsetInMeasure(measure).ticks();
    const int start = measure->tick().ticks() + offset;
    const int end = start + measure->ticks().ticks();
    for (int tick = start + (beatTicks - into % beatTicks) % beatTicks; tick < end; tick += beatTicks) {
        noqt::PlayBeat b;
        b.time = repeats.utick2utime(tick);
        b.duration = repeats.utick2utime(tick + beatTicks) - b.time;
        b.measure = measure->no() + 1;
        b.beat = (into + tick - start) / beatTicks + 1;
        pb.beats.push_back(b);
    }
}

//! The first time a tick is played
double timeOfTick(const RepeatList& repeats, int tick, bool end)
{
    for (const RepeatSegment* rs : repeats) {
        if (end ? tick > rs->tick && tick <= rs->endTick() : tick >= rs->tick && tick < rs->endTick()) {
            return repeats.utick2utime(tick + rs->utick - rs->tick);
        }
    }
    return 0.0;
}
}

double noqt::Document::selectionTime() const
{
    const Selection& sel = m->score->selection();
    return sel.isNone() ? 0.0 : timeOfTick(m->score->repeatList(true), sel.tickStart().ticks(), false);
}

noqt::Playback noqt::Document::playback() const
{
    Playback pb;
    MasterScore* score = m->score;
    const RepeatList& repeats = score->repeatList(true); // repeats played out
    pb.start = selectionTime();
    if (score->selection().isRange()) {
        pb.rangeEnd = timeOfTick(repeats, score->selection().tickEnd().ticks(), true);
        if (pb.rangeEnd <= pb.start) {
            pb.rangeEnd = 0.0; // (the end comes only after a jump back)
        }
    }

    for (const RepeatSegment* rs : repeats) {
        const int offset = rs->utick - rs->tick; // tick -> utick in this pass
        for (const Measure* measure : rs->measureList()) {
            const System* system = measure->system();
            addBeats(pb, repeats, measure, offset);
            for (const Segment* seg = measure->first(SegmentType::ChordRest); seg; seg = seg->next(SegmentType::ChordRest)) {
                const int utick = seg->tick().ticks() + offset;
                const double time = repeats.utick2utime(utick);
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
                        if (!note->play() || (note->tieBack() && utick > rs->utick)) {
                            continue;
                        }
                        const Chord* last = note->lastTiedNote()->chord();
                        const int endTick = std::min(last->tick().ticks() + last->actualTicks().ticks(), rs->endTick());
                        const double end = repeats.utick2utime(endTick + offset);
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

std::vector<std::string> noqt::fontFamilies()
{
    return std::vector<std::string>(g_fontFamilies.begin(), g_fontFamilies.end());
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

void noqt::Document::Impl::relayoutAfterUndo()
{
    // the changed range alone leaves other measures as they were spaced before the undo
    // (e.g. after undoing a lyric's font size)
    score->setLayoutAll();
    score->update();
}

bool noqt::Document::undo()
{
    m->endEditText(); // as MuseScore, anything else ends text editing
    if (!canUndo()) {
        return false;
    }
    mu::engraving::EngravingItem* shaped = m->handleElement();
    m->score->undoRedo(/*undo*/ true, nullptr);
    m->relayoutAfterUndo();
    m->keepSelected(shaped);
    m->repaint();
    return true;
}

bool noqt::Document::redo()
{
    m->endEditText(); // as MuseScore, anything else ends text editing
    if (!canRedo()) {
        return false;
    }
    mu::engraving::EngravingItem* shaped = m->handleElement();
    m->score->undoRedo(/*undo*/ false, nullptr);
    m->relayoutAfterUndo();
    m->keepSelected(shaped);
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

// As MasterNotation's createMeasures; with a pickup, the last measure is what the pickup
// leaves of a whole one (as hymns are written)
void createMeasures(MasterScore* masterScore, const noqt::NewScoreOptions& options)
{
    const Fraction timesig(options.timeNumerator, options.timeDenominator);
    masterScore->sigmap()->add(0, timesig);
    const Fraction pickup = options.pickupNumerator > 0 && options.pickupDenominator > 0
                            ? Fraction(options.pickupNumerator, options.pickupDenominator).reduced() : Fraction(0, 1);
    const bool withPickup = pickup > Fraction(0, 1) && pickup < timesig;
    const int total = withPickup ? options.measures + 1 : options.measures;

    KeySigEvent keySigEvent;
    keySigEvent.setConcertKey(static_cast<Key>(std::clamp(options.keyFifths, -7, 7)));
    for (Staff* staff : masterScore->staves()) {
        staff->keyList()->clear();
    }

    for (int i = 0; i < total; ++i) {
        MeasureBase* measureBase = masterScore->insertMeasure();
        Measure* measure = measureBase && measureBase->isMeasure() ? toMeasure(measureBase) : nullptr;
        if (!measure) {
            break;
        }
        measure->setTimesig(timesig);
        if (i > 0) {
            if (withPickup && i == total - 1) {
                measure->adjustToLen(timesig - pickup); // the rest of the pickup's measure
            } else {
                measure->setTicks(timesig);
            }
            continue;
        }
        measure->setIrregular(withPickup); // (the pickup isn't counted)
        measure->adjustToLen(withPickup ? pickup : timesig);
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
    setupScore(score);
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
    if (options.pickupNumerator > 0
        && Fraction(options.pickupNumerator, options.pickupDenominator) >= Fraction(options.timeNumerator, options.timeDenominator)) {
        error = "the pickup has to be shorter than a measure";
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
    m->endEditText(); // as MuseScore, anything else ends text editing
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
    m->endEditText(); // as MuseScore, anything else ends text editing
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

void noqt::Document::setFollowSoprano(bool on)
{
    m->followSoprano = on;
}

bool noqt::Document::followSoprano() const
{
    return m->followSoprano;
}

std::string noqt::Document::selectionKind() const
{
    const Selection& sel = m->score->selection();
    if (sel.isNone()) {
        return std::string();
    }
    if (sel.isRange()) {
        return "range";
    }
    const EngravingItem* e = sel.element();
    if (!e) {
        return sel.elements().empty() ? std::string() : "list";
    }
    if (e->isSlurSegment()) {
        return "Slur";
    }
    if (e->isTieSegment()) {
        return "Tie";
    }
    if (e->isLyrics()) {
        return "Lyrics";
    }
    if (e->isTextBase()) {
        return "Text";
    }
    return e->typeName();
}

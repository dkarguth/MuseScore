/*
 * SPDX-License-Identifier: GPL-3.0-only
 * MuseScore-Studio-CLA-applies
 *
 * MuseScore Studio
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

#include "slidesdialog.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QSpinBox>
#include <QUrl>
#include <QVBoxLayout>

#include "translation.h"

#include "engraving/dom/masterscore.h"
#include "engraving/dom/measure.h"
#include "engraving/editing/hymnaltools.h"

#include "project/inotationproject.h"

using namespace mu::notation;
using namespace mu::engraving;

namespace {
enum SlidesSizeChoice {
    SlidesSize16x9 = 0,
    SlidesSize4x3 = 1,
    SlidesSizeCustom = 2,
};

// remembered for the session
struct SlidesLastUsed {
    int size = SlidesSize16x9;
    double customWidth = 7.11;
    double customHeight = 4.0;
    double customStaffSpace = 0.064;   // inches
    hymnal::SlidesOptions options;
};
SlidesLastUsed s_slidesLastUsed;

QString slidesTr(const char* text)
{
    return muse::qtrc("notation/slides", text);
}
}

SlidesDialog::SlidesDialog(QWidget* parent)
    : QDialog(parent), muse::Contextable(muse::iocCtxForQWidget(this))
{
    setObjectName("SlidesDialog");
    setWindowTitle(slidesTr("Convert to slides"));
    setWindowFlags(windowFlags() & ~Qt::WindowContextHelpButtonHint);

    MasterScore* score = nullptr;
    if (INotationPtr notation = context()->currentNotation()) {
        score = notation->elements()->msScore()->masterScore();
    }

    const int detectedVerses = score ? hymnal::detectVerseCount(score) : 1;
    const Fraction chorusTick = score ? hymnal::chorusTick(score) : Fraction(-1, 1);
    const bool hasChorus = chorusTick >= Fraction(0, 1);
    const bool hasRepeats = score ? hymnal::hasRepeats(score) : false;
    const hymnal::SlidesOptions& last = s_slidesLastUsed.options;

    auto* mainLayout = new QVBoxLayout(this);

    auto* intro = new QLabel(slidesTr("Creates a new score sized for slides, with the music written out once per verse. "
                                "Your score is not changed."), this);
    intro->setWordWrap(true);
    mainLayout->addWidget(intro);

    // --- song structure
    auto* structureBox = new QGroupBox(slidesTr("Song"), this);
    auto* structureForm = new QFormLayout(structureBox);

    // "detected" counts lyric lines in the verse part; with 2 lines per verse that's half as many verses
    auto* versesRow = new QHBoxLayout();
    m_verses = new QSpinBox(this);
    m_verses->setRange(1, 20);
    versesRow->addWidget(m_verses);
    auto* detectedLabel = new QLabel(this);
    versesRow->addWidget(detectedLabel);
    versesRow->addStretch();
    structureForm->addRow(slidesTr("Number of verses:"), versesRow);

    m_linesPerVerse = new QSpinBox(this);
    m_linesPerVerse->setRange(1, 4);
    // the score's own setting (Format > Style > Lyrics), used for its verse braces
    m_linesPerVerse->setValue(score ? std::clamp(score->style().styleI(Sid::lyricsLinesPerVerse), 1, 4) : 1);
    m_linesPerVerse->setToolTip(slidesTr("Use 2 when each verse has one lyric line for the first time through a repeat "
                                         "and another line for the second time"));
    structureForm->addRow(slidesTr("Lyric lines per verse:"), m_linesPerVerse);

    auto updateVerses = [this, detectedLabel, detectedVerses]() {
        const int lines = m_linesPerVerse->value();
        const int verses = std::max(1, (detectedVerses + lines - 1) / lines);
        m_verses->setValue(verses);
        detectedLabel->setText(lines == 1 ? slidesTr("(%1 detected)").arg(verses)
                               : slidesTr("(%1 detected from %2 lyric lines)").arg(verses).arg(detectedVerses));
    };
    connect(m_linesPerVerse, &QSpinBox::valueChanged, this, updateVerses);
    updateVerses();

    QString chorusText;
    if (hasChorus) {
        const Measure* m = score->tick2measure(chorusTick);
        chorusText = slidesTr("Chorus starts in measure %1. It is placed once, after the last verse.").arg(m ? m->no() + 1 : 0);
    } else {
        chorusText = slidesTr("No chorus tag found, so the whole song is treated as a verse. "
                        "To mark the chorus, select its first note and use Tools → Mark chorus start.");
    }
    auto* chorusLabel = new QLabel(chorusText, this);
    chorusLabel->setWordWrap(true);
    structureForm->addRow(slidesTr("Chorus:"), chorusLabel);

    m_expandRepeats = new QCheckBox(hasRepeats ? slidesTr("Write out repeats, alternate endings, D.S./D.C. and codas")
                                    : slidesTr("Write out repeats (none found)"), this);
    m_expandRepeats->setChecked(hasRepeats && last.expandRepeats);
    m_expandRepeats->setEnabled(hasRepeats);
    structureForm->addRow(m_expandRepeats);
    mainLayout->addWidget(structureBox);

    // --- slide size
    auto* sizeBox = new QGroupBox(slidesTr("Slide size"), this);
    auto* sizeForm = new QFormLayout(sizeBox);
    m_size = new QComboBox(this);
    m_size->addItem(slidesTr("16:9 (7.11 × 4 in)"), SlidesSize16x9);
    m_size->addItem(slidesTr("4:3 (5.333 × 4 in)"), SlidesSize4x3);
    m_size->addItem(slidesTr("Custom"), SlidesSizeCustom);
    m_size->setCurrentIndex(s_slidesLastUsed.size);
    sizeForm->addRow(slidesTr("Size:"), m_size);

    auto* customRow = new QHBoxLayout();
    m_width = new QDoubleSpinBox(this);
    m_width->setRange(1.0, 40.0);
    m_width->setDecimals(3);
    m_width->setSingleStep(0.25);
    m_width->setSuffix(slidesTr(" in"));
    m_width->setValue(s_slidesLastUsed.customWidth);
    m_height = new QDoubleSpinBox(this);
    m_height->setRange(1.0, 40.0);
    m_height->setDecimals(2);
    m_height->setSingleStep(0.25);
    m_height->setSuffix(slidesTr(" in"));
    m_height->setValue(s_slidesLastUsed.customHeight);
    customRow->addWidget(m_width);
    customRow->addWidget(new QLabel(QStringLiteral("×"), this));
    customRow->addWidget(m_height);
    customRow->addStretch();
    sizeForm->addRow(slidesTr("Width × height:"), customRow);
    mainLayout->addWidget(sizeBox);
    connect(m_size, &QComboBox::currentIndexChanged, this, &SlidesDialog::updateSizeControls);
    updateSizeControls();

    // --- layout
    auto* layoutBox = new QGroupBox(slidesTr("Layout"), this);
    auto* layoutForm = new QFormLayout(layoutBox);

    m_removeBreaks = new QCheckBox(slidesTr("Remove existing line, page and section breaks"), this);
    m_removeBreaks->setChecked(last.removeBreaks);
    layoutForm->addRow(m_removeBreaks);

    m_removeFrames = new QCheckBox(slidesTr("Remove title and text frames"), this);
    m_removeFrames->setChecked(last.removeFrames);
    layoutForm->addRow(m_removeFrames);

    m_newSlidePerVerse = new QCheckBox(slidesTr("Start each verse on a new slide"), this);
    m_newSlidePerVerse->setChecked(last.newSlidePerVerse);
    layoutForm->addRow(m_newSlidePerVerse);

    m_chorusOnNewSlide = new QCheckBox(slidesTr("Start the chorus on a new slide"),
                                       this);
    m_chorusOnNewSlide->setChecked(hasChorus && last.chorusOnNewSlide);
    m_chorusOnNewSlide->setEnabled(hasChorus);
    layoutForm->addRow(m_chorusOnNewSlide);

    m_measuresPerSystem = new QSpinBox(this);
    m_measuresPerSystem->setRange(0, 16);
    m_measuresPerSystem->setSpecialValueText(slidesTr("Automatic"));
    m_measuresPerSystem->setValue(last.measuresPerSystem);
    layoutForm->addRow(slidesTr("Measures per system:"), m_measuresPerSystem);

    m_onlyManualSystemBreaks = new QCheckBox(slidesTr("Disable automatic system breaks"), this);
    m_onlyManualSystemBreaks->setToolTip(slidesTr("Systems break only at line breaks, including the ones added by "
                                                  "\"Measures per system\". Without either, each slide is one system."));
    m_onlyManualSystemBreaks->setChecked(last.onlyManualSystemBreaks);
    layoutForm->addRow(m_onlyManualSystemBreaks);

    m_hidePageNumbers = new QCheckBox(slidesTr("Hide page numbers, headers and footers"), this);
    m_hidePageNumbers->setChecked(last.hidePageNumbersHeadersFooters);
    layoutForm->addRow(m_hidePageNumbers);
    mainLayout->addWidget(layoutBox);

    // --- appearance
    auto* lookBox = new QGroupBox(slidesTr("Appearance"), this);
    auto* lookForm = new QFormLayout(lookBox);

    m_slideSpacing = new QCheckBox(slidesTr("Use wider spacing between staves and systems"), this);
    m_slideSpacing->setChecked(last.slideSpacing);
    lookForm->addRow(m_slideSpacing);

    // staff space in inches; defaults follow the slide size (see updateSizeControls)
    m_spatium = new QDoubleSpinBox(this);
    m_spatium->setRange(0.0, 0.25);
    m_spatium->setDecimals(3);
    m_spatium->setSingleStep(0.002);
    m_spatium->setSuffix(slidesTr(" in"));
    m_spatium->setSpecialValueText(slidesTr("Keep current"));
    m_spatium->setToolTip(slidesTr("Distance between staff lines; larger values make the music bigger. "
                                   "Defaults: 0.064 in for 16:9, 0.060 in for 4:3"));
    lookForm->addRow(slidesTr("Staff space:"), m_spatium);
    updateSizeControls();

    auto* lyricsRow = new QHBoxLayout();
    m_lyricsSize = new QDoubleSpinBox(this);
    m_lyricsSize->setRange(0.0, 72.0);
    m_lyricsSize->setDecimals(1);
    m_lyricsSize->setSuffix(slidesTr(" pt"));
    m_lyricsSize->setSpecialValueText(slidesTr("Keep current"));
    m_lyricsSize->setValue(last.lyricsFontSize);
    m_lyricsBold = new QCheckBox(slidesTr("Bold"), this);
    m_lyricsBold->setChecked(last.lyricsBold);
    lyricsRow->addWidget(m_lyricsSize);
    lyricsRow->addWidget(m_lyricsBold);
    lyricsRow->addStretch();
    lookForm->addRow(slidesTr("Lyrics font size:"), lyricsRow);

    m_justifyLyrics = new QCheckBox(slidesTr("Even out space between lyric words"), this);
    m_justifyLyrics->setToolTip(slidesTr("Shift lyric words for readability instead of centering each syllable "
                                         "under its note (see Format > Style > Lyrics)"));
    m_justifyLyrics->setChecked(last.justifyLyrics);
    lookForm->addRow(m_justifyLyrics);
    mainLayout->addWidget(lookBox);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    buttons->button(QDialogButtonBox::Ok)->setText(slidesTr("Create…"));
    connect(buttons, &QDialogButtonBox::accepted, this, &SlidesDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &SlidesDialog::reject);
    mainLayout->addWidget(buttons);

    if (!score) {
        buttons->button(QDialogButtonBox::Ok)->setEnabled(false);
    }
}

void SlidesDialog::updateSizeControls()
{
    const int choice = m_size->currentData().toInt();
    double staffSpace = s_slidesLastUsed.customStaffSpace;
    if (choice == SlidesSize16x9) {
        m_width->setValue(7.11);
        m_height->setValue(4.0);
        staffSpace = 0.064;
    } else if (choice == SlidesSize4x3) {
        m_width->setValue(16.0 / 3.0);   // true 4:3 at the same 4 in height (and scale) as 16:9
        m_height->setValue(4.0);
        staffSpace = 0.060;
    } else {
        m_width->setValue(s_slidesLastUsed.customWidth);
        m_height->setValue(s_slidesLastUsed.customHeight);
    }
    if (m_spatium) {   // created after the size controls
        m_spatium->setValue(staffSpace);
    }
    m_width->setEnabled(choice == SlidesSizeCustom);
    m_height->setEnabled(choice == SlidesSizeCustom);
}

QString SlidesDialog::suggestedPath() const
{
    const int choice = m_size->currentData().toInt();
    const QString suffix = choice == SlidesSize16x9 ? QStringLiteral("16x9")
                           : choice == SlidesSize4x3 ? QStringLiteral("4x3")
                           : QStringLiteral("slides");

    QString dir = QDir::homePath();
    QString name = QStringLiteral("Score");
    if (project::INotationProjectPtr project = context()->currentProject()) {
        const QFileInfo fi(project->path().toQString());
        if (!project->path().empty()) {
            dir = fi.absolutePath();
            name = fi.completeBaseName();
        } else {
            name = project->displayName();
        }
    }
    return QDir(dir).filePath(name + QStringLiteral(" ") + suffix + QStringLiteral(".mscz"));
}

void SlidesDialog::accept()
{
    INotationPtr notation = context()->currentNotation();
    if (!notation) {
        QDialog::reject();
        return;
    }
    MasterScore* original = notation->elements()->msScore()->masterScore();

    hymnal::SlidesOptions o;
    o.verseCount = m_verses->value();
    o.linesPerVerse = m_linesPerVerse->value();
    o.pageWidth = m_width->value();
    o.pageHeight = m_height->value();
    if (m_size->currentData().toInt() == SlidesSize16x9) {
        o.marginLeftRight = 0.45;
        o.marginTop = 0.3;
        o.marginBottom = 0.15;
    } else {
        o.marginLeftRight = 0.25;
        o.marginTop = 0.25;
        o.marginBottom = 0.25;
    }
    o.removeBreaks = m_removeBreaks->isChecked();
    o.expandRepeats = m_expandRepeats->isEnabled() && m_expandRepeats->isChecked();
    o.removeFrames = m_removeFrames->isChecked();
    o.newSlidePerVerse = m_newSlidePerVerse->isChecked();
    o.chorusOnNewSlide = m_chorusOnNewSlide->isEnabled() && m_chorusOnNewSlide->isChecked();
    o.measuresPerSystem = m_measuresPerSystem->value();
    o.slideSpacing = m_slideSpacing->isChecked();
    o.spatiumMM = m_spatium->value() * 25.4;   // inches to mm
    o.hidePageNumbersHeadersFooters = m_hidePageNumbers->isChecked();
    o.lyricsFontSize = m_lyricsSize->value();
    o.lyricsBold = m_lyricsBold->isChecked();
    o.justifyLyrics = m_justifyLyrics->isChecked();
    o.onlyManualSystemBreaks = m_onlyManualSystemBreaks->isChecked();

    // remember for next time (keep the user's choices for options that were disabled here)
    s_slidesLastUsed.size = m_size->currentIndex();
    if (s_slidesLastUsed.size == SlidesSizeCustom) {
        s_slidesLastUsed.customWidth = o.pageWidth;
        s_slidesLastUsed.customHeight = o.pageHeight;
        s_slidesLastUsed.customStaffSpace = m_spatium->value();
    }
    const bool lastExpand = s_slidesLastUsed.options.expandRepeats;
    const bool lastChorus = s_slidesLastUsed.options.chorusOnNewSlide;
    s_slidesLastUsed.options = o;
    if (!m_expandRepeats->isEnabled()) {
        s_slidesLastUsed.options.expandRepeats = lastExpand;
    }
    if (!m_chorusOnNewSlide->isEnabled()) {
        s_slidesLastUsed.options.chorusOnNewSlide = lastChorus;
    }

    QString path = QFileDialog::getSaveFileName(this, slidesTr("Save slides score as"), suggestedPath(),
                                                slidesTr("MuseScore file") + QStringLiteral(" (*.mscz)"));
    if (path.isEmpty()) {
        return;   // stay in the dialog
    }
    if (!path.endsWith(QStringLiteral(".mscz"), Qt::CaseInsensitive)) {
        path += QStringLiteral(".mscz");
    }

    MasterScore* slides = hymnal::convertToSlides(original, o);
    if (!slides) {
        QMessageBox::warning(this, windowTitle(), slidesTr("The slides score could not be created."));
        return;
    }

    const bool ok = hymnal::saveAsMscz(slides, muse::io::path_t(path));
    delete slides;

    if (!ok) {
        QMessageBox::warning(this, windowTitle(), slidesTr("Could not save “%1”.").arg(QDir::toNativeSeparators(path)));
        return;
    }

    QDialog::accept();

    dispatcher()->dispatch("file-open", muse::actions::ActionData::make_arg1<QUrl>(QUrl::fromLocalFile(path)));
}

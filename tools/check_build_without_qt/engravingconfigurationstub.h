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

#include "engraving/iengravingconfiguration.h"

//! Fixed engraving configuration for builds without Qt: the real
//! EngravingConfiguration uses QSettings, QColor and QPageSize.
//! Values are the app's defaults (see internal/engravingconfiguration.cpp).
class EngravingConfigurationStub : public mu::engraving::IEngravingConfiguration
{
public:
    using Color = mu::engraving::Color;
    using SizeF = mu::engraving::SizeF;
    using String = mu::engraving::String;
    using voice_idx_t = mu::engraving::voice_idx_t;

    muse::io::path_t appDataPath() const override { return muse::io::path_t(); }

    muse::io::path_t defaultStyleFilePath() const override { return muse::io::path_t(); }
    void setDefaultStyleFilePath(const muse::io::path_t&) override {}
    muse::async::Channel<muse::io::path_t> defaultStyleFilePathChanged() const override { return {}; }

    muse::io::path_t partStyleFilePath() const override { return muse::io::path_t(); }
    void setPartStyleFilePath(const muse::io::path_t&) override {}
    muse::async::Channel<muse::io::path_t> partStyleFilePathChanged() const override { return {}; }

    SizeF defaultPageSize() const override { return SizeF(210.0 / 25.4, 297.0 / 25.4); } // A4, inches

    bool canLayoutIcons() const override { return true; }
    String iconsFontFamily() const override { return u"MusescoreIcon"; }

    Color defaultColor() const override { return Color::BLACK; }
    Color scoreInversionColor() const override { return Color(220, 220, 220); }
    Color lassoColor() const override { return Color("#00323200"); }
    Color warningColor() const override { return Color("#808000"); }
    Color warningSelectedColor() const override { return Color("#565600"); }
    Color criticalColor() const override { return Color::RED; }
    Color criticalBackgroundColor() const override { return Color(255, 230, 230); }
    Color criticalSelectedColor() const override { return Color(153, 0, 0); }
    Color thumbnailBackgroundColor() const override { return Color::WHITE; }
    Color noteBackgroundColor() const override { return Color::WHITE; }
    Color fontPrimaryColor() const override { return Color::BLACK; }
    // MuseScore's default voice colours (EngravingConfiguration::init), the last for "all voices"
    static Color voiceColour(voice_idx_t voice)
    {
        static const char* COLOURS[] = { "#0065BF", "#007F00", "#C53F00", "#C31989", "#6038FC" };
        return Color(COLOURS[voice < 5 ? voice : 0]);
    }

    Color voiceColor(voice_idx_t voice) const override { return voiceColour(voice); }

    double guiScaling() const override { return 1.0; }

    Color selectionColor(voice_idx_t voice, bool itemVisible, bool) const override
    {
        Color colour = voiceColour(voice);
        if (!itemVisible) {
            colour.applyTint(.6f); // as EngravingConfiguration::selectionColor
        }
        return colour;
    }
    void setSelectionColor(voice_idx_t, Color) override {}
    muse::async::Channel<voice_idx_t, Color> selectionColorChanged() const override { return {}; }

    bool dynamicsApplyToAllVoices() const override { return true; }
    void setDynamicsApplyToAllVoices(bool) override {}
    muse::async::Channel<bool> dynamicsApplyToAllVoicesChanged() const override { return {}; }

    bool autoUpdateFretboardDiagrams() const override { return false; }
    void setAutoUpdateFretboardDiagrams(bool) override {}
    muse::async::Channel<bool> autoUpdateFretboardDiagramsChanged() const override { return {}; }

    Color formattingColor() const override { return Color("#C31989"); }
    muse::async::Channel<Color> formattingColorChanged() const override { return {}; }
    Color invisibleColor() const override { return Color("#808080"); }
    muse::async::Channel<Color> invisibleColorChanged() const override { return {}; }
    Color unlinkedColor() const override { return Color("#ff8c00"); }
    muse::async::Channel<Color> unlinkedColorChanged() const override { return {}; }
    Color frameColor() const override { return Color("#A0A0A4"); }
    muse::async::Channel<Color> frameColorChanged() const override { return {}; }
    Color scoreGreyColor() const override { return Color("#A0A0A4"); }
    Color highlightSelectionColor(voice_idx_t) const override { return Color("#0065BF"); }

    const DebuggingOptions& debuggingOptions() const override { return m_debuggingOptions; }
    void setDebuggingOptions(const DebuggingOptions& options) override { m_debuggingOptions = options; }
    muse::async::Notification debuggingOptionsChanged() const override { return {}; }

    bool isAccessibleEnabled() const override { return false; }

    bool doNotSaveEIDsForBackCompat() const override { return false; }
    void setDoNotSaveEIDsForBackCompat(bool) override {}

    bool allowReadingImagesFromOutsideMscz() const override { return false; }

    bool guitarProImportExperimental() const override { return false; }
    bool negativeFretsAllowed() const override { return false; }
    void setGuitarProMultivoiceEnabled(bool) override {}
    bool guitarProMultivoiceEnabled() const override { return false; }
    bool minDistanceForPartialSkylineCalculated() const override { return false; }
    bool specificSlursLayoutWorkaround() const override { return false; }

    bool preferSameStringForTranspose() const override { return false; }
    void setPreferSameStringForTranspose(bool) override {}

    int maxScaledImageDim() const override { return m_maxScaledImageDim; }
    void setMaxScaledImageDim(int maxDim) override { m_maxScaledImageDim = maxDim; }

private:
    DebuggingOptions m_debuggingOptions;
    int m_maxScaledImageDim = 2000;
};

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

//! Formatting texts for noqt::Document, as a word processor's toolbar does: the selected
//! part of the edited text (or what is typed next, as NotationInteraction::toggleFontStyle),
//! or all of the selected texts

#include "documentimpl.h"

#include <cmath>
#include <functional>

#include "engraving/dom/textbase.h"
#include "engraving/editing/undo.h"
#include "engraving/types/typesconv.h"
#include "global/types/translatablestring.h"

using namespace muse;
using namespace muse::draw;
using namespace mu::engraving;
using Toggle = noqt::Document::TextToggle;

namespace {
const std::vector<TextStyleType>& styleTypes()
{
    static const std::vector<TextStyleType> types = {
        TextStyleType::TITLE, TextStyleType::SUBTITLE, TextStyleType::COMPOSER, TextStyleType::LYRICIST, TextStyleType::TRANSLATOR,
        TextStyleType::FRAME, TextStyleType::LYRICS_ODD, TextStyleType::LYRICS_EVEN, TextStyleType::STAFF, TextStyleType::SYSTEM,
        TextStyleType::TEMPO, TextStyleType::EXPRESSION, TextStyleType::DYNAMICS, TextStyleType::REHEARSAL_MARK,
        TextStyleType::REPEAT_LEFT, TextStyleType::REPEAT_RIGHT, TextStyleType::USER1, TextStyleType::USER2, TextStyleType::USER3,
    };
    return types;
}

std::vector<TextBase*> textsToFormat(const MasterScore* score, TextBase* edited)
{
    std::vector<TextBase*> texts;
    if (edited) {
        texts.push_back(edited);
        return texts;
    }
    for (EngravingItem* e : score->selection().elements()) {
        if (e->isTextBase() && !e->isInstrumentName()) {
            texts.push_back(toTextBase(e));
        }
    }
    return texts;
}

int styleBit(Toggle t)
{
    const FontStyle s = t == Toggle::Bold ? FontStyle::Bold : t == Toggle::Italic ? FontStyle::Italic
                        : t == Toggle::Underline ? FontStyle::Underline : FontStyle::Strike;
    return static_cast<int>(s);
}
}

std::vector<std::string> noqt::textStyles()
{
    std::vector<std::string> names;
    for (TextStyleType t : styleTypes()) {
        names.push_back(TConv::userName(t).str.toStdString());
    }
    return names;
}

noqt::TextFormat noqt::Document::textFormat() const
{
    TextFormat f;
    const std::vector<TextBase*> texts = textsToFormat(m->score, m->editedText());
    int style = 0, script = 0;
    for (const TextBase* t : texts) {
        const std::string font = t->getProperty(Pid::FONT_FACE).value<String>().toStdString();
        const double size = t->getProperty(Pid::FONT_SIZE).toReal();
        const int fontStyle = t->getProperty(Pid::FONT_STYLE).toInt();
        const int valign = t->getProperty(Pid::TEXT_SCRIPT_ALIGN).toInt();
        const AlignH h = t->getProperty(Pid::ALIGN).value<Align>().horizontal;
        const int align = h == AlignH::HCENTER ? 1 : h == AlignH::RIGHT ? 2 : h == AlignH::LEFT ? 0 : -1;
        const bool frame = t->frameType() != FrameType::NO_FRAME;
        int textStyle = -1;
        for (size_t i = 0; i < styleTypes().size(); ++i) {
            if (styleTypes()[i] == t->textStyleType()) {
                textStyle = static_cast<int>(i);
            }
        }
        if (!f.available) {
            f.available = true;
            f.font = font == TextBase::UNDEFINED_FONT_FAMILY.toStdString() ? std::string() : font;
            f.size = size > 0.0 ? size : 0.0; // (undefined: the selected part has several)
            style = fontStyle == static_cast<int>(FontStyle::Undefined) ? 0 : fontStyle;
            script = valign;
            f.align = align;
            f.frame = frame;
            f.style = textStyle;
            f.color = t->getProperty(Pid::COLOR).value<Color>().toString();
            continue;
        }
        if (font != f.font) {
            f.font.clear();
        }
        if (std::abs(size - f.size) > 1e-6) {
            f.size = 0.0;
        }
        style &= fontStyle == static_cast<int>(FontStyle::Undefined) ? 0 : fontStyle;
        script = script == valign ? script : 0;
        f.align = f.align == align ? align : -1;
        f.frame = f.frame && frame;
        f.style = f.style == textStyle ? textStyle : -1;
    }
    f.bold = style & static_cast<int>(FontStyle::Bold);
    f.italic = style & static_cast<int>(FontStyle::Italic);
    f.underline = style & static_cast<int>(FontStyle::Underline);
    f.strike = style & static_cast<int>(FontStyle::Strike);
    f.subscript = script == static_cast<int>(VerticalAlignment::AlignSubScript);
    f.superscript = script == static_cast<int>(VerticalAlignment::AlignSuperScript);
    return f;
}

bool noqt::Document::Impl::formatTexts(const std::function<void(TextBase*)>& change)
{
    const std::vector<TextBase*> texts = textsToFormat(score, editedText());
    if (texts.empty()) {
        return false;
    }
    score->startCmd(TranslatableString("undoableAction", "Format text"));
    for (TextBase* t : texts) {
        change(t);
    }
    score->endCmd();
    repaint();
    return true;
}

static void change(TextBase* text, Pid id, const PropertyValue& value)
{
    PropertyFlags flags = text->propertyFlags(id);
    if (flags == PropertyFlags::STYLED) {
        flags = PropertyFlags::UNSTYLED;
    }
    text->undoChangeProperty(id, value, flags);
}

bool noqt::Document::toggleTextFormat(TextToggle what)
{
    const TextFormat f = textFormat();
    switch (what) {
    case TextToggle::Subscript:
    case TextToggle::Superscript: {
        const bool on = what == TextToggle::Subscript ? f.subscript : f.superscript;
        const VerticalAlignment v = on ? VerticalAlignment::AlignNormal : what == TextToggle::Subscript
                                    ? VerticalAlignment::AlignSubScript : VerticalAlignment::AlignSuperScript;
        return m->formatTexts([v](TextBase* t) {
            t->undoChangeProperty(Pid::TEXT_SCRIPT_ALIGN, PropertyValue(static_cast<int>(v)), PropertyFlags::UNSTYLED);
        });
    }
    case TextToggle::Frame: {
        const int type = static_cast<int>(f.frame ? FrameType::NO_FRAME : FrameType::SQUARE);
        return m->formatTexts([type](TextBase* t) { change(t, Pid::FRAME_TYPE, PropertyValue(type)); });
    }
    default: {
        const int bit = styleBit(what);
        const bool on = what == TextToggle::Bold ? f.bold : what == TextToggle::Italic ? f.italic
                        : what == TextToggle::Underline ? f.underline : f.strike;
        return m->formatTexts([bit, on](TextBase* t) {
            int style = t->getProperty(Pid::FONT_STYLE).toInt();
            if (style == static_cast<int>(FontStyle::Undefined)) {
                style = 0;
            }
            change(t, Pid::FONT_STYLE, PropertyValue(on ? style & ~bit : style | bit));
        });
    }
    }
}

bool noqt::Document::setTextFont(const std::string& family)
{
    const String name = String::fromStdString(family);
    return !family.empty() && m->formatTexts([&name](TextBase* t) { change(t, Pid::FONT_FACE, PropertyValue(name)); });
}

bool noqt::Document::setTextSize(double points)
{
    if (!(points >= 1.0 && points <= 400.0)) {
        return false;
    }
    return m->formatTexts([points](TextBase* t) { change(t, Pid::FONT_SIZE, PropertyValue(points)); });
}

bool noqt::Document::setTextAlign(int align)
{
    const AlignH h = align == 1 ? AlignH::HCENTER : align == 2 ? AlignH::RIGHT : AlignH::LEFT;
    return m->formatTexts([h](TextBase* t) {
        Align a = t->getProperty(Pid::ALIGN).value<Align>();
        a.horizontal = h;
        change(t, Pid::ALIGN, PropertyValue::fromValue(a));
    });
}

bool noqt::Document::setTextColor(const std::string& color)
{
    const Color c = Color::fromString(color);
    return c.isValid() && m->formatTexts([c](TextBase* t) { change(t, Pid::COLOR, PropertyValue::fromValue(c)); });
}

bool noqt::Document::setTextStyle(int style)
{
    if (style < 0 || style >= static_cast<int>(styleTypes().size())) {
        return false;
    }
    m->endEditText();
    const TextStyleType type = styleTypes()[static_cast<size_t>(style)];
    return m->formatTexts([type](TextBase* t) { change(t, Pid::TEXT_STYLE, PropertyValue::fromValue(type)); });
}

bool noqt::Document::clearTextFormat()
{
    m->endEditText();
    return m->formatTexts([](TextBase* t) {
        for (Pid id : { Pid::FONT_FACE, Pid::FONT_SIZE, Pid::FONT_STYLE, Pid::TEXT_SCRIPT_ALIGN, Pid::ALIGN, Pid::FRAME_TYPE, Pid::COLOR }) {
            t->undoResetProperty(id);
        }
    });
}

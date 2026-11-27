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

#include "global/iapplication.h"

#ifndef NOQT_APP_VERSION
#define NOQT_APP_VERSION "0.0.0"
#endif
#ifndef NOQT_APP_REVISION
#define NOQT_APP_REVISION ""
#endif

//! Application information for builds without Qt (the real IApplication is
//! the Qt app). The score writer records version and revision in saved files.
//! Version comes from version.cmake, revision from git, set at configure time.
class ApplicationStub : public muse::IApplication
{
public:
    muse::String name() const override { return u"MuseScore"; }
    muse::String title() const override { return u"MuseScore Studio"; }

    bool unstable() const override { return true; }
    muse::Version version() const override { return muse::Version(std::string(NOQT_APP_VERSION)); }
    muse::Version fullVersion() const override { return version(); }
    muse::String build() const override { return muse::String(); }
    muse::String revision() const override { return muse::String::fromAscii(NOQT_APP_REVISION); }

    RunMode runMode() const override { return RunMode::ConsoleApp; }
    bool noGui() const override { return true; }

    void setup() override {}
    void finish() override {}
    void restart() override {}

    muse::modularity::ContextPtr setupNewContext() override { return nullptr; }
    int contextCount() const override { return 0; }
    std::vector<muse::modularity::ContextPtr> contexts() const override { return {}; }

    const muse::modularity::ContextPtr iocContext() const override { return nullptr; }
    muse::modularity::ModulesIoC* ioc() const override { return muse::modularity::globalIoc(); }

    void processEvents() override {}
};

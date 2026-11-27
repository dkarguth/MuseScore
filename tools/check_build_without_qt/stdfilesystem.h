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

#include <filesystem>
#include <map>
#include <string>
#include <vector>

#include "global/io/ifilesystem.h"

//! IFileSystem on std::filesystem, for builds without Qt (the framework's
//! own FileSystem uses QFile/QDir).
//! Paths starting with ":/" (Qt resources in the normal app) are looked up
//! in an alias table read from the source tree's .qrc files.
class StdFileSystem : public muse::io::IFileSystem
{
public:
    //! Reads every <file alias="...">src</file> entry of a .qrc file (UTF-8 path)
    bool addQrc(const std::string& qrcPath);

    muse::Ret exists(const muse::io::path_t& path) const override;
    muse::Ret remove(const muse::io::path_t& path, bool onlyIfEmpty = false) override;
    muse::Ret clear(const muse::io::path_t& path) override;
    muse::Ret copy(const muse::io::path_t& src, const muse::io::path_t& dst, bool replace = false) override;
    muse::Ret move(const muse::io::path_t& src, const muse::io::path_t& dst, bool replace = false) override;
    muse::Ret makePath(const muse::io::path_t& path) const override;
    muse::Ret makeLink(const muse::io::path_t& targetPath, const muse::io::path_t& linkPath) const override;
    muse::io::EntryType entryType(const muse::io::path_t& path) const override;
    muse::RetVal<uint64_t> fileSize(const muse::io::path_t& path) const override;
    muse::RetVal<muse::io::paths_t> scanFiles(const muse::io::path_t& rootDir, const std::vector<std::string>& filters,
                                              muse::io::ScanMode mode) const override;
    void setAttribute(const muse::io::path_t& path, Attribute attribute) const override;
    bool setPermissionsAllowedForAll(const muse::io::path_t& path) const override;
    muse::RetVal<muse::ByteArray> readFile(const muse::io::path_t& filePath) const override;
    muse::Ret readFile(const muse::io::path_t& filePath, muse::ByteArray& data) const override;
    muse::Ret writeFile(const muse::io::path_t& filePath, const muse::ByteArray& data) override;
    muse::RetVal<muse::io::StreamId> openStream(const muse::io::path_t& filePath, muse::io::OpenMode mode) override;
    muse::Ret writeToStream(muse::io::StreamId fileId, const muse::ByteArray& data, uint64_t offset) override;
    muse::Ret closeStream(muse::io::StreamId fileId) override;
    muse::io::path_t canonicalFilePath(const muse::io::path_t& filePath) const override;
    muse::io::path_t absolutePath(const muse::io::path_t& filePath) const override;
    muse::io::path_t absoluteFilePath(const muse::io::path_t& filePath) const override;
    muse::DateTime birthTime(const muse::io::path_t& filePath) const override;
    muse::DateTime lastModified(const muse::io::path_t& filePath) const override;
    muse::Ret isWritable(const muse::io::path_t& filePath) const override;

    //! Real file path, UTF-8 (resolves ":/" resource aliases)
    std::string real(const muse::io::path_t& path) const;

    //! Real file path for std::filesystem / fstreams: always converted from UTF-8
    //! (a plain std::string path means the ANSI code page on Windows)
    std::filesystem::path native(const muse::io::path_t& path) const;

private:
    std::map<std::string, std::string> m_resources; // ":/alias" -> real path
};

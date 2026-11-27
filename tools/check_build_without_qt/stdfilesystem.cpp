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
#include "stdfilesystem.h"

#include <filesystem>
#include <fstream>
#include <regex>
#include <sstream>

using namespace muse;
using namespace muse::io;
namespace fs = std::filesystem;

static Ret fail(const std::string& what)
{
    return make_ret(Ret::Code::UnknownError, what);
}

bool StdFileSystem::addQrc(const std::string& qrcPath)
{
    std::ifstream in(fs::u8path(qrcPath));
    if (!in) {
        return false;
    }
    std::stringstream ss;
    ss << in.rdbuf();
    const std::string text = ss.str();

    const fs::path base = fs::u8path(qrcPath).parent_path();
    static const std::regex fileRe(R"re(<file(?:\s+alias="([^"]+)")?\s*>([^<]+)</file>)re");
    for (auto it = std::sregex_iterator(text.begin(), text.end(), fileRe); it != std::sregex_iterator(); ++it) {
        const std::string src = (*it)[2];
        const std::string alias = (*it)[1].matched ? std::string((*it)[1]) : src;
        m_resources[":/" + alias] = fs::weakly_canonical(base / fs::u8path(src)).u8string();
    }
    return true;
}

std::string StdFileSystem::real(const path_t& path) const
{
    const std::string p = path.toStdString();
    if (p.rfind(":/", 0) == 0) {
        auto it = m_resources.find(p);
        return it != m_resources.end() ? it->second : std::string();
    }
    return p;
}

fs::path StdFileSystem::native(const path_t& path) const
{
    return fs::u8path(real(path));
}

Ret StdFileSystem::exists(const path_t& path) const
{
    const std::string p = real(path);
    std::error_code ec;
    return !p.empty() && fs::exists(fs::u8path(p), ec) ? make_ok() : make_ret(Ret::Code::UnknownError);
}

Ret StdFileSystem::remove(const path_t& path, bool onlyIfEmpty)
{
    std::error_code ec;
    if (onlyIfEmpty) {
        fs::remove(native(path), ec);
    } else {
        fs::remove_all(native(path), ec);
    }
    return ec ? fail(ec.message()) : make_ok();
}

Ret StdFileSystem::clear(const path_t& path)
{
    std::error_code ec;
    for (const auto& e : fs::directory_iterator(native(path), ec)) {
        fs::remove_all(e.path(), ec);
    }
    return ec ? fail(ec.message()) : make_ok();
}

Ret StdFileSystem::copy(const path_t& src, const path_t& dst, bool replace)
{
    std::error_code ec;
    fs::copy(native(src), native(dst), replace ? fs::copy_options::overwrite_existing | fs::copy_options::recursive
             : fs::copy_options::recursive, ec);
    return ec ? fail(ec.message()) : make_ok();
}

Ret StdFileSystem::move(const path_t& src, const path_t& dst, bool replace)
{
    std::error_code ec;
    if (!replace && fs::exists(native(dst), ec)) {
        return fail("destination exists");
    }
    fs::rename(native(src), native(dst), ec);
    return ec ? fail(ec.message()) : make_ok();
}

Ret StdFileSystem::makePath(const path_t& path) const
{
    std::error_code ec;
    fs::create_directories(native(path), ec);
    return ec ? fail(ec.message()) : make_ok();
}

Ret StdFileSystem::makeLink(const path_t& targetPath, const path_t& linkPath) const
{
    std::error_code ec;
    fs::create_symlink(native(targetPath), native(linkPath), ec);
    return ec ? fail(ec.message()) : make_ok();
}

EntryType StdFileSystem::entryType(const path_t& path) const
{
    std::error_code ec;
    const fs::path p = native(path);
    if (fs::is_directory(p, ec)) {
        return EntryType::Dir;
    }
    if (fs::is_regular_file(p, ec)) {
        return EntryType::File;
    }
    return EntryType::Undefined;
}

RetVal<uint64_t> StdFileSystem::fileSize(const path_t& path) const
{
    std::error_code ec;
    uint64_t size = fs::file_size(native(path), ec);
    if (ec) {
        return RetVal<uint64_t>(fail(ec.message()));
    }
    return RetVal<uint64_t>::make_ok(size);
}

RetVal<paths_t> StdFileSystem::scanFiles(const path_t& rootDir, const std::vector<std::string>& filters, ScanMode mode) const
{
    auto matches = [&filters](const fs::path& p) {
        if (filters.empty()) {
            return true;
        }
        for (const std::string& f : filters) {
            // only "*.ext" filters are used by the engine
            if (f.size() > 1 && f[0] == '*' && p.extension().u8string() == f.substr(1)) {
                return true;
            }
        }
        return false;
    };

    paths_t result;
    std::error_code ec;
    auto visit = [&](const fs::directory_entry& e) {
        const bool isDir = e.is_directory(ec);
        const bool wantFiles = mode != ScanMode::FoldersInCurrentDir;
        const bool wantDirs = mode == ScanMode::FoldersInCurrentDir || mode == ScanMode::FilesAndFoldersInCurrentDir;
        if ((isDir && wantDirs) || (!isDir && wantFiles && matches(e.path()))) {
            result.push_back(path_t(e.path().u8string()));
        }
    };

    if (mode == ScanMode::FilesInCurrentDirAndSubdirs) {
        for (const auto& e : fs::recursive_directory_iterator(native(rootDir), ec)) {
            visit(e);
        }
    } else {
        for (const auto& e : fs::directory_iterator(native(rootDir), ec)) {
            visit(e);
        }
    }
    return RetVal<paths_t>::make_ok(result);
}

void StdFileSystem::setAttribute(const path_t&, Attribute) const
{
}

bool StdFileSystem::setPermissionsAllowedForAll(const path_t&) const
{
    return true;
}

RetVal<ByteArray> StdFileSystem::readFile(const path_t& filePath) const
{
    RetVal<ByteArray> rv;
    rv.ret = readFile(filePath, rv.val);
    return rv;
}

Ret StdFileSystem::readFile(const path_t& filePath, ByteArray& data) const
{
    std::ifstream in(native(filePath), std::ios::binary);
    if (!in) {
        return fail("can't open " + filePath.toStdString());
    }
    std::string bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    data = ByteArray(reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size());
    return make_ok();
}

Ret StdFileSystem::writeFile(const path_t& filePath, const ByteArray& data)
{
    std::ofstream out(native(filePath), std::ios::binary | std::ios::trunc);
    if (!out) {
        return fail("can't write " + filePath.toStdString());
    }
    out.write(reinterpret_cast<const char*>(data.constData()), static_cast<std::streamsize>(data.size()));
    return out ? make_ok() : fail("write failed");
}

RetVal<StreamId> StdFileSystem::openStream(const path_t&, OpenMode)
{
    return RetVal<StreamId>(fail("streams not supported"));
}

Ret StdFileSystem::writeToStream(StreamId, const ByteArray&, uint64_t)
{
    return fail("streams not supported");
}

Ret StdFileSystem::closeStream(StreamId)
{
    return fail("streams not supported");
}

path_t StdFileSystem::canonicalFilePath(const path_t& filePath) const
{
    std::error_code ec;
    return path_t(fs::weakly_canonical(native(filePath), ec).u8string());
}

path_t StdFileSystem::absolutePath(const path_t& filePath) const
{
    return path_t(fs::absolute(native(filePath)).parent_path().u8string());
}

path_t StdFileSystem::absoluteFilePath(const path_t& filePath) const
{
    return path_t(fs::absolute(native(filePath)).u8string());
}

DateTime StdFileSystem::birthTime(const path_t&) const
{
    return DateTime();
}

DateTime StdFileSystem::lastModified(const path_t&) const
{
    return DateTime();
}

Ret StdFileSystem::isWritable(const path_t& filePath) const
{
    return exists(filePath);
}

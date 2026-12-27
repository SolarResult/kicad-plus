/*
 * This program source code file is part of KiCad, a free EDA CAD application.
 *
 * Copyright The KiCad Developers, see AUTHORS.txt for contributors.
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <https://www.gnu.org/licenses/>.
 */

#ifndef PLUS_UPDATE_H
#define PLUS_UPDATE_H

#include <optional>
#include <string>

#include <wx/string.h>

#include <kicommon.h>

/**
 * The rules for updating KiCad Plus from its releases on GitHub, without any user interface.
 *
 * A release is called v<KiCad version>-plus<number>.  Only that last number counts: it goes up by
 * one with every release (see NEW_SETTINGS::CURRENT_RELEASE).
 */
namespace PLUS_UPDATE
{
enum class PACKAGE
{
    WINDOWS_INSTALLER,
    DEBIAN_PACKAGE,
    NONE            ///< This copy can't be updated by itself, e.g. one that runs from a build folder
};

struct KICOMMON_API RELEASE
{
    int         number = 0;
    wxString    tag;
    wxString    pageUrl;

    // Empty if the release has no usable file for this computer
    wxString    fileName;
    std::string fileUrl;
    std::string sha256;
    size_t      fileSize = 0;

    bool HasFile() const { return !fileUrl.empty(); }
};

/// Where the releases are.  Tests can point this to a server on the same computer.
KICOMMON_API std::string ApiUrl();

/// The number in a tag, or 0 if it isn't a tag of a release.
KICOMMON_API int ReleaseNumber( const std::string& aTag );

/**
 * Find the newest release that is newer than \a aCurrent in the answer of GitHub.
 *
 * A file is only offered with a valid checksum and if it comes from our own releases.
 *
 * @throw nlohmann::json::exception if the answer can't be read.
 */
KICOMMON_API std::optional<RELEASE> FindUpdate( const std::string& aJson, int aCurrent,
                                                PACKAGE aPackage );

/// @return true if the file exists and has this checksum (64 hexadecimal digits).
KICOMMON_API bool CheckFile( const wxString& aPath, const std::string& aSha256 );

/// How the running program was installed.
KICOMMON_API PACKAGE InstalledPackage( const wxString& aExecutable );
} // namespace PLUS_UPDATE

#endif // PLUS_UPDATE_H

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

#include <plus_update.h>

#include <algorithm>
#include <fstream>
#include <regex>
#include <vector>

#include <json_common.h>
#include <picosha2.h>

#include <wx/filename.h>
#include <wx/utils.h>


static const std::string RELEASES_API = "https://api.github.com/repos/SolarResult/kicad-plus/releases";
static const std::string DOWNLOADS = "https://github.com/SolarResult/kicad-plus/releases/download/";
static const std::string PAGES = "https://github.com/SolarResult/kicad-plus/releases/";


/// A server on this computer that replaces GitHub in a test, or empty.
static std::string testServer()
{
    wxString url;

    // Never another computer: whatever comes from there gets installed
    if( wxGetEnv( wxS( "KICAD_PLUS_UPDATE_SERVER" ), &url )
        && std::regex_match( url.ToStdString(), std::regex( "http://127\\.0\\.0\\.1:[0-9]+/" ) ) )
    {
        return url.ToStdString();
    }

    return std::string();
}


std::string PLUS_UPDATE::ApiUrl()
{
    const std::string server = testServer();

    // Not releases/latest: that one skips test versions
    return ( server.empty() ? RELEASES_API : server + "releases" ) + "?per_page=20";
}


int PLUS_UPDATE::ReleaseNumber( const std::string& aTag )
{
    static const std::regex pattern( "v[0-9]+\\.[0-9]+\\.[0-9]+(?:-rc[0-9]+)?-plus([0-9]{1,6})" );
    std::smatch             match;

    return std::regex_match( aTag, match, pattern ) ? std::stoi( match[1] ) : 0;
}


static void findFile( const nlohmann::json& aAssets, PLUS_UPDATE::PACKAGE aPackage,
                      PLUS_UPDATE::RELEASE& aRelease )
{
    if( aPackage == PLUS_UPDATE::PACKAGE::NONE )
        return;

    // The name ends up in a path and in a command: allow nothing unusual
    static const std::regex windowsName( "KiCad-Plus-[A-Za-z0-9._-]+-win64-setup\\.exe" );
    static const std::regex debianName( "kicad-plus_[A-Za-z0-9._-]+_amd64\\.deb" );
    static const std::regex digest( "sha256:([0-9a-f]{64})" );

    const std::regex& wanted = aPackage == PLUS_UPDATE::PACKAGE::WINDOWS_INSTALLER ? windowsName
                                                                                   : debianName;
    const std::string server = testServer();
    const std::string source = server.empty() ? DOWNLOADS : server;

    for( const nlohmann::json& asset : aAssets )
    {
        const std::string name = asset.value( "name", "" );
        const std::string url = asset.value( "browser_download_url", "" );
        std::smatch       match;

        // GitHub gives null for files from before it calculated checksums
        const std::string sum = asset.contains( "digest" ) && asset["digest"].is_string()
                                        ? asset["digest"].get<std::string>()
                                        : std::string();

        if( std::regex_match( name, wanted ) && url.rfind( source, 0 ) == 0
            && std::regex_match( sum, match, digest ) )
        {
            aRelease.fileName = wxString::FromUTF8( name );
            aRelease.fileUrl = url;
            aRelease.sha256 = match[1];
            aRelease.fileSize = asset.value( "size", size_t( 0 ) );
            return;
        }
    }
}


std::optional<PLUS_UPDATE::RELEASE> PLUS_UPDATE::FindUpdate( const std::string& aJson, int aCurrent,
                                                             PACKAGE aPackage )
{
    const nlohmann::json   releases = nlohmann::json::parse( aJson );
    std::optional<RELEASE> newest;

    if( !releases.is_array() )
        return newest;

    for( const nlohmann::json& entry : releases )
    {
        const std::string tag = entry.value( "tag_name", "" );
        const int         number = ReleaseNumber( tag );

        if( entry.value( "draft", false ) || number <= std::max( aCurrent, newest ? newest->number : 0 ) )
            continue;

        RELEASE release;
        release.number = number;
        release.tag = wxString::FromUTF8( tag );
        // Made here, so that no other address can be opened in the browser
        release.pageUrl = wxString::FromUTF8( PAGES + "tag/" + tag );

        if( entry.contains( "assets" ) && entry["assets"].is_array() )
            findFile( entry["assets"], aPackage, release );

        newest = release;
    }

    return newest;
}


bool PLUS_UPDATE::CheckFile( const wxString& aPath, const std::string& aSha256 )
{
    std::ifstream file( aPath.fn_str(), std::ios::binary );

    if( !file )
        return false;

    picosha2::hash256_one_by_one hasher;
    std::vector<char>            buffer( 1 << 20 );

    while( file )
    {
        file.read( buffer.data(), buffer.size() );
        hasher.process( buffer.begin(), buffer.begin() + file.gcount() );
    }

    if( file.bad() )
        return false;

    hasher.finish();
    return aSha256.size() == 64 && picosha2::get_hash_hex_string( hasher ) == aSha256;
}


PLUS_UPDATE::PACKAGE PLUS_UPDATE::InstalledPackage( const wxString& aExecutable )
{
#if defined( __WXMSW__ )
    wxFileName manifest( aExecutable );
    manifest.RemoveLastDir();
    manifest.SetFullName( wxS( "install-manifest.txt" ) );

    return manifest.FileExists() ? PACKAGE::WINDOWS_INSTALLER : PACKAGE::NONE;
#elif defined( __linux__ ) && defined( __x86_64__ )
    return aExecutable.StartsWith( wxS( "/opt/kicad-plus/bin/" ) )
                           && wxFileName::FileExists( wxS( "/var/lib/dpkg/info/kicad-plus.list" ) )
                           && wxFileName::IsFileExecutable( wxS( "/usr/bin/pkexec" ) )
                   ? PACKAGE::DEBIAN_PACKAGE
                   : PACKAGE::NONE;
#else
    return PACKAGE::NONE;
#endif
}

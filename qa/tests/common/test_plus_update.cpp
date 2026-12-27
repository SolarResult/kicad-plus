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

#include <qa_utils/wx_utils/unit_test_utils.h>

#include <fstream>

#include <json_common.h>
#include <plus_update.h>

#include <wx/filename.h>
#include <wx/utils.h>

using namespace PLUS_UPDATE;

static const std::string BASE = "https://github.com/SolarResult/kicad-plus/releases/download/";
static const std::string SUM( 64, 'a' );


static nlohmann::json asset( const std::string& aName, const std::string& aUrl, const nlohmann::json& aDigest )
{
    return { { "name", aName }, { "browser_download_url", aUrl }, { "digest", aDigest }, { "size", 145000000 } };
}


static nlohmann::json release( const std::string& aTag, bool aDraft = false )
{
    const std::string exe = "KiCad-Plus-11.0.0-rc1-50bcec19-win64-setup.exe";
    const std::string deb = "kicad-plus_11.0.0-rc1-plus5_amd64.deb";
    const std::string url = BASE + aTag + "/";

    return { { "tag_name", aTag },
             { "draft", aDraft },
             { "prerelease", true },
             { "html_url", "https://example.com/" },
             { "assets",
               nlohmann::json::array( { asset( exe + ".sha256", url + exe + ".sha256", "sha256:" + SUM ),
                                        asset( exe, url + exe, "sha256:" + SUM ),
                                        asset( deb, url + deb, "sha256:" + SUM ) } ) } };
}


static std::optional<RELEASE> find( const nlohmann::json& aReleases, int aCurrent = 4,
                                    PACKAGE aPackage = PACKAGE::WINDOWS_INSTALLER )
{
    return FindUpdate( aReleases.dump(), aCurrent, aPackage );
}


BOOST_AUTO_TEST_SUITE( PlusUpdate )

BOOST_AUTO_TEST_CASE( Numbers )
{
    BOOST_CHECK_EQUAL( ReleaseNumber( "v11.0.0-rc1-plus4" ), 4 );
    BOOST_CHECK_EQUAL( ReleaseNumber( "v11.0.2-plus12" ), 12 );
    BOOST_CHECK_EQUAL( ReleaseNumber( "11.0.0-rc1" ), 0 );
    BOOST_CHECK_EQUAL( ReleaseNumber( "v11.0.0-plus" ), 0 );
    BOOST_CHECK_EQUAL( ReleaseNumber( "v11.0.0-plus5/../x" ), 0 );
    BOOST_CHECK_EQUAL( ReleaseNumber( "v11.0.0-plus99999999999999" ), 0 );
}

BOOST_AUTO_TEST_CASE( NewestCounts )
{
    // By number, not by order or as text
    auto found = find( { release( "v11.0.0-plus9" ), release( "v11.0.0-plus10" ), release( "v11.0.0-rc1-plus5" ) } );

    BOOST_REQUIRE( found );
    BOOST_CHECK_EQUAL( found->number, 10 );
    BOOST_CHECK_EQUAL( found->tag, wxString( "v11.0.0-plus10" ) );
    BOOST_CHECK_EQUAL( found->pageUrl,
                       wxString( "https://github.com/SolarResult/kicad-plus/releases/tag/v11.0.0-plus10" ) );
}

BOOST_AUTO_TEST_CASE( NothingNew )
{
    BOOST_CHECK( !find( nlohmann::json::array() ) );
    BOOST_CHECK( !find( { release( "v11.0.0-rc1-plus4" ), release( "v11.0.0-rc1-plus3" ) } ) );
    BOOST_CHECK( !find( nlohmann::json::array( { release( "v11.0.0-rc1-plus5", true ) } ) ) );
    BOOST_CHECK( !find( { { "message", "Not Found" } } ) );
}

BOOST_AUTO_TEST_CASE( FileForThisComputer )
{
    const nlohmann::json releases = nlohmann::json::array( { release( "v11.0.0-rc1-plus5" ) } );

    auto windows = find( releases );
    auto debian = find( releases, 4, PACKAGE::DEBIAN_PACKAGE );
    auto other = find( releases, 4, PACKAGE::NONE );

    BOOST_REQUIRE( windows && debian && other );
    BOOST_CHECK( windows->fileName.EndsWith( wxS( "-win64-setup.exe" ) ) );
    BOOST_CHECK( debian->fileName.EndsWith( wxS( "_amd64.deb" ) ) );
    BOOST_CHECK_EQUAL( windows->sha256, SUM );
    BOOST_CHECK_EQUAL( windows->fileSize, 145000000u );
    BOOST_CHECK( !other->HasFile() );
}

BOOST_AUTO_TEST_CASE( UntrustedFilesAreNotOffered )
{
    const std::string name = "KiCad-Plus-11.0.0-win64-setup.exe";
    const std::string good = BASE + "v11.0.0-plus5/" + name;

    auto offered = [&]( const nlohmann::json& aAsset )
    {
        nlohmann::json entry = release( "v11.0.0-plus5" );
        entry["assets"] = nlohmann::json::array( { aAsset } );
        auto found = find( nlohmann::json::array( { entry } ) );
        BOOST_REQUIRE( found );
        return found->HasFile();
    };

    BOOST_CHECK( offered( asset( name, good, "sha256:" + SUM ) ) );
    BOOST_CHECK( !offered( asset( name, good, nullptr ) ) );
    BOOST_CHECK( !offered( asset( name, good, "sha256:123" ) ) );
    BOOST_CHECK( !offered( asset( name, "https://example.com/" + name, "sha256:" + SUM ) ) );
    BOOST_CHECK( !offered( asset( name, "http" + good.substr( 5 ), "sha256:" + SUM ) ) );
    BOOST_CHECK( !offered( asset( "KiCad-Plus-../../x-win64-setup.exe", good, "sha256:" + SUM ) ) );
    BOOST_CHECK( !offered( asset( "KiCad-Plus-1\" & calc-win64-setup.exe", good, "sha256:" + SUM ) ) );
}

BOOST_AUTO_TEST_CASE( BrokenAnswer )
{
    BOOST_CHECK_THROW( FindUpdate( "<html>", 4, PACKAGE::NONE ), nlohmann::json::exception );
}

BOOST_AUTO_TEST_CASE( TestServerOnlyOnThisComputer )
{
    const wxString name = wxS( "KICAD_PLUS_UPDATE_SERVER" );

    wxSetEnv( name, wxS( "http://127.0.0.1:8000/" ) );
    BOOST_CHECK_EQUAL( ApiUrl(), "http://127.0.0.1:8000/releases?per_page=20" );

    for( const char* url : { "http://example.com/", "http://127.0.0.1.example.com:80/", "http://127.0.0.1:80@example.com/" } )
    {
        wxSetEnv( name, wxString( url ) );
        BOOST_CHECK_EQUAL( ApiUrl().rfind( "https://api.github.com/", 0 ), 0 );
    }

    wxUnsetEnv( name );
}

BOOST_AUTO_TEST_CASE( Checksum )
{
    const wxString path = wxFileName::CreateTempFileName( wxS( "plus" ) );
    std::ofstream( path.fn_str(), std::ios::binary ) << "abc";

    const std::string sum = "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad";
    BOOST_CHECK( CheckFile( path, sum ) );
    BOOST_CHECK( !CheckFile( path, SUM ) );
    BOOST_CHECK( !CheckFile( path, "" ) );

    wxRemoveFile( path );
    BOOST_CHECK( !CheckFile( path, sum ) );
}

BOOST_AUTO_TEST_SUITE_END()

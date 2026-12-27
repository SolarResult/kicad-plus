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

#include <algorithm>

#include <json_common.h>
#include <settings/json_settings_internals.h>
#include <settings/parameters.h>
#include <toolbars_pcb_editor.h>
#include <tools/pcb_actions.h>


/// Settings that are loaded from a text instead of a file.
class TEST_TOOLBARS : public PCB_EDIT_TOOLBAR_SETTINGS
{
public:
    void LoadFrom( const std::string& aJson )
    {
        static_cast<nlohmann::json&>( *Internals() ) = nlohmann::json::parse( aJson );
        Load();
    }

    std::string Saved()
    {
        Store();
        return static_cast<nlohmann::json&>( *Internals() ).dump();
    }

    std::vector<std::string> Names( TOOLBAR_LOC aLoc )
    {
        std::vector<std::string> names;

        for( const TOOLBAR_ITEM& item : GetToolbarConfig( aLoc )->GetToolbarItems() )
            names.push_back( item.m_ActionName + item.m_ControlName );

        return names;
    }

    int Count( const std::string& aName )
    {
        const std::vector<std::string> names = Names( TOOLBAR_LOC::TOP_AUX );
        return std::count( names.begin(), names.end(), aName );
    }
};


static const std::string CORNERS = "control.PCBCornerShape";
static const std::string SHOVE = "pcbnew.InteractiveRouter.ShoveMode";


BOOST_AUTO_TEST_SUITE( PlusToolbars )


BOOST_AUTO_TEST_CASE( Default )
{
    TEST_TOOLBARS toolbars;
    toolbars.LoadFrom( R"( { "toolbars": [] } )" );

    BOOST_CHECK_EQUAL( toolbars.Count( CORNERS ), 1 );
    BOOST_CHECK_EQUAL( toolbars.Count( SHOVE ), 1 );
    BOOST_CHECK( !toolbars.GetStoredToolbarConfig( TOOLBAR_LOC::TOP_AUX ) );
}


BOOST_AUTO_TEST_CASE( CustomizedToolbarGetsThemOnce )
{
    TEST_TOOLBARS toolbars;
    toolbars.LoadFrom( R"( { "toolbars": [ { "name": "TOP_AUX", "contents": [
            { "type": "tool", "name": "common.Control.zoomRedraw" },
            { "type": "tool", "name": "pcbnew.InteractiveRouter.ShoveMode" } ] },
            { "name": "LEFT", "contents": [ { "type": "tool", "name": "common.Control.zoomRedraw" } ] } ] } )" );

    // What the user had stays in front, and isn't doubled
    BOOST_CHECK_EQUAL( toolbars.Names( TOOLBAR_LOC::TOP_AUX ).front(), "common.Control.zoomRedraw" );
    BOOST_CHECK_EQUAL( toolbars.Count( CORNERS ), 1 );
    BOOST_CHECK_EQUAL( toolbars.Count( SHOVE ), 1 );
    BOOST_CHECK_EQUAL( toolbars.Names( TOOLBAR_LOC::LEFT ).size(), 1 );

    // The user removes them again, and then they stay away
    TOOLBAR_CONFIGURATION config;
    config.AppendAction( "common.Control.zoomRedraw" );
    toolbars.SetStoredToolbarConfig( TOOLBAR_LOC::TOP_AUX, config );

    TEST_TOOLBARS next;
    next.LoadFrom( toolbars.Saved() );

    BOOST_CHECK_EQUAL( next.Names( TOOLBAR_LOC::TOP_AUX ).size(), 1 );
}


BOOST_AUTO_TEST_SUITE_END()

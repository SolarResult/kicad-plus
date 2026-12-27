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

#include <plus_crosshair.h>
#include <tools/pcb_actions.h>

using KIGFX::CROSS_HAIR_MODE;
using KIGFX::CROSSHAIR_STYLE;


struct PLUS_CROSSHAIR_FIXTURE
{
    PLUS_CROSSHAIR_FIXTURE() { UseTool( PCB_ACTIONS::drawVia ); }

    void UseTool( const TOOL_ACTION& aAction )
    {
        m_context.toolName = aAction.GetName();
        m_context.toolShowsCursor = true;
    }

    CROSSHAIR_STYLE Style() const { return PlusCrosshairStyle( m_settings, m_context ); }

    PLUS_SETTINGS          m_settings;
    PLUS_CROSSHAIR_CONTEXT m_context;
};


BOOST_FIXTURE_TEST_SUITE( PlusCrosshair, PLUS_CROSSHAIR_FIXTURE )


BOOST_AUTO_TEST_CASE( StockSettingsChangeNothing )
{
    using SHAPE = PLUS_SETTINGS::CURSOR_SHAPE;

    m_settings.m_CursorMotion = PLUS_SETTINGS::CURSOR_MOTION::SNAPPED;
    m_settings.m_CursorRipup = SHAPE::STANDARD;
    m_settings.m_CursorShow = SHAPE::STANDARD;

    for( const TOOL_ACTION* tool : { &PCB_ACTIONS::drawVia, &PCB_ACTIONS::ripupTool, &PCB_ACTIONS::showTool,
                                     &PCB_ACTIONS::changeTool, &PCB_ACTIONS::routeSingleTrack } )
    {
        UseTool( *tool );
        BOOST_CHECK( Style() == CROSSHAIR_STYLE() );
    }
}


BOOST_AUTO_TEST_CASE( FreeUnlessShiftOrMenu )
{
    BOOST_CHECK( Style().free );
    BOOST_CHECK( Style().system );
    BOOST_CHECK( Style().landingDot );

    m_context.shiftDown = true;
    BOOST_CHECK( Style() == CROSSHAIR_STYLE() );

    m_settings.m_CursorSnapModifier = PLUS_SETTINGS::SNAP_MODIFIER::NONE;
    BOOST_CHECK( Style().free );

    m_context.menuOpen = true;
    BOOST_CHECK( !Style().free );
}


BOOST_AUTO_TEST_CASE( LandingDotOnlyWhereTheClickSnaps )
{
    for( const TOOL_ACTION* tool : { &PCB_ACTIONS::ripupTool, &PCB_ACTIONS::showTool, &PCB_ACTIONS::changeTool,
                                     &ACTIONS::deleteTool } )
    {
        UseTool( *tool );
        BOOST_CHECK( Style().free );
        BOOST_CHECK( !Style().landingDot );
    }

    // Plain selection does not ask for a crosshair, a move started from it does
    UseTool( ACTIONS::selectionTool );
    BOOST_CHECK( Style().landingDot );

    m_context.toolShowsCursor = false;
    BOOST_CHECK( !Style().landingDot );

    UseTool( PCB_ACTIONS::routeSingleTrack );
    m_settings.m_LandingDot = false;
    BOOST_CHECK( !Style().landingDot );
}


BOOST_AUTO_TEST_CASE( ShapePerTool )
{
    using SHAPE = PLUS_SETTINGS::CURSOR_SHAPE;

    m_settings.m_CursorDefault = SHAPE::STANDARD;
    m_settings.m_CursorRoute = SHAPE::FULLSCREEN_CROSS;
    m_settings.m_CursorRipup = SHAPE::HIDDEN;
    m_settings.m_CursorChange = SHAPE::SMALL_CROSS;
    m_settings.m_CursorShow = SHAPE::FULLSCREEN_DIAGONAL;

    BOOST_CHECK( !Style().mode && !Style().hidden );

    UseTool( PCB_ACTIONS::routeDiffPair );
    BOOST_CHECK( Style().mode == CROSS_HAIR_MODE::FULLSCREEN_CROSS );

    UseTool( PCB_ACTIONS::ripupTool );
    BOOST_CHECK( Style().hidden );

    UseTool( PCB_ACTIONS::changeTool );
    BOOST_CHECK( Style().mode == CROSS_HAIR_MODE::SMALL_CROSS );

    UseTool( PCB_ACTIONS::showTool );
    BOOST_CHECK( Style().mode == CROSS_HAIR_MODE::FULLSCREEN_DIAGONAL );

    // Dragging a track runs the router below the selection tool
    UseTool( ACTIONS::selectionTool );
    m_context.dragsTracks = true;
    BOOST_CHECK( Style().mode == CROSS_HAIR_MODE::FULLSCREEN_CROSS );
}


BOOST_AUTO_TEST_SUITE_END()

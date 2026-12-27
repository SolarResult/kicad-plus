/*
 * This program source code file is part of KiCad, a free EDA CAD application.
 *
 * Copyright (C) 2015 CERN
 * Copyright The KiCad Developers, see AUTHORS.txt for contributors.
 *
 * @author Maciej Suminski <maciej.suminski@cern.ch>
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
 * along with this program; if not, you may find one here:
 * http://www.gnu.org/licenses/old-licenses/gpl-2.0.html
 * or you may search the http://www.gnu.org website for the version 2 license,
 * or you may write to the Free Software Foundation, Inc.,
 * 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301, USA
 */

#include <qa_utils/wx_utils/unit_test_utils.h>

#include <base_units.h>
#include <board.h>
#include <gal/gal_display_options.h>
#include <gal/graphics_abstraction_layer.h>
#include <origin_viewitem.h>
#include <pcb_painter.h>
#include <pcbnew_settings.h>
#include <tool/actions.h>
#include <tool/tool_manager.h>
#include <tool/tools_holder.h>
#include <tools/pcb_control.h>
#include <tools/pcb_grid_helper.h>
#include <view/view.h>


namespace
{

class GRID_LOCK_TOOLS_HOLDER : public TOOLS_HOLDER
{
public:
    wxWindow* GetToolCanvas() const override { return nullptr; }

    void HandleDisabledHotkey( const TOOL_ACTION& aAction ) override
    {
        m_disabledHotkeys.push_back( aAction.GetName() );
    }

    std::vector<std::string> m_disabledHotkeys;
};


/// What PCB_BASE_EDIT_FRAME::PutDataInPreviousState() does for a grid origin.
void undoRedo( EDA_ITEM& aOrigin, EDA_ITEM& aImage, bool aLocked )
{
    if( PCB_CONTROL::SkipGridOriginUndo( &aImage, aLocked ) )
        return;

    VECTOR2I origin = aImage.GetPosition();
    aImage.SetPosition( aOrigin.GetPosition() );
    aOrigin.SetPosition( origin );
}

} // namespace


BOOST_AUTO_TEST_SUITE( GridLock )


BOOST_AUTO_TEST_CASE( DefaultsToUnlockedAndPersists )
{
    PCBNEW_SETTINGS cfg;
    cfg.Load();

    BOOST_CHECK( !cfg.m_Window.grid.locked );

    cfg.m_Window.grid.locked = true;
    cfg.Store();
    BOOST_CHECK_EQUAL( cfg.Get<bool>( "window.grid.locked" ).value_or( false ), true );

    cfg.m_Window.grid.locked = false;
    cfg.Load();
    BOOST_CHECK( cfg.m_Window.grid.locked );
}


BOOST_AUTO_TEST_CASE( GridChangeBlocked )
{
    PCBNEW_SETTINGS cfg;
    cfg.Load();

    GRID_SETTINGS& grid = cfg.m_Window.grid;
    grid.last_size_idx = 3;

    BOOST_CHECK( grid.CanSwitchTo( 3 ) );
    BOOST_CHECK( grid.CanSwitchTo( 4 ) );

    grid.locked = true;
    BOOST_CHECK( grid.CanSwitchTo( 3 ) );   // needed when preferences are re-applied
    BOOST_CHECK( !grid.CanSwitchTo( 2 ) );
    BOOST_CHECK( !grid.CanSwitchTo( 4 ) );

    grid.locked = false;
    BOOST_CHECK( grid.CanSwitchTo( 4 ) );
}


BOOST_AUTO_TEST_CASE( OverridesIgnoredWhileLocked )
{
    PCBNEW_SETTINGS cfg;
    cfg.Load();

    GRID_SETTINGS& grid = cfg.m_Window.grid;

    // Item-specific grids which all differ from the current one
    grid.overrides_enabled = true;
    grid.override_connected = grid.override_wires = grid.override_vias = true;
    grid.override_text = grid.override_graphics = true;
    grid.override_connected_idx = 1;
    grid.override_wires_idx = 2;
    grid.override_vias_idx = 3;
    grid.override_text_idx = 4;
    grid.override_graphics_idx = 5;

    KIGFX::GAL_DISPLAY_OPTIONS options;
    KIGFX::GAL                 gal( options );
    KIGFX::PCB_PAINTER         painter( &gal, FRAME_PCB_EDITOR );
    KIGFX::VIEW                view;
    GRID_LOCK_TOOLS_HOLDER     holder;
    TOOL_MANAGER               mgr;

    view.SetGAL( &gal );
    view.SetPainter( &painter );
    mgr.SetEnvironment( nullptr, &view, nullptr, &cfg, &holder );

    const VECTOR2D current( 123456, 123456 );
    gal.SetGridSize( current );

    PCB_GRID_HELPER helper( &mgr, nullptr );

    const std::vector<std::pair<GRID_HELPER_GRIDS, int>> overrides = { { GRID_CONNECTABLE, 1 },
                                                                       { GRID_WIRES, 2 },
                                                                       { GRID_VIAS, 3 },
                                                                       { GRID_TEXT, 4 },
                                                                       { GRID_GRAPHICS, 5 } };

    auto checkOverridden =
            [&]()
            {
                for( const auto& [ type, idx ] : overrides )
                    BOOST_CHECK( helper.GetGridSize( type ) == grid.grids[idx].ToDouble( pcbIUScale ) );
            };

    checkOverridden();

    grid.locked = true;

    for( const auto& [ type, idx ] : overrides )
        BOOST_CHECK( helper.GetGridSize( type ) == current );

    BOOST_CHECK( grid.overrides_enabled );  // The user's choice is preserved...

    grid.locked = false;
    checkOverridden();                      // ...and works again after unlocking
}


BOOST_AUTO_TEST_CASE( UndoRedoWhileLockedLeavesOriginAlone )
{
    const VECTOR2I o0( 0, 0 );
    const VECTOR2I o1( 1000, 1000 );
    const VECTOR2I o2( 2000, 2000 );

    // The origin was changed from o0 to o1 to o2, so the undo images hold o0 and o1
    KIGFX::ORIGIN_VIEWITEM origin, image1, image2;

    auto reset =
            [&]()
            {
                origin.SetPosition( o2 );
                image1.SetPosition( o0 );
                image2.SetPosition( o1 );
            };

    auto checkHistory =
            [&]()
            {
                undoRedo( origin, image2, false );
                BOOST_CHECK_EQUAL( origin.GetPosition(), o1 );
                undoRedo( origin, image1, false );
                BOOST_CHECK_EQUAL( origin.GetPosition(), o0 );
                undoRedo( origin, image1, false );
                BOOST_CHECK_EQUAL( origin.GetPosition(), o1 );
                undoRedo( origin, image2, false );
                BOOST_CHECK_EQUAL( origin.GetPosition(), o2 );
            };

    reset();
    checkHistory();

    // Undo and redo everything while locked
    for( KIGFX::ORIGIN_VIEWITEM* image : { &image2, &image1, &image1, &image2 } )
    {
        undoRedo( origin, *image, true );
        BOOST_CHECK_EQUAL( origin.GetPosition(), o2 );
    }

    checkHistory();

    // Undo while locked, redo after unlocking
    reset();
    undoRedo( origin, image2, true );
    undoRedo( origin, image2, false );
    BOOST_CHECK_EQUAL( origin.GetPosition(), o2 );
    checkHistory();

    // Undo one while locked, and the other one after unlocking
    reset();
    undoRedo( origin, image2, true );
    BOOST_CHECK_EQUAL( origin.GetPosition(), o2 );
    undoRedo( origin, image1, false );
    BOOST_CHECK_EQUAL( origin.GetPosition(), o0 );
    undoRedo( origin, image1, false );
    undoRedo( origin, image2, false );
    BOOST_CHECK_EQUAL( origin.GetPosition(), o2 );
    checkHistory();
}


BOOST_AUTO_TEST_SUITE_END()

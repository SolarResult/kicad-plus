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

#include <board.h>
#include <connectivity/connectivity_data.h>
#include <footprint.h>
#include <gal/gal_display_options.h>
#include <gal/graphics_abstraction_layer.h>
#include <kiface_base.h>
#include <netinfo.h>
#include <pad.h>
#include <pcb_painter.h>
#include <pcb_track.h>
#include <pcb_view.h>
#include <pcbnew_settings.h>
#include <ratsnest/ratsnest_data.h>
#include <ratsnest/ratsnest_view_item.h>
#include <tools/show_tool.h>


static int mm( double aValue )
{
    return pcbIUScale.mmToIU( aValue );
}


/**
 * Two rows of pads:
 *
 *  U1.1 (0,0)    -- SDA --  U2.1 (20,0)
 *  U1.2 (0,10)   -- SCL --  U2.2 (20,10)
 *  U1.3 (0,20)   == GND ==  U2.3 (20,20)     routed by a track with a via halfway
 *                           R1.1 (40,0)      /sub/RST, a net with a single pad
 */
struct SHOW_FIXTURE
{
    SHOW_FIXTURE()
    {
        m_sda = addNet( wxT( "/SDA" ) );
        m_scl = addNet( wxT( "/bus/SCL" ) );
        m_gnd = addNet( wxT( "GND" ) );
        m_rst = addNet( wxT( "/sub/~{RST}" ) );

        m_u1 = addFootprint( wxT( "U1" ) );
        m_u2 = addFootprint( wxT( "U2" ) );
        m_r1 = addFootprint( wxT( "R1" ) );

        // The bounding box of a footprint includes its anchor
        m_u2->SetPosition( { mm( 20 ), 0 } );
        m_r1->SetPosition( { mm( 40 ), 0 } );

        m_u1Sda = addPad( m_u1, { 0, 0 }, m_sda );
        addPad( m_u1, { 0, mm( 10 ) }, m_scl );
        addPad( m_u1, { 0, mm( 20 ) }, m_gnd );
        addPad( m_u2, { mm( 20 ), 0 }, m_sda );
        addPad( m_u2, { mm( 20 ), mm( 10 ) }, m_scl );
        addPad( m_u2, { mm( 20 ), mm( 20 ) }, m_gnd );
        addPad( m_r1, { mm( 40 ), 0 }, m_rst );

        addTrack( { 0, mm( 20 ) }, { mm( 10 ), mm( 20 ) } );
        addTrack( { mm( 10 ), mm( 20 ) }, { mm( 20 ), mm( 20 ) } );

        PCB_VIA* via = new PCB_VIA( &m_board );
        via->SetPosition( { mm( 10 ), mm( 20 ) } );
        via->SetWidth( PADSTACK::ALL_LAYERS, mm( 0.8 ) );
        via->SetDrill( mm( 0.4 ) );
        via->SetNetCode( m_gnd );
        m_board.Add( via );

        m_board.BuildConnectivity();
    }

    int addNet( const wxString& aName )
    {
        NETINFO_ITEM* net = new NETINFO_ITEM( &m_board, aName );
        m_board.Add( net );
        return net->GetNetCode();
    }

    FOOTPRINT* addFootprint( const wxString& aReference )
    {
        FOOTPRINT* footprint = new FOOTPRINT( &m_board );
        footprint->SetReference( aReference );
        m_board.Add( footprint );
        return footprint;
    }

    PAD* addPad( FOOTPRINT* aFootprint, const VECTOR2I& aPos, int aNet )
    {
        PAD* pad = new PAD( aFootprint );
        pad->SetAttribute( PAD_ATTRIB::SMD );
        pad->SetLayerSet( PAD::SMDMask() );
        pad->SetSize( PADSTACK::ALL_LAYERS, { mm( 1 ), mm( 1 ) } );
        pad->SetPosition( aPos );
        aFootprint->Add( pad );
        pad->SetNetCode( aNet );
        return pad;
    }

    void addTrack( const VECTOR2I& aStart, const VECTOR2I& aEnd )
    {
        PCB_TRACK* track = new PCB_TRACK( &m_board );
        track->SetStart( aStart );
        track->SetEnd( aEnd );
        track->SetWidth( mm( 0.25 ) );
        track->SetLayer( F_Cu );
        track->SetNetCode( m_gnd );
        m_board.Add( track );
    }

    int hit( const VECTOR2D& aPos, double aTolerance = mm( 0.5 ), bool aCurved = false )
    {
        auto result = SHOW_LOGIC::HitTestAirwires( *m_board.GetConnectivity(), m_filter, aPos,
                                                   aTolerance, aCurved );

        return result ? result->m_NetCode : 0;
    }

    std::set<int> findNets( const wxString& aText )
    {
        return SHOW_LOGIC::FindByName( m_board, aText ).m_Set.Nets();
    }

    std::set<KIID> findFootprints( const wxString& aText )
    {
        return SHOW_LOGIC::FindByName( m_board, aText ).m_Set.Footprints();
    }

    BOARD           m_board;
    RATSNEST_FILTER m_filter;

    int m_sda, m_scl, m_gnd, m_rst;

    FOOTPRINT* m_u1;
    FOOTPRINT* m_u2;
    FOOTPRINT* m_r1;
    PAD*       m_u1Sda;
};


BOOST_FIXTURE_TEST_SUITE( ShowTool, SHOW_FIXTURE )


BOOST_AUTO_TEST_CASE( AirwireHitTest )
{
    BOOST_CHECK_EQUAL( hit( VECTOR2D( mm( 10 ), 0 ) ), m_sda );
    BOOST_CHECK_EQUAL( hit( VECTOR2D( mm( 10 ), mm( 0.4 ) ) ), m_sda );
    BOOST_CHECK_EQUAL( hit( VECTOR2D( mm( 10 ), mm( 0.6 ) ) ), 0 );
    BOOST_CHECK_EQUAL( hit( VECTOR2D( mm( 10 ), mm( 9.8 ) ) ), m_scl );

    // Beyond the end of the line
    BOOST_CHECK_EQUAL( hit( VECTOR2D( mm( -2 ), 0 ) ), 0 );

    // The nearest of two candidates wins
    BOOST_CHECK_EQUAL( hit( VECTOR2D( mm( 10 ), mm( 4 ) ), mm( 8 ) ), m_sda );
    BOOST_CHECK_EQUAL( hit( VECTOR2D( mm( 10 ), mm( 6 ) ), mm( 8 ) ), m_scl );

    // A routed net has no airwire
    BOOST_CHECK_EQUAL( hit( VECTOR2D( mm( 5 ), mm( 20 ) ) ), 0 );
}


BOOST_AUTO_TEST_CASE( AirwireHitTestFollowsVisibility )
{
    const VECTOR2D onSda( mm( 10 ), 0 );

    m_filter.m_HiddenNets = { m_sda };
    BOOST_CHECK_EQUAL( hit( onSda ), 0 );

    // Shown nets are on display even when hidden, and can then be clicked
    m_filter.m_ShownNets = { m_sda };
    BOOST_CHECK_EQUAL( hit( onSda ), m_sda );

    // Switching the global ratsnest off clears the flag of each item
    for( FOOTPRINT* footprint : m_board.Footprints() )
    {
        for( PAD* pad : footprint->Pads() )
            pad->SetLocalRatsnestVisible( false );
    }

    m_filter = RATSNEST_FILTER();
    m_filter.m_ShowGlobal = false;
    BOOST_CHECK_EQUAL( hit( onSda ), 0 );

    m_filter.m_ShownNets = { m_sda };
    BOOST_CHECK_EQUAL( hit( onSda ), m_sda );
    BOOST_CHECK_EQUAL( hit( VECTOR2D( mm( 10 ), mm( 10 ) ) ), 0 );

    // The local ratsnest tool enables single pads
    m_filter.m_ShownNets.clear();
    m_u1Sda->SetLocalRatsnestVisible( true );
    BOOST_CHECK_EQUAL( hit( onSda ), m_sda );
    m_filter.m_ShowGlobal = true;
    BOOST_CHECK_EQUAL( hit( onSda ), 0 );
}


BOOST_AUTO_TEST_CASE( AirwireVisibleLayersMode )
{
    const VECTOR2D onSda( mm( 10 ), 0 );

    m_filter.m_OnlyVisibleLayers = true;
    m_filter.m_VisibleLayers = LSET( { B_Cu } );
    BOOST_CHECK_EQUAL( hit( onSda ), 0 );

    m_filter.m_VisibleLayers = LSET( { F_Cu } );
    BOOST_CHECK_EQUAL( hit( onSda ), m_sda );
}


BOOST_AUTO_TEST_CASE( CurvedAirwireHitTest )
{
    const VECTOR2D source( 0, 0 );
    const VECTOR2D target( mm( 20 ), 0 );
    const VECTOR2D control = RATSNEST_VIEW_ITEM::CurveControlPoint( source, target );

    // Halfway a cubic with both control points in one place
    const VECTOR2D middle = source * 0.125 + control * 0.75 + target * 0.125;

    BOOST_REQUIRE_GT( std::abs( middle.y ), mm( 1 ) );
    BOOST_CHECK_SMALL( RATSNEST_VIEW_ITEM::DistanceToLine( middle, { 0, 0 }, { mm( 20 ), 0 }, true ),
                       (double) mm( 0.01 ) );

    // On the chord there is nothing to see
    BOOST_CHECK_GT( RATSNEST_VIEW_ITEM::DistanceToLine( VECTOR2D( mm( 10 ), 0 ), { 0, 0 },
                                                        { mm( 20 ), 0 }, true ),
                    mm( 1 ) );
}


BOOST_AUTO_TEST_CASE( ZeroLengthAirwire )
{
    // Drawn as a cross with arms of 0.2 mm in x and y
    auto distance = []( double x, double y )
    {
        return RATSNEST_VIEW_ITEM::DistanceToLine( VECTOR2D( mm( x ), mm( y ) ), { 0, 0 }, { 0, 0 },
                                                   false );
    };

    BOOST_CHECK_SMALL( distance( 0, 0 ), 1.0 );
    BOOST_CHECK_SMALL( distance( 0.2, -0.2 ), 1.0 );
    BOOST_CHECK_CLOSE( distance( 1.2, 1.2 ), mm( 1 ) * M_SQRT2, 0.01 );
}


BOOST_AUTO_TEST_CASE( PickPriority )
{
    using SHOW_LOGIC::ResolvePick;

    const double           tight = 3.0;
    const SHOW_AIRWIRE_HIT onLine{ m_sda, 2.0 };
    const SHOW_AIRWIRE_HIT nearLine{ m_sda, 8.0 };

    BOOST_CHECK_EQUAL( ResolvePick( onLine, tight, m_gnd, m_u1, m_gnd ).m_NetCode, m_sda );
    BOOST_CHECK_EQUAL( ResolvePick( nearLine, tight, m_gnd, m_u1, m_gnd ).m_NetCode, m_gnd );
    BOOST_CHECK_EQUAL( ResolvePick( nearLine, tight, 0, m_u1, m_gnd ).m_NetCode, m_sda );

    SHOW_PICK pick = ResolvePick( std::nullopt, tight, 0, m_u1, m_gnd );
    BOOST_CHECK( pick.m_Footprint == m_u1 );
    BOOST_CHECK_EQUAL( pick.m_NetCode, 0 );

    BOOST_CHECK_EQUAL( ResolvePick( std::nullopt, tight, 0, nullptr, m_gnd ).m_NetCode, m_gnd );
    BOOST_CHECK( ResolvePick( std::nullopt, tight, 0, nullptr, 0 ).Empty() );

    // The margin of a track goes before a zone, but not before what is really under the cursor
    BOOST_CHECK_EQUAL( ResolvePick( std::nullopt, tight, 0, nullptr, m_gnd, m_scl ).m_NetCode, m_scl );
    BOOST_CHECK_EQUAL( ResolvePick( std::nullopt, tight, m_sda, nullptr, m_gnd, m_scl ).m_NetCode, m_sda );
    BOOST_CHECK( ResolvePick( std::nullopt, tight, 0, m_u1, m_gnd, m_scl ).m_Footprint == m_u1 );
}


BOOST_AUTO_TEST_CASE( NetsUnderCursor )
{
    using SHOW_LOGIC::FindNets;

    auto makeTrack =
            [&]( double aY, double aWidth, int aNet )
            {
                PCB_TRACK* track = new PCB_TRACK( &m_board );
                track->SetStart( { 0, mm( aY ) } );
                track->SetEnd( { mm( 10 ), mm( aY ) } );
                track->SetWidth( mm( aWidth ) );
                m_board.Add( track );
                track->SetNetCode( aNet );
                return track;
            };

    // Copper from 99 to 101 and from 101.6 to 102.4
    const PCB_TRACK* wide = makeTrack( 100, 2, m_sda );
    const PCB_TRACK* narrow = makeTrack( 102, 0.8, m_scl );
    const int        tolerance = mm( 0.1 );

    auto at =
            [&]( double aY, int aPercent )
            {
                return FindNets( { wide, narrow }, { mm( 5 ), mm( aY ) }, tolerance, aPercent );
            };

    BOOST_CHECK_EQUAL( at( 100.9, 150 ).m_Item, m_sda );
    BOOST_CHECK_EQUAL( at( 101.05, 150 ).m_Item, m_sda );

    // Only in the margin of the wide track
    BOOST_CHECK_EQUAL( at( 101.3, 150 ).m_Item, 0 );
    BOOST_CHECK_EQUAL( at( 101.3, 150 ).m_Margin, m_sda );
    BOOST_CHECK_EQUAL( at( 101.3, 100 ).m_Margin, 0 );

    // In both margins, so the nearest counts
    BOOST_CHECK_EQUAL( at( 101.45, 150 ).m_Margin, m_scl );

    // On the narrow track, and in the margin of the wide one that comes first
    BOOST_CHECK_EQUAL( at( 101.7, 200 ).m_Item, m_scl );
}


BOOST_AUTO_TEST_CASE( SetAddRemove )
{
    SHOW_SET set;

    set.PickNet( m_sda, false );
    set.PickNet( m_scl, true );
    BOOST_CHECK( set.Nets() == std::set<int>( { m_sda, m_scl } ) );

    set.PickNet( m_sda, true );
    BOOST_CHECK( set.Nets() == std::set<int>( { m_scl } ) );

    set.PickFootprint( m_u1->m_Uuid, true );
    BOOST_CHECK_EQUAL( set.Nets().size(), 1 );
    BOOST_CHECK_EQUAL( set.Footprints().size(), 1 );

    // A plain click replaces everything
    set.PickNet( m_gnd, false );
    BOOST_CHECK( set.Nets() == std::set<int>( { m_gnd } ) );
    BOOST_CHECK( set.Footprints().empty() );

    set.PickNet( m_gnd, true );
    BOOST_CHECK( set.Empty() );

    set.PickNet( 0, false );
    BOOST_CHECK( set.Empty() );
}


BOOST_AUTO_TEST_CASE( FootprintShowsAirwiresOfItsNets )
{
    SHOW_SET set;
    set.PickFootprint( m_u1->m_Uuid, false );

    BOOST_CHECK( set.Nets().empty() );
    BOOST_CHECK( set.AirwireNets( m_board ) == std::set<int>( { m_sda, m_scl, m_gnd } ) );

    // A component which is gone is not an error
    set.PickFootprint( KIID(), false );
    BOOST_CHECK( set.AirwireNets( m_board ).empty() );
}


BOOST_AUTO_TEST_CASE( SplitNames )
{
    using NAMES = std::vector<wxString>;

    BOOST_CHECK( SHOW_LOGIC::SplitNames( wxT( "  GND   U1\tR* " ) )
                 == NAMES( { wxT( "GND" ), wxT( "U1" ), wxT( "R*" ) } ) );
    BOOST_CHECK( SHOW_LOGIC::SplitNames( wxT( "\"MY NET\" U1" ) )
                 == NAMES( { wxT( "MY NET" ), wxT( "U1" ) } ) );
    BOOST_CHECK( SHOW_LOGIC::SplitNames( wxT( "   " ) ).empty() );
}


BOOST_AUTO_TEST_CASE( FindNets )
{
    BOOST_CHECK( findNets( wxT( "GND" ) ) == std::set<int>( { m_gnd } ) );
    BOOST_CHECK( findNets( wxT( "gnd" ) ) == std::set<int>( { m_gnd } ) );
    BOOST_CHECK( findNets( wxT( "/bus/SCL" ) ) == std::set<int>( { m_scl } ) );
    BOOST_CHECK( findNets( wxT( "SCL" ) ) == std::set<int>( { m_scl } ) );
    BOOST_CHECK( findNets( wxT( "RST" ) ) == std::set<int>( { m_rst } ) );
    BOOST_CHECK( findNets( wxT( "S*" ) ) == std::set<int>( { m_sda, m_scl } ) );
    BOOST_CHECK( findNets( wxT( "SD?" ) ) == std::set<int>( { m_sda } ) );
    BOOST_CHECK( findNets( wxT( "GND SDA" ) ) == std::set<int>( { m_sda, m_gnd } ) );

    // Without wildcards only whole names match
    BOOST_CHECK( findNets( wxT( "GN" ) ).empty() );
    BOOST_CHECK( findNets( wxT( "GND?" ) ).empty() );

    // Everything, but not the "no net" net
    BOOST_CHECK_EQUAL( findNets( wxT( "*" ) ).size(), 4 );
}


BOOST_AUTO_TEST_CASE( FullNetNameBeatsShortName )
{
    const int global = addNet( wxT( "SCL" ) );

    BOOST_CHECK( findNets( wxT( "SCL" ) ) == std::set<int>( { global } ) );
    BOOST_CHECK( findNets( wxT( "SC*" ) ) == std::set<int>( { global, m_scl } ) );
}


BOOST_AUTO_TEST_CASE( FindReferences )
{
    BOOST_CHECK( findFootprints( wxT( "u1" ) ) == std::set<KIID>( { m_u1->m_Uuid } ) );
    BOOST_CHECK( findFootprints( wxT( "U?" ) )
                 == std::set<KIID>( { m_u1->m_Uuid, m_u2->m_Uuid } ) );
    BOOST_CHECK( findFootprints( wxT( "U" ) ).empty() );

    SHOW_NAME_RESULT result = SHOW_LOGIC::FindByName( m_board, wxT( "R1 nope GND X*" ) );

    BOOST_CHECK( result.m_Set.Nets() == std::set<int>( { m_gnd } ) );
    BOOST_CHECK( result.m_Set.Footprints() == std::set<KIID>( { m_r1->m_Uuid } ) );
    BOOST_CHECK( result.m_NotFound
                 == std::vector<wxString>( { wxT( "nope" ), wxT( "X*" ) } ) );
}


BOOST_AUTO_TEST_CASE( NetStatistics )
{
    SHOW_STATS sda = SHOW_LOGIC::ComputeStats( m_board, { m_sda } );
    BOOST_CHECK_EQUAL( sda.m_UnroutedAirwires, 1 );
    BOOST_CHECK_EQUAL( sda.m_RoutedLength, 0.0 );
    BOOST_CHECK_EQUAL( sda.m_PadCount, 2 );

    SHOW_STATS gnd = SHOW_LOGIC::ComputeStats( m_board, { m_gnd } );
    BOOST_CHECK_EQUAL( gnd.m_UnroutedAirwires, 0 );
    BOOST_CHECK_CLOSE( gnd.m_RoutedLength, (double) mm( 20 ), 1e-6 );
    BOOST_CHECK_EQUAL( gnd.m_PadCount, 2 );

    SHOW_STATS all = SHOW_LOGIC::ComputeStats( m_board, { m_sda, m_scl, m_gnd, m_rst } );
    BOOST_CHECK_EQUAL( all.m_UnroutedAirwires, 2 );
    BOOST_CHECK_EQUAL( all.m_PadCount, 7 );
}


BOOST_AUTO_TEST_CASE( RevealOnlyWhatIsOffScreen )
{
    const BOX2I aroundU1( { mm( -5 ), mm( -5 ) }, { mm( 10 ), mm( 30 ) } );
    SHOW_SET    set;

    set.PickNet( m_sda, false );
    BOOST_CHECK( !SHOW_LOGIC::AreaToReveal( m_board, set, aroundU1 ) );

    // One of the two is visible, the other is not
    set.PickFootprint( m_r1->m_Uuid, true );
    std::optional<BOX2I> area = SHOW_LOGIC::AreaToReveal( m_board, set, aroundU1 );
    BOOST_REQUIRE( area );
    BOOST_CHECK( area->Contains( VECTOR2I( 0, 0 ) ) );
    BOOST_CHECK( area->Contains( VECTOR2I( mm( 40 ), 0 ) ) );
}


BOOST_AUTO_TEST_CASE( RestoreHighlight )
{
    KIGFX::PCB_RENDER_SETTINGS settings;
    std::set<int>              before = { m_gnd, m_rst };

    settings.GetHiddenNets() = { m_sda };
    settings.SetHighlight( before, true );
    m_board.SetHighLightNet( m_gnd );
    m_board.SetHighLightNet( m_rst, true );
    m_board.HighLightON();

    // Somebody else's brightened item must stay brightened
    m_u1Sda->SetBrightened();

    SHOW_HIGHLIGHT highlight;
    highlight.Capture( m_board, settings );

    SHOW_SET set;
    set.PickNet( m_sda, false );
    set.PickFootprint( m_u1->m_Uuid, true );
    highlight.Apply( m_board, settings, set );

    BOOST_CHECK( settings.IsHighlightEnabled() );
    BOOST_CHECK( settings.GetHighlightNetCodes() == std::set<int>( { m_sda } ) );
    BOOST_CHECK( settings.GetShownRatsnestNets() == std::set<int>( { m_sda, m_scl, m_gnd } ) );
    BOOST_CHECK( m_board.GetHighLightNetCodes() == std::set<int>( { m_sda } ) );
    BOOST_CHECK( m_u1->IsBrightened() );
    BOOST_CHECK( m_u1->Pads()[1]->IsBrightened() );
    BOOST_CHECK( !m_u2->IsBrightened() );

    // Clicking empty space
    set.Clear();
    highlight.Apply( m_board, settings, set );
    BOOST_CHECK( !settings.IsHighlightEnabled() );
    BOOST_CHECK( !m_board.IsHighLightNetON() );
    BOOST_CHECK( settings.GetShownRatsnestNets().empty() );
    BOOST_CHECK( !m_u1->IsBrightened() );

    set.PickFootprint( m_u2->m_Uuid, false );
    highlight.Apply( m_board, settings, set );
    BOOST_CHECK( settings.IsHighlightEnabled() );
    BOOST_CHECK( !m_board.IsHighLightNetON() );

    highlight.Restore( m_board, settings );
    BOOST_CHECK( settings.IsHighlightEnabled() );
    BOOST_CHECK( settings.GetHighlightNetCodes() == before );
    BOOST_CHECK( m_board.IsHighLightNetON() );
    BOOST_CHECK( m_board.GetHighLightNetCodes() == before );
    BOOST_CHECK( settings.GetShownRatsnestNets().empty() );
    BOOST_CHECK( settings.GetHiddenNets() == std::set<int>( { m_sda } ) );
    BOOST_CHECK( !m_u2->IsBrightened() );
    BOOST_CHECK( !m_u1->Pads()[1]->IsBrightened() );
    BOOST_CHECK( m_u1Sda->IsBrightened() );
}


BOOST_AUTO_TEST_CASE( RestoreNoHighlight )
{
    KIGFX::PCB_RENDER_SETTINGS settings;
    SHOW_HIGHLIGHT             highlight;
    SHOW_SET                   set;

    highlight.Capture( m_board, settings );
    set.PickNet( m_sda, false );
    highlight.Apply( m_board, settings, set );
    highlight.Restore( m_board, settings );

    BOOST_CHECK( !settings.IsHighlightEnabled() );
    BOOST_CHECK( settings.GetHighlightNetCodes().empty() );
    BOOST_CHECK( !m_board.IsHighLightNetON() );
    BOOST_CHECK( m_board.GetHighLightNetCodes().empty() );
}


namespace
{
struct DRAWN_LINE
{
    VECTOR2D       m_Start;
    KIGFX::COLOR4D m_Color;
    double         m_Width;
    double         m_Depth;
};


class LINE_RECORDER : public KIGFX::GAL
{
public:
    explicit LINE_RECORDER( KIGFX::GAL_DISPLAY_OPTIONS& aOptions ) :
            GAL( aOptions )
    {
        SetScreenSize( { 1000, 1000 } );
    }

    void SetLayerDepth( double aDepth ) override
    {
        GAL::SetLayerDepth( aDepth );
        m_depth = aDepth;
    }

    void DrawLine( const VECTOR2D& aStart, const VECTOR2D& aEnd ) override
    {
        m_Lines.push_back( { aStart, GetStrokeColor(), GetLineWidth(), m_depth } );
    }

    std::vector<DRAWN_LINE> m_Lines;

private:
    double m_depth = 0.0;
};


/// Installs settings for the ratsnest item to use, and puts back what was there.
struct SCOPED_SETTINGS
{
    SCOPED_SETTINGS() :
            m_saved( Kiface().KifaceSettings() )
    {
        m_settings.m_Display.m_ShowGlobalRatsnest = true;
        m_settings.m_Display.m_RatsnestMode = RATSNEST_MODE::ALL;
        m_settings.m_Display.m_DisplayRatsnestLinesCurved = false;
        m_settings.m_Display.m_RatsnestThickness = 0.5;
        Kiface().InitSettings( &m_settings );
    }

    ~SCOPED_SETTINGS() { Kiface().InitSettings( m_saved ); }

    PCBNEW_SETTINGS    m_settings;
    APP_SETTINGS_BASE* m_saved;
};
} // namespace


BOOST_AUTO_TEST_CASE( DrawShownAirwires )
{
    SCOPED_SETTINGS            cfg;
    KIGFX::GAL_DISPLAY_OPTIONS options;
    LINE_RECORDER              gal( options );
    KIGFX::PCB_VIEW            view;
    KIGFX::PCB_PAINTER         painter( &gal, FRAME_PCB_EDITOR );
    RATSNEST_VIEW_ITEM         ratsnest( m_board.GetConnectivity() );

    KIGFX::PCB_RENDER_SETTINGS* settings = painter.GetSettings();
    settings->SetLayerColor( LAYER_RATSNEST, KIGFX::COLOR4D( 0.0, 0.8, 0.8, 0.35 ) );
    settings->SetLayerColor( LAYER_PCB_BACKGROUND, KIGFX::COLOR4D( 0.0, 0.0, 0.0, 1.0 ) );

    view.SetGAL( &gal );
    view.SetPainter( &painter );
    view.SetCenter( VECTOR2D( mm( 10 ), mm( 10 ) ) );
    view.SetScale( 1.0 );
    BOOST_REQUIRE( view.GetViewport().Contains( VECTOR2D( 0, 0 ) ) );

    auto draw = [&]() -> const std::vector<DRAWN_LINE>&
    {
        gal.m_Lines.clear();
        gal.SetLayerDepth( 0.0 );
        ratsnest.ViewDraw( LAYER_RATSNEST, &view );
        return gal.m_Lines;
    };

    // Normal ratsnest: both nets, drawn alike
    BOOST_REQUIRE_EQUAL( draw().size(), 2 );
    BOOST_CHECK( gal.m_Lines[0].m_Color == gal.m_Lines[1].m_Color );
    const DRAWN_LINE normal = gal.m_Lines[0];

    // Show SDA: SCL first and dimmed, then SDA thicker, opaque and in front
    settings->SetShownRatsnestNets( { m_sda } );
    BOOST_REQUIRE_EQUAL( draw().size(), 2 );
    const DRAWN_LINE other = gal.m_Lines[0];
    const DRAWN_LINE shown = gal.m_Lines[1];

    BOOST_CHECK_EQUAL( other.m_Start.y, mm( 10 ) );
    BOOST_CHECK_EQUAL( shown.m_Start.y, 0 );
    BOOST_CHECK_LT( other.m_Color.a, normal.m_Color.a );
    BOOST_CHECK_EQUAL( shown.m_Color.a, 1.0 );
    BOOST_CHECK_GT( shown.m_Color.GetBrightness(), normal.m_Color.GetBrightness() );
    BOOST_CHECK_GT( shown.m_Width, 2.0 * other.m_Width );
    BOOST_CHECK_LT( shown.m_Depth, other.m_Depth );

    // The user's hidden nets and global switch do not matter for a shown net
    settings->GetHiddenNets() = { m_sda, m_scl };
    BOOST_REQUIRE_EQUAL( draw().size(), 1 );
    BOOST_CHECK_EQUAL( gal.m_Lines[0].m_Start.y, 0 );

    settings->GetHiddenNets().clear();
    cfg.m_settings.m_Display.m_ShowGlobalRatsnest = false;

    for( FOOTPRINT* footprint : m_board.Footprints() )
    {
        for( PAD* pad : footprint->Pads() )
            pad->SetLocalRatsnestVisible( false );
    }

    BOOST_REQUIRE_EQUAL( draw().size(), 1 );
    BOOST_CHECK_EQUAL( gal.m_Lines[0].m_Start.y, 0 );

    // Leaving the tool: back to nothing
    settings->SetShownRatsnestNets( {} );
    BOOST_CHECK( draw().empty() );
}


BOOST_AUTO_TEST_SUITE_END()

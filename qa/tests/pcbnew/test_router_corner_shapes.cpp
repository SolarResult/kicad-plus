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

#include <board.h>
#include <board_design_settings.h>
#include <json_common.h>
#include <settings/json_settings_internals.h>
#include <footprint.h>
#include <netinfo.h>
#include <pad.h>
#include <pcb_track.h>

#include <router/pns_kicad_iface.h>
#include <router/pns_arc.h>
#include <router/pns_line.h>
#include <router/pns_node.h>
#include <router/pns_placement_algo.h>
#include <router/pns_router.h>
#include <router/pns_routing_settings.h>
#include <router/pns_segment.h>
#include <router/pns_sizes_settings.h>

#include <memory>


using namespace PNS;

namespace
{

constexpr int mm( double aValue )
{
    return static_cast<int>( aValue * 1e6 );
}


class RECORDING_IFACE : public PNS_KICAD_IFACE_BASE
{
public:
    void AddItem( ITEM* aItem ) override { m_added.push_back( aItem ); }

    std::vector<ITEM*> m_added;
};


const CORNER_SHAPE fixedShapes[] = { CS_45_STRAIGHT_FIRST,          CS_45_DIAGONAL_FIRST,
                                     CS_45_ROUNDED_STRAIGHT_FIRST,  CS_45_ROUNDED_DIAGONAL_FIRST,
                                     CS_90_HORIZONTAL_FIRST,        CS_90_VERTICAL_FIRST,
                                     CS_90_ROUNDED_HORIZONTAL_FIRST, CS_90_ROUNDED_VERTICAL_FIRST };

const PNS_MODE allModes[] = { RM_MarkObstacles, RM_Walkaround, RM_Shove };


bool is90( CORNER_SHAPE aShape )
{
    return aShape >= CS_90_HORIZONTAL_FIRST && aShape <= CS_90_ROUNDED_VERTICAL_FIRST;
}


bool isRounded( CORNER_SHAPE aShape )
{
    return aShape == CS_45_ROUNDED_STRAIGHT_FIRST || aShape == CS_45_ROUNDED_DIAGONAL_FIRST
           || aShape == CS_90_ROUNDED_HORIZONTAL_FIRST || aShape == CS_90_ROUNDED_VERTICAL_FIRST;
}


bool isSecond( CORNER_SHAPE aShape )
{
    return ROUTING_SETTINGS::OtherOrder( aShape ) < aShape;
}


struct CORNER_SHAPE_FIXTURE
{
    CORNER_SHAPE_FIXTURE() :
            m_settings( nullptr, "" )
    {
        m_board = std::make_unique<BOARD>();
        m_netA = new NETINFO_ITEM( m_board.get(), wxT( "A" ), 1 );
        m_netB = new NETINFO_ITEM( m_board.get(), wxT( "B" ), 2 );
        m_board->Add( m_netA );
        m_board->Add( m_netB );
        m_settings.SetCornerShape( CS_AUTOMATIC );
    }

    PCB_TRACK* addTrack( const VECTOR2I& aStart, const VECTOR2I& aEnd, NETINFO_ITEM* aNet )
    {
        PCB_TRACK* track = new PCB_TRACK( m_board.get() );
        track->SetStart( aStart );
        track->SetEnd( aEnd );
        track->SetWidth( mm( 0.25 ) );
        track->SetLayer( F_Cu );
        track->SetNet( aNet );
        m_board->Add( track );
        return track;
    }

    PAD* addPad( const VECTOR2I& aPos, const VECTOR2I& aSize, NETINFO_ITEM* aNet )
    {
        FOOTPRINT* footprint = new FOOTPRINT( m_board.get() );
        PAD*       pad = new PAD( footprint );

        pad->SetAttribute( PAD_ATTRIB::SMD );
        pad->SetLayerSet( LSET( { F_Cu } ) );
        pad->SetShape( PADSTACK::ALL_LAYERS, PAD_SHAPE::RECTANGLE );
        pad->SetSize( PADSTACK::ALL_LAYERS, aSize );
        pad->SetPosition( aPos );
        pad->SetNet( aNet );
        footprint->Add( pad );
        m_board->Add( footprint );
        return pad;
    }

    void start( PNS_MODE aMode, const VECTOR2I& aPos, BOARD_ITEM* aItem )
    {
        m_settings.SetMode( aMode );

        // The router is a singleton of sorts, so the old one must be gone before there's a new one
        m_router.reset();
        m_router = std::make_unique<ROUTER>();
        m_iface = std::make_unique<RECORDING_IFACE>();
        m_iface->SetBoard( m_board.get() );
        m_router->SetInterface( m_iface.get() );
        m_router->ClearWorld();
        m_router->SyncWorld();
        m_router->LoadSettings( &m_settings );
        m_router->SetMode( PNS_MODE_ROUTE_SINGLE );

        SIZES_SETTINGS sizes( m_router->Sizes() );
        sizes.SetTrackWidth( mm( 0.25 ) );
        sizes.SetTrackWidthIsExplicit( true );
        m_router->UpdateSizes( sizes );

        ITEM* startItem = aItem ? m_router->GetWorld()->FindItemByParent( aItem ) : nullptr;
        BOOST_REQUIRE( m_router->StartRouting( aPos, startItem, m_iface->GetPNSLayerFromBoardLayer( F_Cu ) ) );
    }

    SHAPE_LINE_CHAIN track()
    {
        ITEM_SET traces = m_router->Placer()->Traces();
        BOOST_REQUIRE_EQUAL( traces.Size(), 1 );
        return static_cast<LINE*>( traces[0] )->CLine();
    }

    /// Checked independently of the code that builds the shape
    void checkShape( CORNER_SHAPE aShape, const SHAPE_LINE_CHAIN& aLine, const VECTOR2I& aStart,
                     const VECTOR2I& aEnd )
    {
        BOOST_REQUIRE_GE( aLine.PointCount(), 2 );
        BOOST_CHECK_EQUAL( aLine.CPoint( 0 ), aStart );
        BOOST_CHECK_EQUAL( aLine.CLastPoint(), aEnd );
        BOOST_CHECK_EQUAL( aLine.ShapeCount(), 2 );
        BOOST_CHECK_EQUAL( aLine.ArcCount(), isRounded( aShape ) ? 1 : 0 );

        if( isRounded( aShape ) )
            return;

        VECTOR2I first = aLine.CPoint( 1 ) - aLine.CPoint( 0 );

        if( is90( aShape ) )
        {
            BOOST_CHECK_EQUAL( first.x == 0, isSecond( aShape ) );
            BOOST_CHECK_EQUAL( first.y == 0, !isSecond( aShape ) );
        }
        else
        {
            BOOST_CHECK_EQUAL( std::abs( first.x ) == std::abs( first.y ), isSecond( aShape ) );
            BOOST_CHECK_EQUAL( first.x == 0 || first.y == 0, !isSecond( aShape ) );
        }
    }

    std::unique_ptr<BOARD>           m_board;
    ROUTING_SETTINGS                 m_settings;
    std::unique_ptr<RECORDING_IFACE> m_iface;
    std::unique_ptr<ROUTER>          m_router;
    NETINFO_ITEM*                    m_netA;
    NETINFO_ITEM*                    m_netB;
};

} // namespace


BOOST_FIXTURE_TEST_SUITE( RouterCornerShapes, CORNER_SHAPE_FIXTURE )


BOOST_AUTO_TEST_CASE( SettingsRoundTrip )
{
    BOOST_CHECK_EQUAL( m_settings.GetCornerShape(), CS_AUTOMATIC );

    for( int i = 0; i < CS_COUNT; i++ )
    {
        m_settings.SetCornerShape( static_cast<CORNER_SHAPE>( i ) );
        BOOST_CHECK_EQUAL( m_settings.GetCornerShape(), i );

        m_settings.Store();
        m_settings.SetCornerShape( i == CS_45_DIAGONAL_FIRST ? CS_FREE_ANGLE : CS_45_DIAGONAL_FIRST );
        m_settings.Load();
        BOOST_CHECK_EQUAL( m_settings.GetCornerShape(), i );
    }

    // Automatic is about the order, not about the type
    m_settings.SetCornerShape( CS_90_ROUNDED_VERTICAL_FIRST );
    m_settings.SetCornerShape( CS_AUTOMATIC );
    BOOST_CHECK( m_settings.GetCornerMode() == DIRECTION_45::ROUNDED_90 );

    // A file of an older version
    m_settings.SetCornerShape( CS_90_VERTICAL_FIRST );
    m_settings.Store();
    m_settings.Internals()->erase( "corner_order" );
    m_settings.Load();
    BOOST_CHECK_EQUAL( m_settings.GetCornerShape(), CS_AUTOMATIC );
    BOOST_CHECK( m_settings.GetCornerMode() == DIRECTION_45::MITERED_90 );
}


BOOST_AUTO_TEST_CASE( RightClickOrder )
{
    bool         seen = false;
    CORNER_SHAPE shape = CS_45_STRAIGHT_FIRST;

    for( CORNER_SHAPE expected : { CS_45_DIAGONAL_FIRST, CS_45_ROUNDED_STRAIGHT_FIRST, CS_45_ROUNDED_DIAGONAL_FIRST,
                                   CS_90_HORIZONTAL_FIRST, CS_90_VERTICAL_FIRST, CS_90_ROUNDED_HORIZONTAL_FIRST,
                                   CS_90_ROUNDED_VERTICAL_FIRST, CS_FREE_ANGLE, CS_45_STRAIGHT_FIRST,
                                   CS_45_DIAGONAL_FIRST } )
    {
        shape = ROUTING_SETTINGS::NextCornerShape( shape, false, seen );
        BOOST_CHECK_EQUAL( shape, expected );
    }

    // Starting with the second order, the first one comes first
    seen = false;
    shape = ROUTING_SETTINGS::NextCornerShape( CS_90_VERTICAL_FIRST, false, seen );
    BOOST_CHECK_EQUAL( shape, CS_90_HORIZONTAL_FIRST );
    BOOST_CHECK_EQUAL( ROUTING_SETTINGS::NextCornerShape( shape, false, seen ), CS_90_ROUNDED_HORIZONTAL_FIRST );

    for( CORNER_SHAPE fixed : fixedShapes )
    {
        shape = ROUTING_SETTINGS::NextCornerShape( fixed, true, seen );
        BOOST_CHECK_NE( shape, fixed );
        BOOST_CHECK_EQUAL( ROUTING_SETTINGS::NextCornerShape( shape, true, seen ), fixed );
    }

    BOOST_CHECK_EQUAL( ROUTING_SETTINGS::NextCornerShape( CS_FREE_ANGLE, true, seen ), CS_FREE_ANGLE );
}


BOOST_AUTO_TEST_CASE( FixedWhateverTheMouseDoes )
{
    // An oblong pad, which smart pads would like to leave at its short side
    const VECTOR2I origin( 0, 0 );
    PAD*           pad = addPad( origin, VECTOR2I( mm( 3 ), mm( 0.6 ) ), m_netA );

    // Both flat and steep, in all quadrants
    const std::vector<VECTOR2I> ends = { { mm( 20 ), mm( 7 ) },   { mm( 7 ), mm( 20 ) },   { mm( -20 ), mm( 7 ) },
                                         { mm( -7 ), mm( -20 ) }, { mm( 20 ), mm( -19 ) }, { mm( 6 ), mm( -20 ) } };

    for( PNS_MODE mode : allModes )
    {
        for( bool autoPosture : { true, false } )
        {
            for( CORNER_SHAPE shape : fixedShapes )
            {
                for( const VECTOR2I& end : ends )
                {
                    BOOST_TEST_CONTEXT( "mode " << mode << " auto " << autoPosture << " shape " << shape << " end "
                                                << end )
                    {
                        m_settings.SetAutoPosture( autoPosture );
                        m_settings.SetCornerShape( shape );
                        start( mode, origin, pad );

                        // First along one side, then along the other one
                        for( const VECTOR2I& corner : { VECTOR2I( end.x, 0 ), VECTOR2I( 0, end.y ) } )
                        {
                            for( int i = 1; i <= 10; i++ )
                                m_router->Move( corner * i / 10, nullptr );

                            for( int i = 1; i <= 10; i++ )
                                m_router->Move( corner + ( end - corner ) * i / 10, nullptr );

                            checkShape( shape, track(), origin, end );
                        }

                        // The next part doesn't care about the previous one, not even if that
                        // gives a sharp corner
                        BOOST_CHECK( !m_router->FixRoute( end, nullptr, false, false ) );

                        for( const VECTOR2I& next : { VECTOR2I( end.x + mm( 9 ), end.y + mm( 4 ) ),
                                                      VECTOR2I( end.x - mm( 4 ), end.y - mm( 9 ) ) } )
                        {
                            m_router->Move( end + ( next - end ) / 3, nullptr );
                            m_router->Move( next, nullptr );
                            checkShape( shape, track(), end, next );
                        }

                        m_router->CommitRouting();
                        BOOST_CHECK_EQUAL( m_iface->m_added.size(), 2 );
                    }
                }
            }
        }
    }
}


BOOST_AUTO_TEST_CASE( FixedWhenContinuingATrack )
{
    const VECTOR2I origin( 0, 0 );
    const VECTOR2I end( mm( 12 ), mm( 5 ) );

    for( const VECTOR2I& from : { VECTOR2I( mm( -5 ), 0 ), VECTOR2I( mm( -5 ), mm( -5 ) ), VECTOR2I( mm( 5 ), 0 ),
                                  VECTOR2I( 0, mm( 5 ) ) } )
    {
        PCB_TRACK* existing = addTrack( from, origin, m_netA );

        for( PNS_MODE mode : allModes )
        {
            for( CORNER_SHAPE shape : fixedShapes )
            {
                BOOST_TEST_CONTEXT( "from " << from << " mode " << mode << " shape " << shape )
                {
                    m_settings.SetCornerShape( shape );
                    start( mode, origin, existing );
                    m_router->Move( end / 4, nullptr );
                    m_router->Move( end, nullptr );
                    checkShape( shape, track(), origin, end );
                }
            }
        }

        m_router.reset();
        m_board->Delete( existing );
    }
}


BOOST_AUTO_TEST_CASE( OnlyObstaclesBendIt )
{
    // Straight-first runs into this, and diagonal-first would not
    PAD* pad = addPad( VECTOR2I( 0, 0 ), VECTOR2I( mm( 1 ), mm( 1 ) ), m_netA );
    PAD* obstacle = addPad( VECTOR2I( mm( 8 ), 0 ), VECTOR2I( mm( 1 ), mm( 1 ) ), m_netB );

    const VECTOR2I end( mm( 20 ), mm( 5 ) );

    for( PNS_MODE mode : { RM_Walkaround, RM_Shove } )
    {
        BOOST_TEST_CONTEXT( "mode " << mode )
        {
            m_settings.SetCornerShape( CS_45_STRAIGHT_FIRST );
            start( mode, pad->GetPosition(), pad );
            m_router->Move( end, nullptr );

            SHAPE_LINE_CHAIN line = track();

            BOOST_CHECK_EQUAL( line.CLastPoint(), end );
            BOOST_CHECK_GT( line.SegmentCount(), 2 );
            BOOST_CHECK_LT( line.SegmentCount(), 8 );
            BOOST_CHECK( DIRECTION_45( line.CSegment( 0 ) ) == DIRECTION_45( DIRECTION_45::E ) );
            BOOST_CHECK( DIRECTION_45( line.CSegment( -1 ) ) == DIRECTION_45( DIRECTION_45::SE ) );
            BOOST_CHECK( !obstacle->GetEffectiveShape( F_Cu )->Collide( &line, mm( 0.125 ) ) );

            // The other order is free, so it isn't touched
            m_settings.SetCornerShape( CS_45_DIAGONAL_FIRST );
            m_router->Move( end, nullptr );
            checkShape( CS_45_DIAGONAL_FIRST, track(), pad->GetPosition(), end );
        }
    }
}


BOOST_AUTO_TEST_CASE( RightClickWhileRouting )
{
    PAD*           pad = addPad( VECTOR2I( 0, 0 ), VECTOR2I( mm( 1 ), mm( 1 ) ), m_netA );
    const VECTOR2I end( mm( 20 ), mm( 7 ) );

    for( DIRECTION_45::CORNER_MODE cornerMode : { DIRECTION_45::MITERED_45, DIRECTION_45::ROUNDED_45,
                                                  DIRECTION_45::MITERED_90, DIRECTION_45::ROUNDED_90 } )
    {
        for( bool flipped : { false, true } )
        {
            BOOST_TEST_CONTEXT( "corner mode " << cornerMode << " flipped " << flipped )
            {
                m_settings.SetCornerShape( CS_AUTOMATIC );
                m_settings.SetCornerMode( cornerMode );
                start( RM_Walkaround, pad->GetPosition(), pad );
                m_router->Move( end, nullptr );

                if( flipped )
                {
                    m_router->FlipPosture();
                    m_router->Move( end, nullptr );
                    BOOST_CHECK_EQUAL( m_settings.GetCornerShape(), CS_AUTOMATIC );
                }

                SHAPE_LINE_CHAIN before = track();

                m_router->NextCornerShape( false );
                CORNER_SHAPE shape = m_settings.GetCornerShape();
                BOOST_CHECK_NE( shape, CS_AUTOMATIC );
                BOOST_CHECK( m_settings.GetCornerMode() == cornerMode );

                m_router->Move( end, nullptr );
                checkShape( shape, track(), pad->GetPosition(), end );
                BOOST_CHECK( !track().CompareGeometry( before ) );

                // What was on the screen was the other order, as a fixed shape
                m_router->FlipPosture();
                BOOST_CHECK_EQUAL( m_settings.GetCornerShape(), ROUTING_SETTINGS::OtherOrder( shape ) );
                m_router->Move( end, nullptr );
                BOOST_CHECK( track().CompareGeometry( before ) );
            }
        }
    }

    m_settings.SetCornerShape( CS_45_STRAIGHT_FIRST );
    start( RM_Walkaround, pad->GetPosition(), pad );
    m_router->NextCornerShape( false );
    BOOST_CHECK_EQUAL( m_settings.GetCornerShape(), CS_45_DIAGONAL_FIRST );
    m_router->NextCornerShape( false );
    BOOST_CHECK_EQUAL( m_settings.GetCornerShape(), CS_45_ROUNDED_STRAIGHT_FIRST );

    // A choice in the toolbar starts it over
    m_router->NextCornerShape( false );
    m_settings.SetCornerShape( CS_90_VERTICAL_FIRST );
    m_router->NextCornerShape( false );
    BOOST_CHECK_EQUAL( m_settings.GetCornerShape(), CS_90_HORIZONTAL_FIRST );

    // Differential pairs have no types
    m_router->SetMode( PNS_MODE_ROUTE_DIFF_PAIR );
    m_router->NextCornerShape( false );
    BOOST_CHECK_EQUAL( m_settings.GetCornerShape(), CS_90_HORIZONTAL_FIRST );
}


BOOST_AUTO_TEST_SUITE_END()

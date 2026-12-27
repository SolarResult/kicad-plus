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
#include <board_design_settings.h>
#include <drc/drc_engine.h>
#include <netinfo.h>
#include <pcb_track.h>

#include <router/pns_kicad_iface.h>
#include <router/pns_line.h>
#include <router/pns_node.h>
#include <router/pns_placement_algo.h>
#include <router/pns_router.h>
#include <router/pns_routing_settings.h>
#include <router/pns_segment.h>
#include <router/pns_sizes_settings.h>
#include <router/pns_via.h>

#include <memory>
#include <random>


namespace
{

constexpr int mm( double aValue )
{
    return static_cast<int>( aValue * 1e6 );
}


/// Remembers what the router commits.
class RECORDING_IFACE : public PNS_KICAD_IFACE_BASE
{
public:
    void AddItem( PNS::ITEM* aItem ) override { m_added.push_back( aItem ); }
    void RemoveItem( PNS::ITEM* aItem ) override { m_removed.push_back( aItem ); }
    void UpdateItem( PNS::ITEM* aItem ) override { m_updated.push_back( aItem ); }

    std::vector<PNS::ITEM*> m_added;
    std::vector<PNS::ITEM*> m_removed;
    std::vector<PNS::ITEM*> m_updated;
};


/**
 * Two vias on net A, at (0, 0) and (20, 7), which is not a multiple of 45 degrees.  Tests can put
 * something of net B in between.
 */
struct FREE_ANGLE_FIXTURE
{
    FREE_ANGLE_FIXTURE() :
            m_settings( nullptr, "" ),
            m_start( 0, 0 ),
            m_end( mm( 20 ), mm( 7 ) )
    {
        m_board = std::make_unique<BOARD>();
        m_netA = new NETINFO_ITEM( m_board.get(), wxT( "A" ), 1 );
        m_netB = new NETINFO_ITEM( m_board.get(), wxT( "B" ), 2 );
        m_board->Add( m_netA );
        m_board->Add( m_netB );

        BOARD_DESIGN_SETTINGS& bds = m_board->GetDesignSettings();
        bds.m_DRCEngine = std::make_shared<DRC_ENGINE>( m_board.get(), &bds );
        bds.m_DRCEngine->InitEngine( wxFileName() );

        m_startVia = addVia( m_start, m_netA );
        m_endVia = addVia( m_end, m_netA );

        m_settings.SetFreeAngleMode( true );
    }

    PCB_VIA* addVia( const VECTOR2I& aPos, NETINFO_ITEM* aNet )
    {
        PCB_VIA* via = new PCB_VIA( m_board.get() );
        via->SetPosition( aPos );
        via->SetWidth( PADSTACK::ALL_LAYERS, mm( 0.8 ) );
        via->SetDrill( mm( 0.4 ) );
        via->SetLayerPair( F_Cu, B_Cu );
        via->SetNet( aNet );
        m_board->Add( via );
        return via;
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

    /// Put a track of another net across the straight line between the vias.
    PCB_TRACK* addWall()
    {
        return addTrack( VECTOR2I( mm( 10 ), mm( -5 ) ), VECTOR2I( mm( 10 ), mm( 12 ) ), m_netB );
    }

    void startRouting( PNS::PNS_MODE aMode )
    {
        m_settings.SetMode( aMode );

        // The router is a singleton of sorts, so the old one must be gone before there's a new one
        m_router.reset();
        m_router = std::make_unique<PNS::ROUTER>();
        m_iface = std::make_unique<RECORDING_IFACE>();
        m_iface->SetBoard( m_board.get() );
        m_router->SetInterface( m_iface.get() );
        m_router->ClearWorld();
        m_router->SyncWorld();
        m_router->LoadSettings( &m_settings );
        m_router->SetMode( PNS::PNS_MODE_ROUTE_SINGLE );

        PNS::SIZES_SETTINGS sizes( m_router->Sizes() );
        sizes.SetTrackWidth( mm( 0.25 ) );
        sizes.SetTrackWidthIsExplicit( true );
        sizes.SetViaDiameter( mm( 0.8 ) );
        sizes.SetViaDrill( mm( 0.4 ) );
        sizes.SetViaType( VIATYPE::THROUGH );
        m_router->UpdateSizes( sizes );

        PNS::ITEM* startItem = m_router->GetWorld()->FindItemByParent( m_startVia );
        BOOST_REQUIRE( startItem );
        BOOST_REQUIRE_MESSAGE( m_router->StartRouting( m_start, startItem,
                                                       m_iface->GetPNSLayerFromBoardLayer( F_Cu ) ),
                               m_router->FailureReason() );
    }

    PNS::ITEM* endItem() { return m_router->GetWorld()->FindItemByParent( m_endVia ); }

    PNS::LINE head()
    {
        PNS::ITEM_SET traces = m_router->Placer()->Traces();
        BOOST_REQUIRE_EQUAL( traces.Size(), 1 );
        return *static_cast<PNS::LINE*>( traces[0] );
    }

    /// The head must be a single segment, starting at aFrom and pointing at aTarget.
    void checkStraight( const VECTOR2I& aFrom, const VECTOR2I& aTarget )
    {
        PNS::LINE line = head();

        BOOST_REQUIRE_EQUAL( line.SegmentCount(), 1 );
        BOOST_CHECK_EQUAL( line.CLine().CPoint( 0 ), aFrom );
        BOOST_CHECK_LE( SEG( aFrom, aTarget ).Distance( line.CLine().CLastPoint() ), 2 );
    }

    /// Nothing the router committed may collide with anything.
    void checkNoViolations()
    {
        for( const std::vector<PNS::ITEM*>* items : { &m_iface->m_added, &m_iface->m_updated } )
        {
            for( PNS::ITEM* item : *items )
                BOOST_CHECK( !m_router->GetWorld()->CheckColliding( item ) );
        }
    }

    std::vector<PNS::SEGMENT*> addedSegments()
    {
        std::vector<PNS::SEGMENT*> segs;

        for( PNS::ITEM* item : m_iface->m_added )
        {
            if( item->OfKind( PNS::ITEM::SEGMENT_T ) )
                segs.push_back( static_cast<PNS::SEGMENT*>( item ) );
        }

        return segs;
    }

    std::unique_ptr<BOARD>           m_board;
    PNS::ROUTING_SETTINGS            m_settings;
    std::unique_ptr<RECORDING_IFACE> m_iface;
    std::unique_ptr<PNS::ROUTER>     m_router;

    VECTOR2I      m_start;
    VECTOR2I      m_end;
    NETINFO_ITEM* m_netA;
    NETINFO_ITEM* m_netB;
    PCB_VIA*      m_startVia;
    PCB_VIA*      m_endVia;
};

const PNS::PNS_MODE allModes[] = { PNS::RM_MarkObstacles, PNS::RM_Walkaround, PNS::RM_Shove };
const PNS::PNS_MODE safeModes[] = { PNS::RM_Walkaround, PNS::RM_Shove };

} // namespace


BOOST_FIXTURE_TEST_SUITE( RouterFreeAngle, FREE_ANGLE_FIXTURE )


BOOST_AUTO_TEST_CASE( CycleOrder )
{
    using CM = DIRECTION_45::CORNER_MODE;

    PNS::ROUTER router;
    router.LoadSettings( &m_settings );
    router.SetMode( PNS::PNS_MODE_ROUTE_SINGLE );

    m_settings.SetCornerMode( CM::MITERED_45 );
    m_settings.SetFreeAngleMode( false );

    for( CM expected : { CM::ROUNDED_45, CM::MITERED_90, CM::ROUNDED_90 } )
    {
        router.ToggleCornerMode();
        BOOST_CHECK( m_settings.GetCornerMode() == expected );
        BOOST_CHECK( !m_settings.GetFreeAngleMode() );
    }

    router.ToggleCornerMode();
    BOOST_CHECK( m_settings.GetFreeAngleMode() );

    router.ToggleCornerMode();
    BOOST_CHECK( !m_settings.GetFreeAngleMode() );
    BOOST_CHECK( m_settings.GetCornerMode() == CM::MITERED_45 );
}


BOOST_AUTO_TEST_CASE( DiffPairCycleSkipsFreeAngle )
{
    using CM = DIRECTION_45::CORNER_MODE;

    PNS::ROUTER router;
    router.LoadSettings( &m_settings );
    router.SetMode( PNS::PNS_MODE_ROUTE_DIFF_PAIR );

    BOOST_CHECK( !router.SupportsFreeAngle() );

    for( bool freeAngle : { false, true } )
    {
        m_settings.SetCornerMode( CM::MITERED_45 );
        m_settings.SetFreeAngleMode( freeAngle );

        for( CM expected : { CM::ROUNDED_45, CM::MITERED_90, CM::ROUNDED_90, CM::MITERED_45 } )
        {
            router.ToggleCornerMode();
            BOOST_CHECK( m_settings.GetCornerMode() == expected );

            // The setting for single tracks must survive
            BOOST_CHECK_EQUAL( m_settings.GetFreeAngleMode(), freeAngle );
        }
    }
}


BOOST_AUTO_TEST_CASE( StraightTrackInEveryMode )
{
    for( PNS::PNS_MODE mode : allModes )
    {
        BOOST_TEST_CONTEXT( "mode " << mode )
        {
            startRouting( mode );

            // Wander about first.  The head must always be one straight segment.
            for( const VECTOR2I& pt : { VECTOR2I( mm( 3 ), mm( 1 ) ), VECTOR2I( mm( 9 ), mm( -4 ) ),
                                        VECTOR2I( mm( -5 ), mm( 11 ) ), VECTOR2I( mm( 14 ), mm( 2 ) ) } )
            {
                m_router->Move( pt, nullptr );
                checkStraight( m_start, pt );
                BOOST_CHECK_EQUAL( head().CLine().CLastPoint(), pt );
            }

            m_router->Move( m_end, endItem() );
            checkStraight( m_start, m_end );

            BOOST_CHECK( m_router->FixRoute( m_end, endItem(), false, false ) );
            m_router->CommitRouting();

            std::vector<PNS::SEGMENT*> segs = addedSegments();
            BOOST_REQUIRE_EQUAL( segs.size(), 1 );
            BOOST_CHECK_EQUAL( segs[0]->Seg().A, m_start );
            BOOST_CHECK_EQUAL( segs[0]->Seg().B, m_end );
            BOOST_CHECK( m_iface->m_removed.empty() );
            checkNoViolations();
        }
    }
}


BOOST_AUTO_TEST_CASE( StopsAtObstacle )
{
    addWall();

    for( PNS::PNS_MODE mode : safeModes )
    {
        BOOST_TEST_CONTEXT( "mode " << mode )
        {
            startRouting( mode );
            m_router->Move( m_end, endItem() );
            checkStraight( m_start, m_end );

            // Clearance is 0.2mm and both tracks are 0.25mm wide
            PNS::LINE stopped = head();
            int       gap = mm( 10 ) - stopped.CLine().CLastPoint().x - mm( 0.25 );
            BOOST_CHECK_GE( gap, mm( 0.2 ) - 1 );
            BOOST_CHECK_LE( gap, mm( 0.2 ) + mm( 0.01 ) );
            BOOST_CHECK( stopped.GetBlockingObstacle() );

            // Clicking on the end item must not finish the route, as we aren't there
            BOOST_CHECK( !m_router->FixRoute( m_end, endItem(), false, false ) );
            BOOST_CHECK( m_router->RoutingInProgress() );

            m_router->CommitRouting();

            BOOST_CHECK_EQUAL( addedSegments().size(), 1 );
            BOOST_CHECK( m_iface->m_removed.empty() );  // Nothing was shoved
            BOOST_CHECK( m_iface->m_updated.empty() );
            checkNoViolations();
        }
    }
}


BOOST_AUTO_TEST_CASE( CanContinueAroundObstacleWithOtherBends )
{
    addWall();

    for( PNS::PNS_MODE mode : safeModes )
    {
        BOOST_TEST_CONTEXT( "mode " << mode )
        {
            m_settings.SetFreeAngleMode( true );
            startRouting( mode );
            m_router->Move( m_end, nullptr );
            BOOST_CHECK( !m_router->FixRoute( m_end, nullptr, false, false ) );

            m_settings.SetFreeAngleMode( false );
            m_settings.SetCornerMode( DIRECTION_45::CORNER_MODE::MITERED_45 );
            m_router->Move( m_end, endItem() );
            BOOST_CHECK_EQUAL( head().CLine().CLastPoint(), m_end );
            BOOST_CHECK( m_router->FixRoute( m_end, endItem(), false, false ) );
            m_router->CommitRouting();
            checkNoViolations();
        }
    }
}


BOOST_AUTO_TEST_CASE( FinishDoesNotCrossObstacle )
{
    addWall();

    for( PNS::PNS_MODE mode : safeModes )
    {
        startRouting( mode );
        m_router->Move( VECTOR2I( mm( 2 ), mm( 1 ) ), nullptr );
        BOOST_CHECK( !m_router->Finish() );
        m_router->CommitRouting();
        checkNoViolations();
    }
}


BOOST_AUTO_TEST_CASE( HighlightCollisionsHonoursDrcSetting )
{
    addWall();

    for( bool allow : { false, true } )
    {
        m_settings.SetAllowDRCViolations( allow );
        startRouting( PNS::RM_MarkObstacles );
        m_router->Move( m_end, endItem() );
        checkStraight( m_start, m_end );
        BOOST_CHECK_EQUAL( head().CLine().CLastPoint(), m_end );

        BOOST_CHECK_EQUAL( m_router->FixRoute( m_end, endItem(), false, false ), allow );
        m_router->CommitRouting();
        BOOST_CHECK_EQUAL( addedSegments().size(), allow ? 1 : 0 );
    }

    // The setting only applies to highlight collisions mode
    startRouting( PNS::RM_Shove );
    m_router->Move( m_end, endItem() );
    m_router->FixRoute( m_end, endItem(), true, false );
    m_router->CommitRouting();
    checkNoViolations();
}


BOOST_AUTO_TEST_CASE( BlockedAtStartCommitsNothing )
{
    // Closer to the start than the clearance allows
    addTrack( VECTOR2I( mm( 0.35 ), mm( -5 ) ), VECTOR2I( mm( 0.35 ), mm( 5 ) ), m_netB );

    for( PNS::PNS_MODE mode : safeModes )
    {
        startRouting( mode );
        m_router->Move( m_end, endItem() );
        BOOST_CHECK( !m_router->FixRoute( m_end, endItem(), true, false ) );
        m_router->CommitRouting();
        BOOST_CHECK( m_iface->m_added.empty() );
        BOOST_CHECK( m_iface->m_removed.empty() );
    }
}


BOOST_AUTO_TEST_CASE( ViaBacksUpUntilItFits )
{
    addWall();

    for( PNS::PNS_MODE mode : safeModes )
    {
        BOOST_TEST_CONTEXT( "mode " << mode )
        {
            startRouting( mode );
            m_router->ToggleViaPlacement();
            BOOST_REQUIRE( m_router->IsPlacingVia() );

            m_router->Move( m_end, nullptr );
            checkStraight( m_start, m_end );
            BOOST_REQUIRE( head().EndsWithVia() );
            BOOST_CHECK_EQUAL( head().Via().Pos(), head().CLine().CLastPoint() );
            BOOST_CHECK_LT( head().Via().Pos().x, mm( 10 - 0.4 - 0.125 - 0.2 ) + 100 );

            m_router->FixRoute( m_end, nullptr, false, false );
            m_router->CommitRouting();

            // The hole of the via is an item of its own
            BOOST_CHECK_EQUAL( addedSegments().size(), 1 );
            BOOST_CHECK_EQUAL( m_iface->m_added.size(), 3 );
            checkNoViolations();
        }
    }
}


BOOST_AUTO_TEST_CASE( ViaWithoutRoomIsRefused )
{
    // A channel which is wide enough for the track but not for the via
    addTrack( VECTOR2I( mm( 1 ), mm( 0.5 ) ), VECTOR2I( mm( 20 ), mm( 0.5 ) ), m_netB );
    addTrack( VECTOR2I( mm( 1 ), mm( -0.5 ) ), VECTOR2I( mm( 20 ), mm( -0.5 ) ), m_netB );
    addVia( VECTOR2I( mm( -1 ), 0 ), m_netB );

    for( PNS::PNS_MODE mode : safeModes )
    {
        VECTOR2I target( mm( 15 ), mm( 0.01 ) );

        startRouting( mode );
        m_router->Move( target, nullptr );
        BOOST_CHECK_EQUAL( head().CLine().CLastPoint(), target );

        m_router->ToggleViaPlacement();
        m_router->Move( target, nullptr );
        m_router->FixRoute( target, nullptr, false, false );
        m_router->CommitRouting();

        // Either there's a via with enough room somewhere or there's nothing at all, but never just
        // the track.
        bool hasVia = false;

        for( PNS::ITEM* item : m_iface->m_added )
            hasVia |= item->OfKind( PNS::ITEM::VIA_T );

        BOOST_CHECK( hasVia || m_iface->m_added.empty() );
        checkNoViolations();
    }
}


BOOST_AUTO_TEST_CASE( SwitchingToFreeAngleUndoesShove )
{
    addWall();

    m_settings.SetFreeAngleMode( false );
    startRouting( PNS::RM_Shove );

    // Push the wall away...
    m_router->Move( VECTOR2I( mm( 9 ), mm( 3 ) ), nullptr );
    m_router->Move( VECTOR2I( mm( 11 ), mm( 3 ) ), nullptr );

    PNS::NODE::ITEM_VECTOR removed, added;
    m_router->Placer()->CurrentNode( true )->GetUpdatedItems( removed, added );
    BOOST_REQUIRE( !removed.empty() );

    // ...and switch, while hovering over something that belongs to the shoved state.
    PNS::ITEM* shoved = added.front();
    m_settings.SetFreeAngleMode( true );
    m_router->Move( VECTOR2I( mm( 11 ), mm( 3 ) ), shoved );
    checkStraight( m_start, VECTOR2I( mm( 11 ), mm( 3 ) ) );
    BOOST_CHECK_LT( head().CLine().CLastPoint().x, mm( 10 ) );

    m_router->FixRoute( VECTOR2I( mm( 11 ), mm( 3 ) ), nullptr, false, false );
    m_router->CommitRouting();

    BOOST_CHECK( m_iface->m_removed.empty() );
    BOOST_CHECK( m_iface->m_updated.empty() );
    BOOST_CHECK_EQUAL( addedSegments().size(), 1 );
    checkNoViolations();
}


BOOST_AUTO_TEST_CASE( MixedBendsReplaceTheUnfixedPart )
{
    for( PNS::PNS_MODE mode : allModes )
    {
        BOOST_TEST_CONTEXT( "mode " << mode )
        {
            m_settings.SetFreeAngleMode( false );
            m_settings.SetCornerMode( DIRECTION_45::CORNER_MODE::MITERED_45 );
            startRouting( mode );

            for( int i = 1; i <= 14; ++i )
                m_router->Move( VECTOR2I( mm( i ), mm( i % 4 ) ), nullptr );

            m_settings.SetFreeAngleMode( true );
            m_router->Move( m_end, endItem() );
            checkStraight( m_start, m_end );

            m_settings.SetFreeAngleMode( false );
            m_router->Move( m_end, endItem() );
            BOOST_CHECK_GT( head().SegmentCount(), 1 );
            BOOST_CHECK_EQUAL( head().CLine().CLastPoint(), m_end );

            m_router->StopRouting();
        }
    }
}


BOOST_AUTO_TEST_CASE( UndoLastSegmentKeepsEarlierOnes )
{
    const VECTOR2I p1( mm( 5 ), mm( 1 ) );
    const VECTOR2I p2( mm( 9 ), mm( 6 ) );
    const VECTOR2I p3( mm( 14 ), mm( 4 ) );

    for( PNS::PNS_MODE mode : allModes )
    {
        BOOST_TEST_CONTEXT( "mode " << mode )
        {
            startRouting( mode );

            for( const VECTOR2I& pt : { p1, p2, p3 } )
            {
                m_router->Move( pt, nullptr );
                BOOST_CHECK( !m_router->FixRoute( pt, nullptr, false, false ) );
            }

            m_router->UndoLastSegment();
            m_router->Move( m_end, nullptr );
            checkStraight( p2, m_end );

            m_router->UndoLastSegment();
            m_router->Move( m_end, nullptr );
            checkStraight( p1, m_end );

            BOOST_CHECK( m_router->FixRoute( m_end, endItem(), true, false ) );
            m_router->CommitRouting();

            std::vector<PNS::SEGMENT*> segs = addedSegments();
            BOOST_REQUIRE_EQUAL( segs.size(), 2 );

            int found = 0;

            for( PNS::SEGMENT* seg : segs )
            {
                if( seg->Seg() == SEG( m_start, p1 ) || seg->Seg() == SEG( p1, m_end ) )
                    found++;
            }

            BOOST_CHECK_EQUAL( found, 2 );
        }
    }
}


// Random clicks, mode changes, vias and undos on a crowded board.  Whatever happens, nothing that
// violates clearance may be committed as long as the free angle head is used.
BOOST_AUTO_TEST_CASE( RandomSessionsNeverCommitViolations )
{
    std::mt19937 rng( 4711 );

    auto rnd =
            [&]( int aMin, int aMax )
            {
                return aMin + static_cast<int>( rng() % ( aMax - aMin + 1 ) );
            };

    auto rndPoint =
            [&]()
            {
                return VECTOR2I( rnd( mm( -5 ), mm( 25 ) ), rnd( mm( -5 ), mm( 25 ) ) );
            };

    for( int ii = 0; ii < 25; ++ii )
    {
        VECTOR2I pos = rndPoint();

        if( pos.EuclideanNorm() > mm( 2 ) && ( pos - m_end ).EuclideanNorm() > mm( 2 ) )
            addVia( pos, m_netB );
    }

    int committed = 0;

    for( int session = 0; session < 40; ++session )
    {
        BOOST_TEST_CONTEXT( "session " << session )
        {
            m_settings.SetFreeAngleMode( true );
            m_settings.SetCornerMode( DIRECTION_45::CORNER_MODE::MITERED_45 );
            startRouting( safeModes[session % 2] );

            bool done = false;

            for( int step = 0; step < 40 && !done; ++step )
            {
                VECTOR2I pt = rndPoint();

                switch( rnd( 0, 9 ) )
                {
                case 0:
                    m_router->ToggleViaPlacement();
                    break;

                case 1:
                    m_router->UndoLastSegment();
                    break;

                case 2:
                    // Have a look at another bend shape, without fixing anything
                    m_settings.SetFreeAngleMode( false );
                    m_router->Move( pt, nullptr );
                    m_settings.SetFreeAngleMode( true );
                    break;

                case 3:
                    m_router->Move( m_end, endItem() );
                    done = m_router->FixRoute( m_end, endItem(), false, false );
                    continue;

                default:
                    break;
                }

                m_router->Move( pt, nullptr );

                if( rnd( 0, 1 ) )
                    m_router->FixRoute( pt, nullptr, false, false );
            }

            m_router->CommitRouting();
            committed += m_iface->m_added.size();

            BOOST_CHECK( m_iface->m_removed.empty() );
            checkNoViolations();
        }
    }

    // Make sure that the above did test something
    BOOST_CHECK_GT( committed, 100 );
}


BOOST_AUTO_TEST_SUITE_END()

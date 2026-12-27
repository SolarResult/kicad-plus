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

#include <pcbnew_utils/board_test_utils.h>

#include <board.h>
#include <board_commit.h>
#include <board_design_settings.h>
#include <collision_hatch.h>
#include <copper_collisions.h>
#include <core/profile.h>
#include <drc/drc_engine.h>
#include <drc/drc_item.h>
#include <footprint.h>
#include <netinfo.h>
#include <pad.h>
#include <pcb_marker.h>
#include <pcb_track.h>
#include <settings/settings_manager.h>
#include <tool/tool_manager.h>
#include <zone.h>


static constexpr int MM = 1000000;


/**
 * A two layer board with the default clearance of 0.2 mm.  All coordinates are in millimetres.
 *
 * Without connectivity, because tracks which are not connected to a pad take over the net of what
 * they touch.
 */
struct COLLISION_FIXTURE
{
    COLLISION_FIXTURE() :
            m_enabled( true ),
            m_requests( 0 ),
            m_hatch( nullptr,
                     [this]()
                     {
                         return m_enabled;
                     },
                     [this]()
                     {
                         m_requests++;
                     } )
    {
        m_mgr.SetEnvironment( &m_board, nullptr, nullptr, nullptr, nullptr );
        m_board.SetCopperLayerCount( 2 );

        m_board.Add( new NETINFO_ITEM( &m_board, wxT( "N1" ), 1 ) );
        m_board.Add( new NETINFO_ITEM( &m_board, wxT( "N2" ), 2 ) );

        BOARD_DESIGN_SETTINGS& settings = m_board.GetDesignSettings();

        settings.m_DRCEngine = std::make_shared<DRC_ENGINE>( &m_board, &settings );
        settings.m_DRCEngine->InitEngine( wxFileName() );

        m_hatch.SetBoard( &m_board );
    }

    static VECTOR2I Pos( double aX, double aY )
    {
        return VECTOR2I( KiROUND( aX * MM ), KiROUND( aY * MM ) );
    }

    /// Add an item the way the router does.
    template <typename T>
    T* Commit( T* aItem, int aNet )
    {
        aItem->SetNetCode( aNet );

        BOARD_COMMIT commit( &m_mgr, true, false );
        commit.Add( aItem );
        commit.Push( wxT( "Add" ), SKIP_CONNECTIVITY );
        return aItem;
    }

    PCB_TRACK* AddTrack( double aX1, double aY1, double aX2, double aY2, int aNet,
                         PCB_LAYER_ID aLayer = F_Cu )
    {
        PCB_TRACK* track = new PCB_TRACK( &m_board );

        track->SetStart( Pos( aX1, aY1 ) );
        track->SetEnd( Pos( aX2, aY2 ) );
        track->SetWidth( MM / 2 );
        track->SetLayer( aLayer );
        return Commit( track, aNet );
    }

    PCB_VIA* AddVia( double aX, double aY, int aNet )
    {
        PCB_VIA* via = new PCB_VIA( &m_board );

        via->SetPosition( Pos( aX, aY ) );
        via->SetWidth( PADSTACK::ALL_LAYERS, MM );
        via->SetDrill( MM / 2 );
        via->SetLayerPair( F_Cu, B_Cu );
        return Commit( via, aNet );
    }

    FOOTPRINT* AddPad( double aX, double aY, int aNet )
    {
        FOOTPRINT* footprint = new FOOTPRINT( &m_board );
        PAD*       pad = new PAD( footprint );

        pad->SetSize( PADSTACK::ALL_LAYERS, VECTOR2I( MM, MM ) );
        pad->SetAttribute( PAD_ATTRIB::SMD );
        pad->SetLayerSet( PAD::SMDMask() );
        footprint->Add( pad );
        footprint->SetPosition( Pos( aX, aY ) );
        m_board.Add( footprint );
        pad->SetNetCode( aNet );
        return footprint;
    }

    ZONE* AddFilledZone( double aX1, double aY1, double aX2, double aY2, int aNet )
    {
        ZONE*          zone = new ZONE( &m_board );
        SHAPE_POLY_SET fill;

        fill.NewOutline();

        for( const VECTOR2I& corner : { Pos( aX1, aY1 ), Pos( aX2, aY1 ), Pos( aX2, aY2 ), Pos( aX1, aY2 ) } )
        {
            zone->AppendCorner( corner, -1 );
            fill.Append( corner );
        }

        zone->SetLayer( F_Cu );
        zone->SetNetCode( aNet );
        m_board.Add( zone );
        zone->SetFilledPolysList( F_Cu, fill );
        zone->SetIsFilled( true );
        zone->SetNeedRefill( false );
        return zone;
    }

    template <typename FUNC>
    void Modify( BOARD_ITEM* aItem, FUNC aFunc )
    {
        BOARD_COMMIT commit( &m_mgr, true, false );
        commit.Modify( aItem );
        aFunc();
        commit.Push( wxT( "Modify" ), SKIP_CONNECTIVITY );
    }

    void Remove( BOARD_ITEM* aItem )
    {
        BOARD_COMMIT commit( &m_mgr, true, false );
        commit.Remove( aItem );
        commit.Push( wxT( "Remove" ), SKIP_CONNECTIVITY );
    }

    std::vector<COPPER_COLLISION> Find( BOARD_ITEM* aItem )
    {
        return COPPER_COLLISIONS::Find( m_board, COPPER_COLLISIONS::CopperItems( aItem ) );
    }

    size_t Hatched()
    {
        m_hatch.Update();
        return m_hatch.Items().size();
    }

    bool            m_enabled;
    int             m_requests;
    BOARD           m_board;
    TOOL_MANAGER    m_mgr;
    COLLISION_HATCH m_hatch;
};


BOOST_FIXTURE_TEST_SUITE( CollisionHatch, COLLISION_FIXTURE )


BOOST_AUTO_TEST_CASE( Overlap )
{
    PCB_TRACK* first = AddTrack( 0, 0, 10, 0, 1 );
    PCB_TRACK* second = AddTrack( 5, -5, 5, 5, 2 );

    const std::vector<COPPER_COLLISION> found = Find( second );

    BOOST_REQUIRE_EQUAL( found.size(), 1 );
    BOOST_CHECK( found[0].m_Overlap );
    BOOST_CHECK( found[0].m_ItemA == second && found[0].m_ItemB == first );
    BOOST_CHECK( found[0].m_Layers == LSET( { F_Cu } ) );

    // Two tracks of half a millimetre have a square in common
    BOOST_CHECK_CLOSE( SHAPE_POLY_SET( found[0].m_Area ).Area(), 0.25 * MM * MM, 5.0 );
    BOOST_CHECK( found[0].m_Area.Contains( Pos( 5, 0 ) ) );
    BOOST_CHECK( !found[0].m_Area.Contains( Pos( 5, 0.4 ) ) );
}


BOOST_AUTO_TEST_CASE( TooClose )
{
    AddTrack( 0, 0, 10, 0, 1 );

    // 0.1 mm between them, while it should be 0.2
    PCB_TRACK* second = AddTrack( 0, 0.6, 10, 0.6, 2 );

    const std::vector<COPPER_COLLISION> found = Find( second );

    BOOST_REQUIRE_EQUAL( found.size(), 1 );
    BOOST_CHECK( !found[0].m_Overlap );

    // A strip that is as wide as what is missing, with the gap in the middle
    BOOST_CHECK( found[0].m_Area.Contains( Pos( 5, 0.3 ) ) );
    BOOST_CHECK( found[0].m_Area.Contains( Pos( 5, 0.34 ) ) );
    BOOST_CHECK( !found[0].m_Area.Contains( Pos( 5, 0.37 ) ) );

    BOOST_CHECK( !COLLISION_HATCH_ITEM( COPPER_COLLISION( found[0] ) ).GetLines().empty() );
}


BOOST_AUTO_TEST_CASE( NoCollision )
{
    AddTrack( 0, 0, 10, 0, 1 );

    BOOST_CHECK( Find( AddTrack( 0, 0.7, 10, 0.7, 2 ) ).empty() );        // Exactly the clearance
    BOOST_CHECK( Find( AddTrack( 5, -5, 5, 0, 1 ) ).empty() );            // Same net
    BOOST_CHECK( Find( AddTrack( 5, -5, 5, 0, 2, B_Cu ) ).empty() );      // Other layer
}


BOOST_AUTO_TEST_CASE( ViasOnAllLayersAreOne )
{
    AddVia( 0, 0, 1 );

    const std::vector<COPPER_COLLISION> found = Find( AddVia( 0.8, 0, 2 ) );

    BOOST_REQUIRE_EQUAL( found.size(), 1 );
    BOOST_CHECK( found[0].m_Layers == LSET( { F_Cu, B_Cu } ) );
}


BOOST_AUTO_TEST_CASE( FollowsTheBoard )
{
    PCB_TRACK* first = AddTrack( 0, 0, 10, 0, 1 );
    BOOST_CHECK_EQUAL( Hatched(), 0 );

    PCB_TRACK* second = AddTrack( 5, -5, 5, 5, 2 );
    BOOST_CHECK_GT( m_requests, 0 );
    BOOST_CHECK_EQUAL( Hatched(), 1 );

    // Moved away, and the hatching is gone even before the new place is checked
    Modify( second, [&]() { second->Move( Pos( 20, 0 ) ); } );
    BOOST_CHECK( m_hatch.Items().empty() );
    BOOST_CHECK_EQUAL( Hatched(), 0 );

    Modify( second, [&]() { second->Move( Pos( -20, 0 ) ); } );
    BOOST_CHECK_EQUAL( Hatched(), 1 );

    // Another net
    Modify( second, [&]() { second->SetNetCode( 1 ); } );
    BOOST_CHECK_EQUAL( Hatched(), 0 );
    Modify( second, [&]() { second->SetNetCode( 2 ); } );
    BOOST_CHECK_EQUAL( Hatched(), 1 );

    // Remove the one that was not the last to change
    Remove( first );
    BOOST_CHECK( m_hatch.Items().empty() );
    BOOST_CHECK_EQUAL( Hatched(), 0 );
}


BOOST_AUTO_TEST_CASE( FollowsFootprints )
{
    FOOTPRINT* footprint = AddPad( 0, 0, 1 );
    AddTrack( 0, 0, 10, 0, 2 );
    BOOST_CHECK_EQUAL( Hatched(), 1 );

    Modify( footprint, [&]() { footprint->Move( Pos( 0, 5 ) ); } );
    BOOST_CHECK( m_hatch.Items().empty() );
    BOOST_CHECK_EQUAL( Hatched(), 0 );

    Modify( footprint, [&]() { footprint->Move( Pos( 0, -5 ) ); } );
    BOOST_CHECK_EQUAL( Hatched(), 1 );

    Remove( footprint );
    BOOST_CHECK( m_hatch.Items().empty() );
}


BOOST_AUTO_TEST_CASE( SwitchedOff )
{
    m_enabled = false;
    m_hatch.SettingsChanged();

    AddTrack( 0, 0, 10, 0, 1 );
    AddTrack( 5, -5, 5, 5, 2 );
    m_hatch.CheckAll();

    BOOST_CHECK_EQUAL( m_requests, 0 );
    BOOST_CHECK_EQUAL( Hatched(), 0 );

    // Switching it on looks for what is there already
    m_enabled = true;
    m_hatch.SettingsChanged();
    BOOST_CHECK_EQUAL( Hatched(), 1 );

    m_enabled = false;
    m_hatch.SettingsChanged();
    BOOST_CHECK( m_hatch.Items().empty() );
}


BOOST_AUTO_TEST_CASE( ZoneFills )
{
    ZONE* zone = AddFilledZone( 0, 0, 10, 10, 1 );

    // Drawing in a zone is normal: the next fill makes room for the track
    AddTrack( 2, 2, 8, 2, 2 );
    BOOST_CHECK_EQUAL( Hatched(), 0 );
    m_hatch.CheckAll();
    BOOST_CHECK_EQUAL( Hatched(), 0 );

    // This fill claims to be new, so now it is a real collision
    m_hatch.ZonesFilled( { zone } );
    BOOST_CHECK_EQUAL( Hatched(), 1 );

    // Zones of which the fills overlap, of another and of the same net
    AddFilledZone( 9, 0, 20, 10, 2 );
    AddFilledZone( 0, 9, 5, 20, 1 );
    m_hatch.ZonesFilled( { m_board.Zones().begin(), m_board.Zones().end() } );
    BOOST_CHECK_EQUAL( Hatched(), 2 );

    Remove( zone );
    BOOST_CHECK( m_hatch.Items().empty() );
}


using ITEM_PAIR = std::pair<KIID, KIID>;


static ITEM_PAIR makePair( const KIID& aA, const KIID& aB )
{
    return aA < aB ? ITEM_PAIR( aA, aB ) : ITEM_PAIR( aB, aA );
}


/// The pairs of items for which the DRC reports a clearance violation or a short.
static std::set<ITEM_PAIR> drcPairs( BOARD& aBoard )
{
    BOARD_DESIGN_SETTINGS& settings = aBoard.GetDesignSettings();
    std::set<ITEM_PAIR>    pairs;

    settings.m_DRCEngine->SetViolationHandler(
            [&]( const std::shared_ptr<DRC_ITEM>& aItem, const VECTOR2I&, int,
                 const std::function<void( PCB_MARKER* )>& )
            {
                switch( aItem->GetErrorCode() )
                {
                case DRCE_CLEARANCE:
                case DRCE_SHORTING_ITEMS:
                case DRCE_TRACKS_CROSSING:
                    // Internal clearances are about one item only
                    if( aItem->GetAuxItemID() != niluuid )
                        pairs.insert( makePair( aItem->GetMainItemID(), aItem->GetAuxItemID() ) );

                    break;

                default:
                    break;
                }
            } );

    settings.m_DRCEngine->RunTests( EDA_UNITS::MM, true, false );
    settings.m_DRCEngine->ClearViolationHandler();

    return pairs;
}


/**
 * The DRC is the reference: check the whole board, and every single item as if it was just drawn.
 *
 * Set KICAD_QA_COLLISION_BOARDS to compare and measure other boards: a list with commas of paths
 * without extension, relative to qa/data/pcbnew.
 */
BOOST_AUTO_TEST_CASE( SameAsDrc )
{
    std::vector<wxString> names = { wxT( "issue3812" ), wxT( "issue14559" ), wxT( "net_tie_drc" ),
                                    wxT( "issue5750" ), wxT( "issue5854" ), wxT( "issue22102" ),
                                    wxT( "issue11814" ), wxT( "issue24974" ), wxT( "issue26293" ) };
    wxString              other;

    if( wxGetEnv( wxT( "KICAD_QA_COLLISION_BOARDS" ), &other ) )
    {
        const wxArrayString list = wxSplit( other, ',' );
        names.assign( list.begin(), list.end() );
    }

    for( const wxString& name : names )
    {
        SETTINGS_MANAGER       manager;
        std::unique_ptr<BOARD> board;

        KI_TEST::LoadBoard( manager, name, board );
        BOOST_REQUIRE( board );

        // Only what this is about, or the test takes too long
        for( int code = DRCE_FIRST; code <= DRCE_LAST; ++code )
            board->GetDesignSettings().m_DRCSeverities[code] = RPT_SEVERITY_IGNORE;

        for( int code : { DRCE_CLEARANCE, DRCE_SHORTING_ITEMS, DRCE_TRACKS_CROSSING } )
            board->GetDesignSettings().m_DRCSeverities[code] = RPT_SEVERITY_ERROR;

        auto trustAll =
                []( const ZONE* )
                {
                    return true;
                };

        PROF_TIMER allTimer;
        const std::vector<COPPER_COLLISION> collisions = COPPER_COLLISIONS::FindAll( *board, trustAll );
        allTimer.Stop();

        std::set<ITEM_PAIR> found;
        std::set<ITEM_PAIR> foundWithoutZones;

        for( const COPPER_COLLISION& collision : collisions )
        {
            const ITEM_PAIR pair = makePair( collision.m_ItemA->m_Uuid, collision.m_ItemB->m_Uuid );

            BOOST_CHECK_MESSAGE( !collision.m_Area.IsEmpty(), "nothing to hatch" );
            found.insert( pair );

            auto isFill =
                    []( const BOARD_ITEM* aItem )
                    {
                        return aItem->Type() == PCB_ZONE_T
                               && !static_cast<const ZONE*>( aItem )->IsTeardropArea();
                    };

            if( !isFill( collision.m_ItemA ) && !isFill( collision.m_ItemB ) )
                foundWithoutZones.insert( pair );
        }

        // Track by track
        std::set<ITEM_PAIR> foundOneByOne;
        double              slowest = 0.0;
        double              total = 0.0;
        size_t              count = 0;
        const size_t        step = std::max<size_t>( board->Tracks().size() / 200, 1 );

        for( size_t i = 0; i < board->Tracks().size(); i += step )
        {
            PCB_TRACK* track = board->Tracks()[i];

            // A commit clears the caches of the board
            board->IncrementTimeStamp();

            PROF_TIMER timer;

            for( const COPPER_COLLISION& collision : COPPER_COLLISIONS::Find( *board, { track } ) )
                foundOneByOne.insert( makePair( collision.m_ItemA->m_Uuid, collision.m_ItemB->m_Uuid ) );

            timer.Stop();
            slowest = std::max( slowest, timer.msecs() );
            total += timer.msecs();
            count++;
        }

        for( const ITEM_PAIR& pair : foundOneByOne )
            BOOST_CHECK( foundWithoutZones.contains( pair ) );

        const std::set<ITEM_PAIR> expected = drcPairs( *board );
        int                       missed = 0;
        int                       extra = 0;

        auto describe =
                [&]( const ITEM_PAIR& aPair )
                {
                    std::string text;

                    for( const KIID& id : { aPair.first, aPair.second } )
                    {
                        const BOARD_ITEM* item = board->ResolveItem( id, true );
                        text += ( item ? item->GetClass().ToStdString() : std::string( "?" ) ) + " "
                                + id.AsString().ToStdString() + " ";
                    }

                    return text;
                };

        for( const ITEM_PAIR& pair : expected )
        {
            if( !found.contains( pair ) && ++missed <= 5 )
                BOOST_TEST_MESSAGE( "  missed " << describe( pair ) );
        }

        for( const ITEM_PAIR& pair : found )
        {
            if( !expected.contains( pair ) && ++extra <= 5 )
                BOOST_TEST_MESSAGE( "  extra " << describe( pair ) );
        }

        BOOST_TEST_MESSAGE( name << ": " << board->Tracks().size() << " tracks, DRC " << expected.size()
                            << " pairs, found " << found.size() << ", missed " << missed << ", extra "
                            << extra << "; entire board " << allTimer.msecs() << " ms, one track "
                            << ( count ? total / count : 0.0 ) << " ms, at most " << slowest << " ms" );

        if( other.IsEmpty() )
        {
            BOOST_CHECK_EQUAL( missed, 0 );
            BOOST_CHECK_EQUAL( extra, 0 );
        }

        board->SetProject( nullptr );
    }
}


BOOST_AUTO_TEST_SUITE_END()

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

#include <algorithm>
#include <memory>

#include <board.h>
#include <board_commit.h>
#include <connectivity/connectivity_data.h>
#include <core/kicad_algo.h>
#include <footprint.h>
#include <netinfo.h>
#include <pad.h>
#include <pcb_generator.h>
#include <pcb_shape.h>
#include <pcb_track.h>
#include <generators/pcb_tuning_pattern.h>
#include <ratsnest/ratsnest_data.h>
#include <tool/tool_manager.h>
#include <tools/ripup_tool.h>
#include <zone.h>


static constexpr int MM = 1000000;


/**
 * A board on which the ripup steps are really executed, through BOARD_COMMIT.  All coordinates
 * are in millimetres.
 */
struct RIPUP_FIXTURE
{
    RIPUP_FIXTURE()
    {
        m_mgr.SetEnvironment( &m_board, nullptr, nullptr, nullptr, nullptr );

        m_board.Add( new NETINFO_ITEM( &m_board, wxT( "N1" ), 1 ) );
        m_board.Add( new NETINFO_ITEM( &m_board, wxT( "N2" ), 2 ) );
    }

    PAD* AddPad( double aX, double aY, int aNet = 1, double aSize = 1.0 )
    {
        FOOTPRINT* fp = new FOOTPRINT( &m_board );
        PAD*       pad = new PAD( fp );

        pad->SetSize( PADSTACK::ALL_LAYERS, VECTOR2I( aSize * MM, aSize * MM ) );
        pad->SetAttribute( PAD_ATTRIB::SMD );
        pad->SetLayerSet( PAD::SMDMask() );
        fp->Add( pad );
        fp->SetPosition( Pos( aX, aY ) );
        m_board.Add( fp );
        pad->SetNetCode( aNet );

        return pad;
    }

    PCB_TRACK* AddTrack( double aX1, double aY1, double aX2, double aY2, int aNet = 1,
                         PCB_LAYER_ID aLayer = F_Cu )
    {
        PCB_TRACK* track = new PCB_TRACK( &m_board );

        track->SetStart( Pos( aX1, aY1 ) );
        track->SetEnd( Pos( aX2, aY2 ) );
        track->SetWidth( MM / 5 );
        track->SetLayer( aLayer );
        m_board.Add( track );
        track->SetNetCode( aNet );

        return track;
    }

    PCB_VIA* AddVia( double aX, double aY, int aNet = 1 )
    {
        PCB_VIA* via = new PCB_VIA( &m_board );

        via->SetPosition( Pos( aX, aY ) );
        via->SetWidth( PADSTACK::ALL_LAYERS, 6 * MM / 10 );
        via->SetDrill( 3 * MM / 10 );
        via->SetLayerPair( F_Cu, B_Cu );
        m_board.Add( via );
        via->SetNetCode( aNet );

        return via;
    }

    void Build() { m_board.BuildConnectivity(); }

    static VECTOR2I Pos( double aX, double aY )
    {
        return VECTOR2I( KiROUND( aX * MM ), KiROUND( aY * MM ) );
    }

    RIPUP_ESCALATION Click( BOARD_ITEM* aItem, bool aThroughVias = false )
    {
        return RIPUP_ESCALATION( &m_board, m_filter, { aItem }, RIPUP_TOOL::NetCodes( { aItem } ),
                                 aItem->GetPosition(), aThroughVias );
    }

    /// Everything a double click on \a aItem removes, according to the preview while hovering.
    std::set<BOARD_ITEM*> Hover( BOARD_ITEM* aItem, bool aThroughVias = false )
    {
        // Without the later stages, like the tool does
        const RIPUP_PREVIEW preview =
                RIPUP_ESCALATION( &m_board, m_filter, { aItem }, RIPUP_TOOL::NetCodes( { aItem } ),
                                  aItem->GetPosition(), aThroughVias, RIPUP_STAGE::JUNCTION )
                        .Preview();

        BOOST_CHECK_EQUAL( preview.m_Click.m_Items.size(), 1 );

        std::set<BOARD_ITEM*> items = AsSet( preview.m_Click );
        items.merge( AsSet( preview.m_DoubleClick ) );
        return items;
    }

    std::set<BOARD_ITEM*> Junction( BOARD_ITEM* aSeed, bool aThroughVias )
    {
        return RIPUP_TOOL::CollectConnected( &m_board, m_filter, { aSeed }, RIPUP_STAGE::JUNCTION,
                                             aThroughVias );
    }

    static std::set<BOARD_ITEM*> AsSet( const RIPUP_STEP& aStep )
    {
        return std::set<BOARD_ITEM*>( aStep.m_Items.begin(), aStep.m_Items.end() );
    }

    std::optional<RIPUP_AIRWIRE> FindAirwire( double aX, double aY,
                                              const RIPUP_RATSNEST_VIEW& aView = {} )
    {
        return RIPUP_TOOL::FindAirwire( *m_board.GetConnectivity(), aView, Pos( aX, aY ), MM / 10 );
    }

    RIPUP_ESCALATION ClickAirwire( const RIPUP_AIRWIRE& aAirwire )
    {
        return RIPUP_ESCALATION( &m_board, m_filter,
                                 RIPUP_TOOL::AirwireSeeds( &m_board, m_filter, aAirwire ),
                                 { aAirwire.m_NetCode }, VECTOR2D() );
    }

    /// Execute the next step like the tool does.
    RIPUP_STEP Step( RIPUP_ESCALATION& aEscalation )
    {
        return Execute( aEscalation, aEscalation.NextStep() );
    }

    /// Execute both halves of a double click, and check that the preview announced them.
    void DoubleClick( RIPUP_ESCALATION& aEscalation )
    {
        const RIPUP_PREVIEW         preview = aEscalation.Preview();
        const std::set<BOARD_ITEM*> bright = AsSet( preview.m_Click );
        const std::set<BOARD_ITEM*> weak = AsSet( preview.m_DoubleClick );

        BOOST_CHECK( AsSet( Step( aEscalation ) ) == bright );
        BOOST_CHECK( AsSet( Execute( aEscalation, aEscalation.DoubleClickStep() ) ) == weak );
    }

    RIPUP_STEP Execute( RIPUP_ESCALATION& aEscalation, const RIPUP_STEP& aStep )
    {
        if( !aStep.m_Items.empty() )
        {
            BOARD_COMMIT commit( &m_mgr, true, false );
            RIPUP_TOOL::StageRemoval( commit, aStep.m_Items );
            commit.Push( wxT( "Ripup" ) );
            aEscalation.Advance( aStep );
        }

        return aStep;
    }

    bool OnBoard( const BOARD_ITEM* aItem ) const
    {
        return alg::contains( m_board.Tracks(), aItem );
    }

    /// Check that exactly these tracks and vias are left on the board.
    void CheckLeft( const std::set<const BOARD_ITEM*>& aExpected ) const
    {
        BOOST_CHECK_EQUAL( m_board.Tracks().size(), aExpected.size() );

        for( const BOARD_ITEM* item : aExpected )
            BOOST_CHECK( OnBoard( item ) );
    }

    BOARD        m_board;
    TOOL_MANAGER m_mgr;
    RIPUP_FILTER m_filter;
};


BOOST_TEST_DONT_PRINT_LOG_VALUE( RIPUP_STAGE )


BOOST_FIXTURE_TEST_SUITE( RipupTool, RIPUP_FIXTURE )


/*
 *  P1 --a-- --b-- --c-- J --d-- --e-- P2        P4 --h-- P5   (same net, not connected)
 *                       |
 *                       f
 *                       g
 *                       P3
 */
BOOST_AUTO_TEST_CASE( AllStages )
{
    PAD*       p1 = AddPad( 0, 0 );
    PAD*       p2 = AddPad( 25, 0 );
    PAD*       p3 = AddPad( 15, 10 );
    AddPad( 40, 0 );
    AddPad( 50, 0 );
    PCB_TRACK* a = AddTrack( 0, 0, 5, 0 );
    PCB_TRACK* b = AddTrack( 5, 0, 10, 0 );
    PCB_TRACK* c = AddTrack( 10, 0, 15, 0 );
    PCB_TRACK* d = AddTrack( 15, 0, 20, 0 );
    PCB_TRACK* e = AddTrack( 20, 0, 25, 0 );
    PCB_TRACK* f = AddTrack( 15, 0, 15, 5 );
    PCB_TRACK* g = AddTrack( 15, 5, 15, 10 );
    PCB_TRACK* h = AddTrack( 40, 0, 50, 0 );
    PCB_TRACK* other = AddTrack( 0, 20, 50, 20, 2 );
    Build();

    RIPUP_ESCALATION escalation = Click( b );

    BOOST_CHECK( Step( escalation ).m_Stage == RIPUP_STAGE::SEGMENT );
    CheckLeft( { a, c, d, e, f, g, h, other } );

    BOOST_CHECK( Step( escalation ).m_Stage == RIPUP_STAGE::JUNCTION );
    CheckLeft( { d, e, f, g, h, other } );

    BOOST_CHECK( Step( escalation ).m_Stage == RIPUP_STAGE::PAD );
    CheckLeft( { h, other } );

    BOOST_CHECK( Step( escalation ).m_Stage == RIPUP_STAGE::NET );
    CheckLeft( { other } );

    BOOST_CHECK( Step( escalation ).m_Stage == RIPUP_STAGE::DONE );
    CheckLeft( { other } );

    BOOST_CHECK_EQUAL( m_board.Footprints().size(), 5 );
    BOOST_CHECK_EQUAL( p1->GetNetCode() + p2->GetNetCode() + p3->GetNetCode(), 3 );
}


// The routing between two pads stops there, also if another track leaves from the same pad.
BOOST_AUTO_TEST_CASE( PadsSeparateRouting )
{
    AddPad( 0, 0 );
    AddPad( 10, 0 );
    AddPad( 20, 0 );
    PCB_TRACK* a = AddTrack( 0, 0, 5, 0 );
    PCB_TRACK* b = AddTrack( 5, 0, 10, 0 );
    PCB_TRACK* c = AddTrack( 10, 0, 20, 0 );
    Build();

    // The junction and pad stages are the same here, so there is no click without effect
    RIPUP_ESCALATION escalation = Click( a );
    Step( escalation );
    CheckLeft( { b, c } );
    BOOST_CHECK( Step( escalation ).m_Stage == RIPUP_STAGE::JUNCTION );
    CheckLeft( { c } );
    BOOST_CHECK( Step( escalation ).m_Stage == RIPUP_STAGE::NET );
    CheckLeft( {} );
}


// A joint inside the pad must not leave a stub behind.
BOOST_AUTO_TEST_CASE( StubInsidePad )
{
    AddPad( 0, 0, 1, 4.0 );
    AddPad( 20, 0 );
    AddTrack( 0, 0, 1, 1 );
    AddTrack( 1, 1, 10, 1 );
    PCB_TRACK* clicked = AddTrack( 10, 1, 20, 0 );
    Build();

    RIPUP_ESCALATION escalation = Click( clicked );
    Step( escalation );
    BOOST_CHECK( Step( escalation ).m_Stage == RIPUP_STAGE::JUNCTION );
    CheckLeft( {} );
}


// The branch ends halfway on a track that has not been split.
BOOST_AUTO_TEST_CASE( TJunctionWithoutSplit )
{
    PCB_TRACK* left = AddTrack( 0, 0, 5, 0 );
    PCB_TRACK* through = AddTrack( 5, 0, 15, 0 );
    PCB_TRACK* right = AddTrack( 15, 0, 20, 0 );
    PCB_TRACK* branch = AddTrack( 10, 0, 10, 5 );
    PCB_TRACK* branch2 = AddTrack( 10, 5, 10, 10 );
    Build();

    RIPUP_ESCALATION escalation = Click( branch2 );
    Step( escalation );
    CheckLeft( { left, through, right, branch } );
    BOOST_CHECK( Step( escalation ).m_Stage == RIPUP_STAGE::JUNCTION );
    CheckLeft( { left, through, right } );
    BOOST_CHECK( Step( escalation ).m_Stage == RIPUP_STAGE::PAD );
    CheckLeft( {} );
}


BOOST_AUTO_TEST_CASE( Vias )
{
    AddPad( 0, 0 );
    PCB_TRACK* a = AddTrack( 0, 0, 5, 0 );
    PCB_TRACK* b = AddTrack( 5, 0, 10, 0 );
    PCB_VIA*   via = AddVia( 10, 0 );
    PCB_TRACK* c = AddTrack( 10, 0, 15, 0, 1, B_Cu );
    PCB_TRACK* d = AddTrack( 15, 0, 20, 0, 1, B_Cu );
    PCB_TRACK* e = AddTrack( 20, 0, 25, 5, 1, B_Cu );
    PCB_TRACK* f = AddTrack( 20, 0, 25, -5, 1, B_Cu );
    Build();

    // A via ends the junction stage, and stays
    RIPUP_ESCALATION fromTrack = Click( a );
    std::set<BOARD_ITEM*> junction = RIPUP_TOOL::CollectConnected( &m_board, m_filter, { a },
                                                                   RIPUP_STAGE::JUNCTION );
    BOOST_CHECK( ( junction == std::set<BOARD_ITEM*>{ a, b } ) );

    std::set<BOARD_ITEM*> toPad = RIPUP_TOOL::CollectConnected( &m_board, m_filter, { a },
                                                                RIPUP_STAGE::PAD );
    BOOST_CHECK( ( toPad == std::set<BOARD_ITEM*>{ a, b, via, c, d, e, f } ) );

    // Clicking the via itself removes only the via, then the tracks on both layers
    RIPUP_ESCALATION fromVia = Click( via );
    Step( fromVia );
    CheckLeft( { a, b, c, d, e, f } );
    BOOST_CHECK( Step( fromVia ).m_Stage == RIPUP_STAGE::JUNCTION );
    CheckLeft( { e, f } );
    BOOST_CHECK( Step( fromVia ).m_Stage == RIPUP_STAGE::PAD );
    CheckLeft( {} );
}


// The SMD pad is on the front, so routing on the back continues through a via in that pad.
BOOST_AUTO_TEST_CASE( ViaInPad )
{
    AddPad( 0, 0 );
    PCB_VIA*   via = AddVia( 0, 0 );
    PCB_TRACK* back = AddTrack( 0, 0, 5, 0, 1, B_Cu );
    PCB_TRACK* back2 = AddTrack( 0, 0, -5, 0, 1, B_Cu );
    PCB_TRACK* front = AddTrack( 0, 0, 0, 5 );
    Build();

    std::set<BOARD_ITEM*> toPad = RIPUP_TOOL::CollectConnected( &m_board, m_filter, { back },
                                                                RIPUP_STAGE::PAD );
    BOOST_CHECK( ( toPad == std::set<BOARD_ITEM*>{ back, back2, via } ) );
    BOOST_CHECK( OnBoard( front ) );
}


BOOST_AUTO_TEST_CASE( LockedItems )
{
    PCB_TRACK* a = AddTrack( 0, 0, 5, 0 );
    PCB_TRACK* b = AddTrack( 5, 0, 10, 0 );
    PCB_TRACK* c = AddTrack( 10, 0, 15, 0 );
    b->SetLocked( true );
    Build();

    // Clicking something locked must not start on its neighbours
    RIPUP_ESCALATION onLocked = Click( b );
    RIPUP_STEP       step = onLocked.NextStep();
    BOOST_CHECK( step.m_Items.empty() );
    BOOST_CHECK_EQUAL( step.m_LockedCount, 1 );

    // Going past a locked item removes what is behind it, and reports the locked one
    RIPUP_ESCALATION escalation = Click( a );
    Step( escalation );
    step = Step( escalation );
    BOOST_CHECK( step.m_Stage == RIPUP_STAGE::JUNCTION );
    BOOST_CHECK_EQUAL( step.m_LockedCount, 1 );
    CheckLeft( { b } );
    BOOST_CHECK( !OnBoard( c ) );
}


BOOST_AUTO_TEST_CASE( NoNetIsNotOneNet )
{
    PCB_TRACK* a = AddTrack( 0, 0, 5, 0, 0 );
    PCB_TRACK* elsewhere = AddTrack( 0, 10, 5, 10, 0 );
    Build();

    RIPUP_ESCALATION escalation = Click( a );
    Step( escalation );
    BOOST_CHECK( Step( escalation ).m_Items.empty() );
    CheckLeft( { elsewhere } );
}


/*
 * Tracks drawn on a board without a schematic have no net, but they do have junctions.
 *
 *   --a-- --b-- --c-- --d-- T   (T is halfway on the through track)
 */
BOOST_AUTO_TEST_CASE( JunctionWithoutNet )
{
    PCB_TRACK* through = AddTrack( 40, 20, 10, -10, 0 );
    AddTrack( 0, 0, 0, 5, 0 );
    AddTrack( 0, 5, 5, 10, 0 );
    PCB_TRACK* clicked = AddTrack( 5, 10, 15, 10, 0 );
    AddTrack( 15, 10, 22.5, 2.5, 0 );
    Build();

    RIPUP_ESCALATION escalation = Click( clicked );

    BOOST_CHECK( Step( escalation ).m_Stage == RIPUP_STAGE::SEGMENT );
    BOOST_CHECK( Step( escalation ).m_Stage == RIPUP_STAGE::JUNCTION );
    CheckLeft( { through } );
}


/// The same, but drawn one by one, so that connectivity is updated instead of built.
BOOST_AUTO_TEST_CASE( JunctionWithoutNetDrawnLater )
{
    Build();

    auto draw =
            [&]( double aX1, double aY1, double aX2, double aY2 )
            {
                PCB_TRACK* track = new PCB_TRACK( &m_board );
                track->SetStart( Pos( aX1, aY1 ) );
                track->SetEnd( Pos( aX2, aY2 ) );
                track->SetWidth( MM / 5 );
                track->SetLayer( F_Cu );

                BOARD_COMMIT commit( &m_mgr, true, false );
                commit.Add( track );
                commit.Push( wxT( "Draw" ) );
                return track;
            };

    PCB_TRACK* through = draw( 40, 20, 10, -10 );
    draw( 0, 0, 0, 5 );
    draw( 0, 5, 5, 10 );
    PCB_TRACK* clicked = draw( 5, 10, 15, 10 );
    draw( 15, 10, 22.5, 2.5 );

    RIPUP_ESCALATION escalation = Click( clicked );

    BOOST_CHECK( Step( escalation ).m_Stage == RIPUP_STAGE::SEGMENT );
    BOOST_CHECK( Step( escalation ).m_Stage == RIPUP_STAGE::JUNCTION );
    CheckLeft( { through } );
}


// Zones and graphics on the same net are never touched.
BOOST_AUTO_TEST_CASE( KeepsZonesAndGraphics )
{
    AddTrack( 0, 0, 5, 0 );
    PCB_TRACK* b = AddTrack( 10, 0, 15, 0 );

    PCB_SHAPE* shape = new PCB_SHAPE( &m_board, SHAPE_T::SEGMENT );
    shape->SetStart( Pos( 5, 0 ) );
    shape->SetEnd( Pos( 10, 0 ) );
    shape->SetWidth( MM / 5 );
    shape->SetLayer( F_Cu );
    m_board.Add( shape );
    shape->SetNetCode( 1 );

    ZONE* zone = new ZONE( &m_board );
    zone->SetLayer( B_Cu );
    zone->AppendCorner( Pos( -5, -5 ), -1 );
    zone->AppendCorner( Pos( 20, -5 ), -1 );
    zone->AppendCorner( Pos( 20, 5 ), -1 );
    m_board.Add( zone );
    zone->SetNetCode( 1 );
    Build();

    RIPUP_ESCALATION escalation = Click( b );

    while( !Step( escalation ).m_Items.empty() )
    {
    }

    CheckLeft( {} );
    BOOST_CHECK_EQUAL( m_board.Drawings().size(), 1 );
    BOOST_CHECK_EQUAL( m_board.Zones().size(), 1 );
}


BOOST_AUTO_TEST_CASE( TuningPatternAsAWhole )
{
    PCB_TRACK* before = AddTrack( 0, 0, 5, 0 );
    PCB_TRACK* m1 = AddTrack( 5, 0, 5, 3 );
    PCB_TRACK* m2 = AddTrack( 5, 3, 7, 3 );
    PCB_TRACK* m3 = AddTrack( 7, 3, 7, 0 );
    PCB_TRACK* after = AddTrack( 7, 0, 12, 0 );

    PCB_TUNING_PATTERN* pattern = new PCB_TUNING_PATTERN( &m_board, F_Cu );

    for( PCB_TRACK* track : { m1, m2, m3 } )
        pattern->AddItem( track );

    m_board.Add( pattern );
    Build();

    BOOST_CHECK_EQUAL( RIPUP_TOOL::RipupUnit( m2 ), pattern );

    // Reaching the pattern takes all of it, and continues on the other side
    std::set<BOARD_ITEM*> junction = RIPUP_TOOL::CollectConnected( &m_board, m_filter, { before },
                                                                   RIPUP_STAGE::JUNCTION );
    BOOST_CHECK( ( junction == std::set<BOARD_ITEM*>{ before, pattern, after } ) );

    // One locked meander protects the whole pattern
    m2->SetLocked( true );
    BOOST_CHECK( Click( pattern ).NextStep().m_Items.empty() );
    m2->SetLocked( false );

    RIPUP_ESCALATION escalation = Click( pattern );
    Step( escalation );
    CheckLeft( { before, after } );
    BOOST_CHECK( m_board.Generators().empty() );
    Step( escalation );
    CheckLeft( {} );
}


BOOST_AUTO_TEST_CASE( FilterAndGroups )
{
    PCB_TRACK* a = AddTrack( 0, 0, 5, 0 );
    PCB_TRACK* b = AddTrack( 5, 0, 10, 0 );
    PCB_TRACK* c = AddTrack( 10, 0, 15, 0 );
    Build();

    // Out of scope: kept, but followed
    m_filter.m_InScope = [&]( BOARD_ITEM* aItem ) { return aItem != b; };
    std::set<BOARD_ITEM*> found = RIPUP_TOOL::CollectConnected( &m_board, m_filter, { a },
                                                                RIPUP_STAGE::PAD );
    BOOST_CHECK( ( found == std::set<BOARD_ITEM*>{ a, c } ) );

    // Rejected by the selection filter: not followed either
    m_filter.m_InScope = nullptr;
    m_filter.m_PassesFilter = [&]( BOARD_ITEM* aItem ) { return aItem != b; };
    found = RIPUP_TOOL::CollectConnected( &m_board, m_filter, { a }, RIPUP_STAGE::PAD );
    BOOST_CHECK( ( found == std::set<BOARD_ITEM*>{ a } ) );
    BOOST_CHECK( ( RIPUP_TOOL::CollectNets( &m_board, m_filter, { 1 } )
                   == std::set<BOARD_ITEM*>{ a, c } ) );
}


BOOST_AUTO_TEST_CASE( AirwireEscalation )
{
    // Two routed stubs with a gap between x = 10 and x = 20
    AddPad( 0, 0 );
    AddPad( 30, 0 );
    AddPad( 0, 10 );
    PCB_TRACK* a = AddTrack( 0, 0, 5, 0 );
    PCB_TRACK* b = AddTrack( 5, 0, 10, 0 );
    PCB_TRACK* c = AddTrack( 20, 0, 25, 0 );
    PCB_TRACK* d = AddTrack( 25, 0, 30, 0 );
    PCB_TRACK* far = AddTrack( -50, 0, -60, 0 );
    Build();

    std::optional<RIPUP_AIRWIRE> airwire = FindAirwire( 15, 0 );
    BOOST_REQUIRE( airwire );
    BOOST_CHECK_EQUAL( airwire->m_NetCode, 1 );

    RIPUP_ESCALATION escalation = ClickAirwire( *airwire );
    BOOST_CHECK( Step( escalation ).m_Stage == RIPUP_STAGE::SEGMENT );
    CheckLeft( { a, d, far } );
    BOOST_CHECK( Step( escalation ).m_Stage == RIPUP_STAGE::JUNCTION );
    CheckLeft( { far } );
    BOOST_CHECK( Step( escalation ).m_Stage == RIPUP_STAGE::NET );
    CheckLeft( {} );
    BOOST_CHECK( !OnBoard( b ) && !OnBoard( c ) );
}


BOOST_AUTO_TEST_CASE( AirwireAtPads )
{
    AddPad( 0, 0 );
    AddPad( 10, 0 );
    PCB_TRACK* elsewhere = AddTrack( 0, 50, 5, 50 );
    Build();

    // Bare pads: nothing happens, although the net does have routing elsewhere
    std::optional<RIPUP_AIRWIRE> airwire = FindAirwire( 5, 0 );
    BOOST_REQUIRE( airwire );
    RIPUP_STEP step = ClickAirwire( *airwire ).NextStep();
    BOOST_CHECK( step.m_Items.empty() );
    BOOST_CHECK_EQUAL( step.m_LockedCount, 0 );

    // With a track on one of the pads that track goes
    PCB_TRACK* track = AddTrack( 0, 0, -5, 0 );
    Build();
    airwire = FindAirwire( 5, 0 );
    BOOST_REQUIRE( airwire );
    RIPUP_ESCALATION escalation = ClickAirwire( *airwire );
    step = Step( escalation );
    BOOST_REQUIRE_EQUAL( step.m_Items.size(), 1 );
    BOOST_CHECK_EQUAL( step.m_Items[0], track );
    CheckLeft( { elsewhere } );
}


BOOST_AUTO_TEST_CASE( AirwireHitTest )
{
    PAD* left = AddPad( 0, 0 );
    AddPad( 10, 0 );
    Build();

    // The tolerance of the fixture is 0.1 mm
    BOOST_CHECK( FindAirwire( 5, 0.09 ) );
    BOOST_CHECK( !FindAirwire( 5, 0.11 ) );
    BOOST_CHECK( !FindAirwire( 10.2, 0 ) );

    // A curved airwire bows away from the straight line
    RIPUP_RATSNEST_VIEW curved;
    curved.m_Curved = true;
    BOOST_CHECK( !FindAirwire( 5, 0, curved ) );
    BOOST_CHECK( FindAirwire( 5, 0.75, curved ) || FindAirwire( 5, -0.75, curved ) );

    RIPUP_RATSNEST_VIEW hidden;
    hidden.m_HiddenNets = { 1 };
    BOOST_CHECK( !FindAirwire( 5, 0, hidden ) );

    RIPUP_RATSNEST_VIEW layers;
    layers.m_OnlyVisibleLayers = true;
    layers.m_VisibleLayers = LSET( { B_Cu } );
    BOOST_CHECK( !FindAirwire( 5, 0, layers ) );
    layers.m_VisibleLayers = LSET( { F_Cu } );
    BOOST_CHECK( FindAirwire( 5, 0, layers ) );

    left->SetLocalRatsnestVisible( false );
    BOOST_CHECK( !FindAirwire( 5, 0 ) );

    RIPUP_RATSNEST_VIEW noGlobal;
    noGlobal.m_ShowGlobal = false;
    BOOST_CHECK( FindAirwire( 5, 0, noGlobal ) );

    left->SetLocalRatsnestVisible( true );

    for( CN_EDGE& edge : m_board.GetConnectivity()->GetRatsnestForNet( 1 )->GetEdges() )
        edge.SetVisible( false );

    BOOST_CHECK( !FindAirwire( 5, 0 ) );
}


BOOST_AUTO_TEST_CASE( SameSpotRule )
{
    PCB_TRACK* a = AddTrack( 0, 0, 5, 0 );
    PCB_TRACK* b = AddTrack( 5, 0, 10, 0 );
    PCB_TRACK* other = AddTrack( 0, 1, 10, 1, 2 );
    Build();

    // One pixel is 1000 units, so the copper of a ends at y = 100 and the zone at y = 120
    RIPUP_ESCALATION escalation( &m_board, m_filter, { a }, { 1 }, VECTOR2D( 0, 0 ) );

    BOOST_CHECK( escalation.IsSameSpot( VECTOR2D( 9000, 0 ), 1000, nullptr ) );
    BOOST_CHECK( escalation.IsSameSpot( VECTOR2D( 9000, 0 ), 1000, b ) );
    BOOST_CHECK( escalation.IsSameSpot( VECTOR2D( 3000, 0 ), 1000, other ) );
    BOOST_CHECK( !escalation.IsSameSpot( VECTOR2D( 5000, 0 ), 1000, other ) );

    // Anywhere along the segment, also when it is gone
    Step( escalation );
    BOOST_CHECK( !OnBoard( a ) );
    BOOST_CHECK( escalation.IsSameSpot( Pos( 2.5, 0 ), 1000, nullptr ) );
    BOOST_CHECK( escalation.IsSameSpot( Pos( 4.9, 0 ), 1000, nullptr ) );
    BOOST_CHECK( escalation.IsSameSpot( Pos( 4.9, 0.119 ), 1000, nullptr ) );
    BOOST_CHECK( escalation.IsSameSpot( Pos( 4.9, 0 ), 1000, b ) );
    BOOST_CHECK( !escalation.IsSameSpot( Pos( 4.9, 0 ), 1000, other ) );

    // Beside it and beyond its ends
    BOOST_CHECK( !escalation.IsSameSpot( Pos( 2.5, 0.122 ), 1000, nullptr ) );
    BOOST_CHECK( escalation.HasLeftSpot( Pos( 2.5, 0.122 ), 1000 ) );
    BOOST_CHECK( !escalation.HasLeftSpot( Pos( 2.5, 0.122 ), 2000 ) );
    BOOST_CHECK( !escalation.HasLeftSpot( Pos( 5.119, 0 ), 1000 ) );
    BOOST_CHECK( escalation.HasLeftSpot( Pos( 5.122, 0 ), 1000 ) );
}


BOOST_AUTO_TEST_CASE( SameSpotArcAndVia )
{
    PCB_ARC* arc = new PCB_ARC( &m_board );
    arc->SetStart( Pos( -5, 0 ) );
    arc->SetMid( Pos( 0, -5 ) );
    arc->SetEnd( Pos( 5, 0 ) );
    arc->SetWidth( MM / 5 );
    arc->SetLayer( F_Cu );
    m_board.Add( arc );
    PCB_VIA* via = AddVia( 20, 0 );
    Build();

    RIPUP_ESCALATION onArc( &m_board, m_filter, { arc }, {}, Pos( -5, 0 ) );
    BOOST_CHECK( !onArc.HasLeftSpot( Pos( 0, -5.1 ), 1000 ) );
    BOOST_CHECK( onArc.HasLeftSpot( Pos( 0, 0 ), 1000 ) );

    RIPUP_ESCALATION onVia( &m_board, m_filter, { via }, {}, Pos( 20, 0 ) );
    BOOST_CHECK( !onVia.HasLeftSpot( Pos( 20.319, 0 ), 1000 ) );
    BOOST_CHECK( onVia.HasLeftSpot( Pos( 20.322, 0 ), 1000 ) );
}


BOOST_AUTO_TEST_CASE( SameSpotAirwire )
{
    AddPad( 0, 0 );
    AddPad( 30, 0 );
    PCB_TRACK* a = AddTrack( 0, 0, 10, 0 );
    PCB_TRACK* b = AddTrack( 20, 0, 30, 0 );
    Build();

    std::optional<RIPUP_AIRWIRE> airwire = FindAirwire( 15, 0 );
    BOOST_REQUIRE( airwire );

    RIPUP_ESCALATION escalation = ClickAirwire( *airwire );
    escalation.SetAirwire( *airwire );
    BOOST_CHECK( ( AsSet( Step( escalation ) ) == std::set<BOARD_ITEM*>{ a, b } ) );

    // The airwire itself, and the copper at both of its ends
    BOOST_CHECK( !escalation.HasLeftSpot( Pos( 15, 0.019 ), 1000 ) );
    BOOST_CHECK( !escalation.HasLeftSpot( Pos( 2, 0.1 ), 1000 ) );
    BOOST_CHECK( !escalation.HasLeftSpot( Pos( 28, 0.1 ), 1000 ) );
    BOOST_CHECK( escalation.HasLeftSpot( Pos( 15, 0.021 ), 1000 ) );
    BOOST_CHECK( escalation.HasLeftSpot( Pos( 2, 0.2 ), 1000 ) );
}


BOOST_AUTO_TEST_CASE( DirectHit )
{
    PCB_TRACK* track = AddTrack( 0, 0, 10, 0 );

    BOOST_CHECK( RIPUP_TOOL::IsOnCopper( track, Pos( 5, 0.05 ), 0 ) );
    BOOST_CHECK( RIPUP_TOOL::IsOnCopper( track, Pos( 5, 0.11 ), 20000 ) );
    BOOST_CHECK( !RIPUP_TOOL::IsOnCopper( track, Pos( 5, 0.13 ), 20000 ) );
}


/*
 *  P1 --a-- --b-- --c-- J --d-- P2
 *                       e
 *                       P3
 */
BOOST_AUTO_TEST_CASE( PreviewIsWhatIsRemoved )
{
    AddPad( 0, 0 );
    AddPad( 25, 0 );
    AddPad( 15, 10 );
    PCB_TRACK* a = AddTrack( 0, 0, 5, 0 );
    PCB_TRACK* b = AddTrack( 5, 0, 10, 0 );
    PCB_TRACK* c = AddTrack( 10, 0, 15, 0 );
    PCB_TRACK* d = AddTrack( 15, 0, 25, 0 );
    PCB_TRACK* e = AddTrack( 15, 0, 15, 10 );
    PCB_TRACK* elsewhere = AddTrack( 0, 50, 5, 50 );
    Build();

    BOOST_CHECK( ( Hover( b ) == std::set<BOARD_ITEM*>{ a, b, c } ) );

    // Two separate clicks and then a double click, which is not limited because it continues
    RIPUP_ESCALATION escalation = Click( b );
    Step( escalation );

    RIPUP_PREVIEW preview = escalation.Preview();
    BOOST_CHECK( ( AsSet( preview.m_Click ) == std::set<BOARD_ITEM*>{ a, c } ) );
    BOOST_CHECK( ( AsSet( preview.m_DoubleClick ) == std::set<BOARD_ITEM*>{ d, e } ) );

    DoubleClick( escalation );
    CheckLeft( { elsewhere } );

    preview = escalation.Preview();
    BOOST_CHECK( ( AsSet( preview.m_Click ) == std::set<BOARD_ITEM*>{ elsewhere } ) );
    BOOST_CHECK( preview.m_DoubleClick.m_Items.empty() );

    Step( escalation );
    CheckLeft( {} );
    BOOST_CHECK( escalation.Preview().m_Click.m_Items.empty() );
}


// A double click that starts on a segment between two junctions removes nothing else.
BOOST_AUTO_TEST_CASE( DoubleClickStopsAtJunction )
{
    PCB_TRACK* clicked = AddTrack( 0, 0, 10, 0 );
    PCB_TRACK* left1 = AddTrack( 0, 0, -5, 5 );
    PCB_TRACK* left2 = AddTrack( 0, 0, -5, -5 );
    PCB_TRACK* right1 = AddTrack( 10, 0, 15, 5 );
    PCB_TRACK* right2 = AddTrack( 10, 0, 15, -5 );
    Build();

    BOOST_CHECK( ( Hover( clicked ) == std::set<BOARD_ITEM*>{ clicked } ) );

    RIPUP_ESCALATION escalation = Click( clicked );
    BOOST_CHECK( escalation.Preview().m_DoubleClick.m_Items.empty() );
    DoubleClick( escalation );
    CheckLeft( { left1, left2, right1, right2 } );

    // A later click goes on
    BOOST_CHECK( Step( escalation ).m_Stage == RIPUP_STAGE::PAD );
    CheckLeft( {} );
}


// Locked copper in the junction stage must not send the double click on to the pads.
BOOST_AUTO_TEST_CASE( DoubleClickLocked )
{
    PCB_TRACK* clicked = AddTrack( 0, 0, 10, 0 );
    PCB_TRACK* locked = AddTrack( 10, 0, 20, 0 );
    PCB_TRACK* c = AddTrack( 20, 0, 25, 5 );
    PCB_TRACK* d = AddTrack( 20, 0, 25, -5 );
    locked->SetLocked( true );
    Build();

    BOOST_CHECK( ( Hover( clicked ) == std::set<BOARD_ITEM*>{ clicked } ) );

    RIPUP_PREVIEW onLocked = Click( locked ).Preview();
    BOOST_CHECK( onLocked.m_Click.m_Items.empty() );
    BOOST_CHECK( onLocked.m_DoubleClick.m_Items.empty() );

    RIPUP_ESCALATION escalation = Click( clicked );
    Step( escalation );
    BOOST_CHECK_EQUAL( escalation.DoubleClickStep().m_LockedCount, 1 );
    BOOST_CHECK( escalation.DoubleClickStep().m_Items.empty() );
    CheckLeft( { locked, c, d } );

    // A later click does go on
    BOOST_CHECK( Step( escalation ).m_Stage == RIPUP_STAGE::PAD );
    CheckLeft( { locked } );
}


BOOST_AUTO_TEST_CASE( PreviewOutline )
{
    PCB_TRACK* bright = AddTrack( 0, 0, 10, 0 );
    PCB_TRACK* next = AddTrack( 10, 0, 20, 0 );
    PCB_TRACK* below = AddTrack( 0, 0, 10, 0, 1, B_Cu );

    SHAPE_POLY_SET outline = RIPUP_TOOL::PreviewOutline( { next }, { bright } );
    BOOST_CHECK( outline.Contains( Pos( 15, 0 ) ) );
    BOOST_CHECK( !outline.Contains( Pos( 9.95, 0 ) ) );
    BOOST_CHECK( !outline.Contains( Pos( 5, 0 ) ) );

    // Copper right underneath the bright track is not hidden by it
    BOOST_CHECK( RIPUP_TOOL::PreviewOutline( { below }, { bright } ).Contains( Pos( 5, 0 ) ) );
    BOOST_CHECK_EQUAL( RIPUP_TOOL::PreviewOutline( {}, { bright } ).OutlineCount(), 0 );
}


/*
 *  P1 --a-- --b-- V --c-- --d-- V2 --e-- P2    (c and d are on the back)
 */
BOOST_AUTO_TEST_CASE( ThroughVias )
{
    AddPad( 0, 0 );
    AddPad( 25, 0 );
    PCB_TRACK* a = AddTrack( 0, 0, 5, 0 );
    PCB_TRACK* b = AddTrack( 5, 0, 10, 0 );
    PCB_VIA*   via = AddVia( 10, 0 );
    PCB_TRACK* c = AddTrack( 10, 0, 15, 0, 1, B_Cu );
    PCB_TRACK* d = AddTrack( 15, 0, 20, 0, 1, B_Cu );
    PCB_VIA*   via2 = AddVia( 20, 0 );
    PCB_TRACK* e = AddTrack( 20, 0, 25, 0 );
    Build();

    const std::set<BOARD_ITEM*> all = { a, b, via, c, d, via2, e };

    BOOST_CHECK( ( Junction( a, false ) == std::set<BOARD_ITEM*>{ a, b } ) );
    BOOST_CHECK( Junction( a, true ) == all );
    BOOST_CHECK( Junction( via, true ) == all );
    BOOST_CHECK( ( Hover( c ) == std::set<BOARD_ITEM*>{ c, d } ) );
    BOOST_CHECK( Hover( c, true ) == all );

    // Changing the option between the first and the second click still works
    RIPUP_ESCALATION escalation = Click( a );
    Step( escalation );
    BOOST_CHECK( ( AsSet( escalation.NextStep() ) == std::set<BOARD_ITEM*>{ b } ) );
    escalation.SetThroughVias( true );
    BOOST_CHECK( ( AsSet( escalation.NextStep() )
                   == std::set<BOARD_ITEM*>{ b, via, c, d, via2, e } ) );
    escalation.SetThroughVias( false );
    Step( escalation );
    CheckLeft( { via, c, d, via2, e } );

    // After the junction stage the rest belongs to the pad stage, whatever the option is
    escalation.SetThroughVias( true );
    BOOST_CHECK( Step( escalation ).m_Stage == RIPUP_STAGE::PAD );
    CheckLeft( {} );
}


BOOST_AUTO_TEST_CASE( ThroughViasDoubleClick )
{
    PCB_TRACK* a = AddTrack( 0, 0, 10, 0, 0 );
    AddVia( 10, 0, 0 );
    AddTrack( 10, 0, 20, 0, 0, B_Cu );
    Build();

    // This works without a net too
    RIPUP_ESCALATION escalation = Click( a, true );
    DoubleClick( escalation );
    CheckLeft( {} );
}


BOOST_AUTO_TEST_CASE( ViasThatAreJunctions )
{
    // A branch on one of the layers, which can be a mere stub
    PCB_TRACK* a = AddTrack( 0, 0, 10, 0 );
    AddVia( 10, 0 );
    AddTrack( 10, 0, 20, 0, 1, B_Cu );
    AddTrack( 10, 0, 10, 1, 1, B_Cu );

    // Two tracks on the same layer
    PCB_TRACK* b = AddTrack( 0, 20, 10, 20 );
    AddVia( 10, 20 );
    AddTrack( 10, 20, 20, 20 );

    // Nothing on the other side
    PCB_TRACK* c = AddTrack( 0, 40, 10, 40 );
    AddVia( 10, 40 );

    // The track on the other side runs on past the via
    PCB_TRACK* d = AddTrack( 0, 60, 10, 60 );
    AddVia( 10, 60 );
    AddTrack( 10, 50, 10, 70, 1, B_Cu );

    // In a pad on the layer of neither end of the escalation
    AddPad( 10, 80 );
    PCB_TRACK* e = AddTrack( 0, 80, 10, 80, 1, B_Cu );
    AddVia( 10, 80 );
    AddTrack( 10, 80, 20, 80 );

    // On a copper graphic
    PCB_TRACK* f = AddTrack( 0, 100, 10, 100 );
    AddVia( 10, 100 );
    AddTrack( 10, 100, 20, 100, 1, B_Cu );
    PCB_SHAPE* shape = new PCB_SHAPE( &m_board, SHAPE_T::SEGMENT );
    shape->SetStart( Pos( 10, 100 ) );
    shape->SetEnd( Pos( 10, 110 ) );
    shape->SetWidth( MM / 5 );
    shape->SetLayer( B_Cu );
    m_board.Add( shape );
    shape->SetNetCode( 1 );
    Build();

    for( PCB_TRACK* track : { a, b, c, d, e, f } )
        BOOST_CHECK( ( Junction( track, true ) == std::set<BOARD_ITEM*>{ track } ) );
}


BOOST_AUTO_TEST_CASE( ViaOnZone )
{
    PCB_TRACK* front = AddTrack( 0, 0, 10, 0 );
    PCB_VIA*   via = AddVia( 10, 0 );
    PCB_TRACK* back = AddTrack( 10, 0, 20, 0, 1, B_Cu );
    m_board.SetCopperLayerCount( 4 );

    ZONE* zone = new ZONE( &m_board );
    zone->SetLayer( In1_Cu );
    zone->AppendCorner( Pos( 5, -5 ), -1 );
    zone->AppendCorner( Pos( 15, -5 ), -1 );
    zone->AppendCorner( Pos( 15, 5 ), -1 );
    zone->AppendCorner( Pos( 5, 5 ), -1 );
    m_board.Add( zone );
    zone->SetNetCode( 1 );
    Build();

    // Without a fill there is no copper to connect to
    BOOST_CHECK( ( Junction( front, true ) == std::set<BOARD_ITEM*>{ front, via, back } ) );

    SHAPE_POLY_SET fill = *zone->Outline();
    zone->SetFilledPolysList( In1_Cu, fill );
    zone->SetIsFilled( true );
    Build();

    BOOST_CHECK( ( Junction( front, true ) == std::set<BOARD_ITEM*>{ front } ) );
}


BOOST_AUTO_TEST_CASE( PickBestItem )
{
    PCB_TRACK* front = AddTrack( 0, 0, 10, 0 );
    PCB_TRACK* back = AddTrack( 0, 0, 10, 0, 2, B_Cu );
    PCB_TRACK* next = AddTrack( 10, 0, 20, 0 );
    PCB_VIA*   via = AddVia( 0, 0 );

    BOOST_CHECK_EQUAL( RIPUP_TOOL::PickBest( { front, back }, Pos( 5, 0 ), F_Cu ), front );
    BOOST_CHECK_EQUAL( RIPUP_TOOL::PickBest( { front, back }, Pos( 5, 0 ), B_Cu ), back );
    BOOST_CHECK_EQUAL( RIPUP_TOOL::PickBest( { front, next }, Pos( 10.05, 0 ), F_Cu ), next );
    BOOST_CHECK_EQUAL( RIPUP_TOOL::PickBest( { front, via }, Pos( 0.1, 0 ), F_Cu ), via );
    BOOST_CHECK( !RIPUP_TOOL::PickBest( {}, Pos( 0, 0 ), F_Cu ) );
}


BOOST_AUTO_TEST_SUITE_END()

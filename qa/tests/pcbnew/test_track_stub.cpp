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

#include <memory>
#include <optional>
#include <set>

#include <board.h>
#include <footprint.h>
#include <netinfo.h>
#include <pad.h>
#include <pcb_track.h>
#include <track_stub.h>
#include <zone.h>


static constexpr int MM = 1000000;


/**
 * A board with an old track of net 1 from pad to pad, along y = 0.  All coordinates are in
 * millimetres.
 */
struct TRACK_STUB_FIXTURE
{
    TRACK_STUB_FIXTURE()
    {
        m_board.Add( new NETINFO_ITEM( &m_board, wxT( "N1" ), 1 ) );
        m_board.Add( new NETINFO_ITEM( &m_board, wxT( "N2" ), 2 ) );
    }

    static VECTOR2I Pos( double aX, double aY ) { return VECTOR2I( KiROUND( aX * MM ), KiROUND( aY * MM ) ); }

    PAD* AddPad( double aX, double aY, int aNet = 1 )
    {
        FOOTPRINT* fp = new FOOTPRINT( &m_board );
        PAD*       pad = new PAD( fp );

        pad->SetSize( PADSTACK::ALL_LAYERS, VECTOR2I( MM, MM ) );
        pad->SetAttribute( PAD_ATTRIB::SMD );
        pad->SetLayerSet( PAD::SMDMask() );
        fp->Add( pad );
        fp->SetPosition( Pos( aX, aY ) );
        m_board.Add( fp );
        pad->SetNetCode( aNet );

        return pad;
    }

    PCB_TRACK* AddTrack( double aX1, double aY1, double aX2, double aY2, int aNet = 1 )
    {
        PCB_TRACK* track = new PCB_TRACK( &m_board );

        track->SetStart( Pos( aX1, aY1 ) );
        track->SetEnd( Pos( aX2, aY2 ) );
        track->SetWidth( MM / 5 );
        track->SetLayer( F_Cu );
        m_board.Add( track );
        track->SetNetCode( aNet );

        return track;
    }

    PCB_ARC* AddArc( VECTOR2I aStart, VECTOR2I aMid, VECTOR2I aEnd )
    {
        PCB_ARC* arc = new PCB_ARC( &m_board );

        arc->SetStart( aStart );
        arc->SetMid( aMid );
        arc->SetEnd( aEnd );
        arc->SetWidth( MM / 5 );
        arc->SetLayer( F_Cu );
        m_board.Add( arc );
        arc->SetNetCode( 1 );

        return arc;
    }

    PCB_VIA* AddVia( double aX, double aY )
    {
        PCB_VIA* via = new PCB_VIA( &m_board );

        via->SetPosition( Pos( aX, aY ) );
        via->SetWidth( PADSTACK::ALL_LAYERS, 6 * MM / 10 );
        via->SetDrill( 3 * MM / 10 );
        via->SetLayerPair( F_Cu, B_Cu );
        m_board.Add( via );
        via->SetNetCode( 1 );

        return via;
    }

    /// Everything that is added from here on is what the router did.
    void Route() { m_before.emplace( &m_board ); }

    /// The router splits what it joins: one half keeps its identity, the other one is an addition.
    PCB_TRACK* Split( PCB_TRACK* aTrack, double aX, double aY )
    {
        const VECTOR2I end = aTrack->GetEnd();

        aTrack->SetEnd( Pos( aX, aY ) );
        return AddTrack( aX, aY, end.x / double( MM ), end.y / double( MM ), aTrack->GetNetCode() );
    }

    void Expect( const std::set<PCB_TRACK*>& aExpected, int aNet = 1, double aDistance = 25 )
    {
        m_board.BuildConnectivity();

        const TRACK_STUB stub = FindTrackStub( &m_board, *m_before, aNet, KiROUND( aDistance * MM ) );

        BOOST_CHECK_EQUAL( stub.m_Tracks.size(), aExpected.size() );
        BOOST_CHECK( std::set<PCB_TRACK*>( stub.m_Tracks.begin(), stub.m_Tracks.end() ) == aExpected );
    }

    BOARD                           m_board;
    std::optional<ROUTING_SNAPSHOT> m_before;
};


BOOST_FIXTURE_TEST_SUITE( TrackStub, TRACK_STUB_FIXTURE )


BOOST_AUTO_TEST_CASE( JoinedHalfway )
{
    // pad ---+--- loose end; the new track comes from another pad and joins at the +
    AddPad( 0, 0 );
    AddPad( 5, 5 );
    PCB_TRACK* old = AddTrack( 0, 0, 10, 0 );

    Route();
    PCB_TRACK* rest = Split( old, 5, 0 );
    AddTrack( 5, 5, 5, 0 );

    Expect( { rest } );
}


BOOST_AUTO_TEST_CASE( JoinedHalfwayWhenTheLooseHalfKeepsItsIdentity )
{
    AddPad( 0, 0 );
    AddPad( 5, 5 );
    PCB_TRACK* old = AddTrack( 10, 0, 0, 0 );

    Route();
    Split( old, 5, 0 );
    AddTrack( 5, 5, 5, 0 );

    Expect( { old } );
}


BOOST_AUTO_TEST_CASE( Corners )
{
    AddPad( 0, 0 );
    AddPad( 5, 5 );
    PCB_TRACK* old = AddTrack( 0, 0, 10, 0 );
    PCB_TRACK* second = AddTrack( 10, 0, 12, 2 );
    PCB_TRACK* third = AddTrack( 12, 6, 12, 2 );

    Route();
    PCB_TRACK* rest = Split( old, 5, 0 );
    AddTrack( 5, 5, 5, 0 );

    Expect( { rest, second, third } );
}


BOOST_AUTO_TEST_CASE( Arc )
{
    AddPad( 0, 0 );
    AddPad( 5, 5 );
    PCB_TRACK* old = AddTrack( 0, 0, 10, 0 );
    PCB_ARC*   arc = AddArc( Pos( 10, 0 ), Pos( 10 + 2 * M_SQRT1_2, 2 - 2 * M_SQRT1_2 ), Pos( 12, 2 ) );
    PCB_TRACK* last = AddTrack( 12, 2, 12, 5 );

    Route();
    PCB_TRACK* rest = Split( old, 5, 0 );
    AddTrack( 5, 5, 5, 0 );

    Expect( { rest, arc, last } );
}


BOOST_AUTO_TEST_CASE( StopsAtVia )
{
    // The new track ends in a via, from which an old dead end leaves
    AddPad( 0, 0 );
    AddPad( 10, 10 );
    AddTrack( 0, 0, 5, 0 );
    AddVia( 5, 0 );
    PCB_TRACK* stub = AddTrack( 5, 0, 8, 0 );
    PCB_TRACK* tip = AddTrack( 8, 0, 9, 1 );

    Route();
    AddTrack( 10, 10, 5, 5 );
    AddTrack( 5, 5, 5, 0 );

    Expect( { stub, tip } );
}


BOOST_AUTO_TEST_CASE( ViaAtLooseEnd )
{
    // A via is an end point, so the track towards it isn't loose
    AddPad( 0, 0 );
    AddPad( 5, 5 );
    PCB_TRACK* old = AddTrack( 0, 0, 10, 0 );
    AddVia( 10, 0 );

    Route();
    Split( old, 5, 0 );
    AddTrack( 5, 5, 5, 0 );

    Expect( {} );
}


BOOST_AUTO_TEST_CASE( NearestOfTwo )
{
    AddPad( 0, 0 );
    AddPad( 5, 9 );
    AddTrack( 0, 0, 5, 0 );
    AddTrack( 5, 0, 12, 0 );
    PCB_TRACK* near = AddTrack( 5, 0, 5, -3 );

    Route();
    AddTrack( 5, 9, 5, 0 );

    Expect( { near } );

    // And when the nearest one is gone the other one is next
    BOOST_TEST_CONTEXT( "Too far" )
    {
        Expect( {}, 1, 2 );
    }
}


BOOST_AUTO_TEST_CASE( PadStub )
{
    // The new track leaves the pad in another direction than the attempt that was left there
    AddPad( 0, 0 );
    AddPad( 0, 10 );
    PCB_TRACK* first = AddTrack( 0, 0, 3, 0 );
    PCB_TRACK* tip = AddTrack( 3, 0, 5, 2 );

    Route();
    AddTrack( 0, 0, 0, 10 );

    Expect( { first, tip } );
}


BOOST_AUTO_TEST_CASE( PadStubWithMoreToRoute )
{
    // The same, but a third pad is not connected yet.  What leaves the very pad that the new track
    // is connected to is superfluous, anything further away may be a start.
    AddPad( 0, 0 );
    AddPad( 0, 10 );
    AddPad( 20, 0 );
    PCB_TRACK* atPad = AddTrack( 0, 0, 3, 0 );

    AddPad( -5, 0 );
    AddTrack( 0, 0, -5, 0 );
    AddTrack( -5, 0, -5, -2 );

    Route();
    AddTrack( 0, 0, 0, 10 );

    Expect( { atPad } );

    m_board.Remove( atPad );
    Expect( {} );
}


BOOST_AUTO_TEST_CASE( OtherNet )
{
    AddPad( 0, 0 );
    AddPad( 5, 5 );
    AddTrack( 0, 0, 5, 0 );
    AddPad( 20, 1, 2 );
    AddTrack( 20, 1, 6, 1, 2 );

    Route();
    AddTrack( 5, 5, 5, 0 );

    Expect( {} );
    Expect( {}, 2 );
    Expect( {}, 0 );
}


BOOST_AUTO_TEST_CASE( TooFar )
{
    AddPad( 0, 0 );
    AddPad( 5, 5 );
    PCB_TRACK* old = AddTrack( 0, 0, 40, 0 );

    Route();
    PCB_TRACK* rest = Split( old, 5, 0 );
    AddTrack( 5, 5, 5, 0 );

    Expect( {}, 1, 34.9 );
    Expect( { rest }, 1, 35.1 );
}


BOOST_AUTO_TEST_CASE( ContinuedByTheNewTrack )
{
    // The new track starts at the loose end, so nothing is superfluous
    AddPad( 0, 0 );
    AddPad( 10, 5 );
    AddTrack( 0, 0, 5, 0 );

    Route();
    AddTrack( 5, 0, 10, 5 );

    Expect( {} );
}


BOOST_AUTO_TEST_CASE( NewTrackIsLooseItself )
{
    AddPad( 0, 0 );
    PCB_TRACK* old = AddTrack( 0, 0, 10, 0 );

    Route();
    Split( old, 5, 0 );
    AddTrack( 5, 0, 5, 5 );

    Expect( {} );
}


BOOST_AUTO_TEST_CASE( ReplacedByTheNewTrack )
{
    // The router removed the old loop between the pad and the +, so the rest hangs on the new track:
    // pad (removed) + --- loose end
    AddPad( 0, 0 );
    AddPad( 0, 9 );
    AddTrack( 0, 0, 0, 9 );
    PCB_TRACK* old = AddTrack( 0, 0, 10, 0 );

    Route();
    old->SetStart( Pos( 5, 0 ) );
    AddTrack( 0, 9, 5, 0 );

    Expect( { old } );
}


BOOST_AUTO_TEST_CASE( Locked )
{
    AddPad( 0, 0 );
    AddPad( 5, 5 );
    AddTrack( 0, 0, 5, 0 );
    AddTrack( 5, 0, 8, 0 );
    AddTrack( 8, 0, 9, 1 )->SetLocked( true );

    Route();
    AddTrack( 5, 5, 5, 0 );

    Expect( {} );
}


BOOST_AUTO_TEST_CASE( Teardrop )
{
    // A teardrop at the joint changes nothing, and it isn't a part of the stub
    AddPad( 0, 0 );
    AddPad( 5, 5 );
    PCB_TRACK* old = AddTrack( 0, 0, 10, 0 );

    ZONE* zone = new ZONE( &m_board );
    zone->SetLayer( F_Cu );
    zone->SetTeardropAreaType( TEARDROP_TYPE::TD_VIAPAD );
    zone->AppendCorner( Pos( 0, -0.4 ), -1 );
    zone->AppendCorner( Pos( 2, 0 ), -1 );
    zone->AppendCorner( Pos( 0, 0.4 ), -1 );
    m_board.Add( zone );
    zone->SetNetCode( 1 );

    Route();
    PCB_TRACK* rest = Split( old, 5, 0 );
    AddTrack( 5, 5, 5, 0 );

    Expect( { rest } );
}


BOOST_AUTO_TEST_SUITE_END()

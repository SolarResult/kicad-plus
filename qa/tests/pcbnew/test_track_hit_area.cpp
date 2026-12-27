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
#include <pcb_track.h>
#include <tools/track_hit_area.h>


static constexpr int MM = 1000000;


BOOST_AUTO_TEST_SUITE( TrackHitArea )


BOOST_AUTO_TEST_CASE( WidthInPercent )
{
    BOARD      board;
    PCB_TRACK* track = new PCB_TRACK( &board );
    PCB_VIA*   via = new PCB_VIA( &board );

    track->SetStart( { 0, 0 } );
    track->SetEnd( { 10 * MM, 0 } );
    track->SetWidth( 2 * MM );
    board.Add( track );

    via->SetPosition( { 20 * MM, 0 } );
    via->SetWidth( PADSTACK::ALL_LAYERS, 2 * MM );
    board.Add( via );

    // Half the width more, so a quarter on each side
    BOOST_CHECK_EQUAL( TRACK_HIT_AREA::Tolerance( track, 150, 1000 ), MM / 2 );
    BOOST_CHECK_EQUAL( TRACK_HIT_AREA::Tolerance( track, 100, 1000 ), 1000 );

    // Never less than the normal tolerance
    BOOST_CHECK_EQUAL( TRACK_HIT_AREA::Tolerance( track, 150, MM ), MM );

    BOOST_CHECK_EQUAL( TRACK_HIT_AREA::Tolerance( via, 150, 1000 ), 1000 );
    BOOST_CHECK_EQUAL( TRACK_HIT_AREA::LargestTolerance( board, 150, 1000 ), MM / 2 );
    BOOST_CHECK_EQUAL( TRACK_HIT_AREA::LargestTolerance( board, 100, 1000 ), 1000 );

    BOOST_CHECK( TRACK_HIT_AREA::Hits( track, { 5 * MM, 14 * MM / 10 }, 150, 1000 ) );
    BOOST_CHECK( !TRACK_HIT_AREA::Hits( track, { 5 * MM, 16 * MM / 10 }, 150, 1000 ) );
    BOOST_CHECK( !TRACK_HIT_AREA::Hits( track, { 5 * MM, 14 * MM / 10 }, 100, 1000 ) );
    BOOST_CHECK( !TRACK_HIT_AREA::Hits( via, { 20 * MM, 14 * MM / 10 }, 150, 1000 ) );
}


BOOST_AUTO_TEST_SUITE_END()

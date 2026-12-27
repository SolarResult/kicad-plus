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

#include "track_hit_area.h"

#include <algorithm>

#include <board.h>
#include <pcb_generator.h>
#include <pcb_track.h>


static bool isTrack( const BOARD_ITEM* aItem )
{
    return aItem->Type() == PCB_TRACE_T || aItem->Type() == PCB_ARC_T;
}


static int extraPerSide( int aTrackWidth, int aWidthPercent )
{
    return KiROUND( aTrackWidth * std::max( aWidthPercent - 100, 0 ) / 200.0 );
}


int TRACK_HIT_AREA::Tolerance( const BOARD_ITEM* aItem, int aWidthPercent, int aMinTolerance )
{
    if( !isTrack( aItem ) )
        return aMinTolerance;

    return std::max( aMinTolerance,
                     extraPerSide( static_cast<const PCB_TRACK*>( aItem )->GetWidth(), aWidthPercent ) );
}


int TRACK_HIT_AREA::LargestTolerance( const BOARD& aBoard, int aWidthPercent, int aMinTolerance )
{
    if( aWidthPercent <= 100 )
        return aMinTolerance;

    int width = 0;

    for( const PCB_TRACK* track : aBoard.Tracks() )
    {
        if( isTrack( track ) )
            width = std::max( width, track->GetWidth() );
    }

    return std::max( aMinTolerance, extraPerSide( width, aWidthPercent ) );
}


bool TRACK_HIT_AREA::Hits( const BOARD_ITEM* aItem, const VECTOR2I& aPos, int aWidthPercent,
                           int aMinTolerance )
{
    if( aItem->HitTest( aPos, Tolerance( aItem, aWidthPercent, aMinTolerance ) ) )
        return true;

    if( aItem->Type() != PCB_GENERATOR_T )
        return false;

    const std::unordered_set<BOARD_ITEM*> children =
            static_cast<const PCB_GENERATOR*>( aItem )->GetBoardItems();

    return std::any_of( children.begin(), children.end(),
                        [&]( const BOARD_ITEM* aChild )
                        {
                            return isTrack( aChild ) && Hits( aChild, aPos, aWidthPercent, aMinTolerance );
                        } );
}

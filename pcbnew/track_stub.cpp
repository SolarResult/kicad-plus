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

#include <track_stub.h>

#include <algorithm>
#include <limits>
#include <optional>

#include <board.h>
#include <connectivity/connectivity_algo.h>
#include <connectivity/connectivity_data.h>
#include <connectivity/connectivity_items.h>
#include <geometry/seg.h>
#include <geometry/shape_arc.h>
#include <pcb_generator.h>
#include <pcb_track.h>
#include <ratsnest/ratsnest_data.h>
#include <zone.h>


/// The router rounds to nanometers when it splits a track, and arcs are a bit worse
static constexpr int SPLIT_TOLERANCE = 5000;


static bool isNear( const VECTOR2I& aA, const VECTOR2I& aB, int aDistance )
{
    return ( aA - aB ).SquaredEuclideanNorm() <= SEG::Square( aDistance );
}


static bool isSegmentOrArc( const BOARD_CONNECTED_ITEM* aItem )
{
    return aItem->Type() == PCB_TRACE_T || aItem->Type() == PCB_ARC_T;
}


ROUTING_SNAPSHOT::ROUTING_SNAPSHOT( const BOARD* aBoard )
{
    m_tracks.reserve( aBoard->Tracks().size() );

    for( const PCB_TRACK* track : aBoard->Tracks() )
    {
        m_ids.insert( track->m_Uuid );

        if( !isSegmentOrArc( track ) )
            continue;

        bool     isArc = track->Type() == PCB_ARC_T;
        VECTOR2I mid = isArc ? static_cast<const PCB_ARC*>( track )->GetMid() : track->GetStart();

        m_tracks.push_back( { track->GetStart(), mid, track->GetEnd(), track->GetLayer(), track->GetNetCode(),
                              isArc } );
    }
}


bool ROUTING_SNAPSHOT::TRACK::Contains( const VECTOR2I& aPos ) const
{
    if( m_IsArc )
        return SHAPE_ARC( m_Start, m_Mid, m_End, 0 ).Collide( aPos, SPLIT_TOLERANCE );

    return SEG( m_Start, m_End ).SquaredDistance( aPos ) <= SEG::Square( SPLIT_TOLERANCE );
}


bool ROUTING_SNAPSHOT::IsNew( const PCB_TRACK* aTrack ) const
{
    if( m_ids.contains( aTrack->m_Uuid ) )
        return false;

    if( !isSegmentOrArc( aTrack ) )
        return true;

    return std::none_of( m_tracks.begin(), m_tracks.end(),
                         [&]( const TRACK& aOld )
                         {
                             return aOld.m_Layer == aTrack->GetLayer() && aOld.m_NetCode == aTrack->GetNetCode()
                                    && aOld.m_IsArc == ( aTrack->Type() == PCB_ARC_T )
                                    && aOld.Contains( aTrack->GetStart() ) && aOld.Contains( aTrack->GetEnd() );
                         } );
}


bool ROUTING_SNAPSHOT::WasPassed( const VECTOR2I& aPos, PCB_LAYER_ID aLayer, int aNetCode ) const
{
    int ends = 0;

    for( const TRACK& old : m_tracks )
    {
        if( old.m_Layer != aLayer || old.m_NetCode != aNetCode || !old.Contains( aPos ) )
            continue;

        if( !isNear( aPos, old.m_Start, SPLIT_TOLERANCE ) && !isNear( aPos, old.m_End, SPLIT_TOLERANCE ) )
            return true;

        ends++;
    }

    return ends > 1;
}


/// What a track is joined to.
struct TRACK_JOINTS
{
    std::vector<BOARD_CONNECTED_ITEM*> m_AtEnd[2];
    bool                               m_Halfway = false; ///< Something joins it between its ends
    bool                               m_InZone = false;
};


static std::vector<BOARD_CONNECTED_ITEM*> touchingItems( const CONNECTIVITY_DATA&    aConnectivity,
                                                         const BOARD_CONNECTED_ITEM* aItem )
{
    std::vector<BOARD_CONNECTED_ITEM*> touching;

    for( CN_ITEM* cnItem : aConnectivity.GetConnectivityAlgo()->ItemEntry( aItem ).GetItems() )
    {
        for( CN_ITEM* connected : cnItem->ConnectedItems() )
        {
            BOARD_CONNECTED_ITEM* other = connected->Valid() ? connected->Parent() : nullptr;

            // Teardrops only hug a joint that is there anyway
            if( !other || other == aItem || other->GetNetCode() != aItem->GetNetCode()
                || ( other->Type() == PCB_ZONE_T && static_cast<ZONE*>( other )->IsTeardropArea() ) )
            {
                continue;
            }

            if( std::find( touching.begin(), touching.end(), other ) == touching.end() )
                touching.push_back( other );
        }
    }

    return touching;
}


static TRACK_JOINTS findJoints( const CONNECTIVITY_DATA& aConnectivity, const PCB_TRACK* aTrack )
{
    TRACK_JOINTS   joints;
    const VECTOR2I ends[2] = { aTrack->GetStart(), aTrack->GetEnd() };

    for( BOARD_CONNECTED_ITEM* other : touchingItems( aConnectivity, aTrack ) )
    {
        if( other->Type() == PCB_ZONE_T )
        {
            joints.m_InZone = true;
            continue;
        }

        const PCB_TRACK* otherTrack = isSegmentOrArc( other ) ? static_cast<PCB_TRACK*>( other ) : nullptr;
        bool             joined = false;

        // Shared end points are the normal case, and they are not ambiguous on short segments
        for( int i = 0; i < 2 && otherTrack; ++i )
        {
            if( ends[i] == otherTrack->GetStart() || ends[i] == otherTrack->GetEnd() )
            {
                joints.m_AtEnd[i].push_back( other );
                joined = true;
            }
        }

        for( int i = 0; i < 2 && !joined; ++i )
        {
            if( other->HitTest( ends[i] )
                || ( otherTrack
                     && ( isNear( ends[i], otherTrack->GetStart(), aTrack->GetWidth() / 2 )
                          || isNear( ends[i], otherTrack->GetEnd(), aTrack->GetWidth() / 2 ) ) ) )
            {
                joints.m_AtEnd[i].push_back( other );
                joined = true;
            }
        }

        if( !joined )
            joints.m_Halfway = true;
    }

    return joints;
}


/// @return true if removing \a aTrack is out of the question.
static bool isProtected( const PCB_TRACK* aTrack )
{
    return aTrack->IsLocked() || dynamic_cast<PCB_GENERATOR*>( aTrack->GetParentGroup() );
}


TRACK_STUB FindTrackStub( const BOARD* aBoard, const ROUTING_SNAPSHOT& aBefore, int aNetCode,
                          int aMaxDistance )
{
    TRACK_STUB best;

    if( aNetCode <= 0 )
        return best;

    std::shared_ptr<CONNECTIVITY_DATA> connectivity = aBoard->GetConnectivity();
    std::vector<PCB_TRACK*>            oldTracks;
    std::set<BOARD_CONNECTED_ITEM*>    newTracks;

    for( BOARD_CONNECTED_ITEM* item : connectivity->GetNetItems( aNetCode, { PCB_TRACE_T, PCB_ARC_T, PCB_VIA_T } ) )
    {
        PCB_TRACK* track = static_cast<PCB_TRACK*>( item );

        if( aBefore.IsNew( track ) )
            newTracks.insert( track );
        else if( isSegmentOrArc( track ) )
            oldTracks.push_back( track );
    }

    // Where the new track is connected to what was there already
    std::vector<VECTOR2I>           connections;
    std::set<BOARD_CONNECTED_ITEM*> connectedTo;

    auto addConnection =
            [&]( const VECTOR2I& aPos, const std::vector<BOARD_CONNECTED_ITEM*>& aItems )
            {
                for( BOARD_CONNECTED_ITEM* item : aItems )
                {
                    if( newTracks.contains( item ) )
                        continue;

                    connections.push_back( aPos );

                    // Tracks are only shared if they are joined at the same place, but a pad or via
                    // is one place
                    if( !isSegmentOrArc( item ) && item->Type() != PCB_ZONE_T )
                        connectedTo.insert( item );
                }
            };

    for( BOARD_CONNECTED_ITEM* item : newTracks )
    {
        PCB_TRACK* track = static_cast<PCB_TRACK*>( item );

        if( track->Type() == PCB_VIA_T )
        {
            addConnection( track->GetPosition(), touchingItems( *connectivity, track ) );
            continue;
        }

        TRACK_JOINTS joints = findJoints( *connectivity, track );

        for( int i = 0; i < 2; ++i )
        {
            const std::vector<BOARD_CONNECTED_ITEM*>& others = joints.m_AtEnd[i];

            // The new track is a dead end itself, so it doesn't replace anything yet
            if( others.empty() && !joints.m_InZone )
                return best;

            addConnection( i == 0 ? track->GetStart() : track->GetEnd(), others );
        }
    }

    if( connections.empty() )
        return best;

    auto distanceToConnection =
            [&]( const VECTOR2I& aPos )
            {
                int distance = std::numeric_limits<int>::max();

                for( const VECTOR2I& connection : connections )
                    distance = std::min( distance, ( connection - aPos ).EuclideanNorm() );

                return distance;
            };

    // Everything that is connected to the new track; only needed if there is a candidate
    std::set<BOARD_CONNECTED_ITEM*> cluster;

    auto isConnectedToNew =
            [&]( BOARD_CONNECTED_ITEM* aItem )
            {
                if( cluster.empty() )
                {
                    std::vector<BOARD_CONNECTED_ITEM*> pending( newTracks.begin(), newTracks.end() );

                    while( !pending.empty() )
                    {
                        BOARD_CONNECTED_ITEM* item = pending.back();
                        pending.pop_back();

                        if( !cluster.insert( item ).second )
                            continue;

                        for( BOARD_CONNECTED_ITEM* other : touchingItems( *connectivity, item ) )
                            pending.push_back( other );
                    }
                }

                return cluster.contains( aItem );
            };

    auto isNetComplete =
            [&]()
            {
                RN_NET* ratsnest = connectivity->GetRatsnestForNet( aNetCode );
                return !ratsnest || ratsnest->GetEdges().empty();
            };

    // Follow a track from its loose end to the first junction, pad or via
    auto follow =
            [&]( PCB_TRACK* aTrack, int aLooseEnd ) -> std::vector<PCB_TRACK*>
            {
                std::vector<PCB_TRACK*> run;
                PCB_TRACK*              track = aTrack;
                int                     from = aLooseEnd;

                while( true )
                {
                    TRACK_JOINTS joints = findJoints( *connectivity, track );

                    if( isProtected( track ) || joints.m_InZone )
                        return {};

                    // A part of this track is in use, and everything before it is a stub
                    if( joints.m_Halfway )
                        return run;

                    if( std::find( run.begin(), run.end(), track ) != run.end() )
                        return {};

                    run.push_back( track );

                    const std::vector<BOARD_CONNECTED_ITEM*>& others = joints.m_AtEnd[1 - from];
                    const VECTOR2I pos = from == 0 ? track->GetEnd() : track->GetStart();

                    // Not attached to anything
                    if( others.empty() )
                        return {};

                    if( others.size() > 1 || !isSegmentOrArc( others[0] ) )
                        return run;

                    PCB_TRACK* next = static_cast<PCB_TRACK*>( others[0] );

                    if( newTracks.contains( next ) )
                    {
                        // Either the new track continues this one, or it replaces what was behind it
                        if( aBefore.WasPassed( pos, track->GetLayer(), aNetCode ) )
                            return run;

                        return {};
                    }

                    const int  reach = std::max( track->GetWidth(), next->GetWidth() ) / 2;
                    const bool atStart = isNear( pos, next->GetStart(), reach );

                    // It ends halfway the next track
                    if( !atStart && !isNear( pos, next->GetEnd(), reach ) )
                        return run;

                    from = ( pos == next->GetEnd() || !atStart ) ? 1 : 0;
                    track = next;
                }
            };

    std::optional<bool> complete;

    for( PCB_TRACK* track : oldTracks )
    {
        for( int end = 0; end < 2; ++end )
        {
            const VECTOR2I pos = end == 0 ? track->GetStart() : track->GetEnd();
            const int      distance = distanceToConnection( pos );

            if( distance > aMaxDistance || ( !best.Empty() && distance >= best.m_Distance ) )
                continue;

            TRACK_JOINTS joints = findJoints( *connectivity, track );

            if( !joints.m_AtEnd[end].empty() || joints.m_InZone )
                continue;

            std::vector<PCB_TRACK*> run = follow( track, end );

            if( run.empty() || !isConnectedToNew( run.back() ) )
                continue;

            // The last one tells where it is attached
            const PCB_TRACK* last = run.back();
            const int        reach = last->GetWidth() / 2;
            bool             atConnection =
                    std::any_of( connections.begin(), connections.end(),
                                 [&]( const VECTOR2I& aConnection )
                                 {
                                     return isNear( aConnection, last->GetStart(), reach )
                                            || isNear( aConnection, last->GetEnd(), reach );
                                 } );

            for( BOARD_CONNECTED_ITEM* item : touchingItems( *connectivity, last ) )
                atConnection |= connectedTo.contains( item );

            if( !atConnection )
            {
                if( !complete )
                    complete = isNetComplete();

                if( !*complete )
                    continue;
            }

            best.m_Tracks = std::move( run );
            best.m_LooseEnd = pos;
            best.m_Distance = distance;
        }
    }

    return best;
}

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

#ifndef TRACK_STUB_H
#define TRACK_STUB_H

#include <set>
#include <vector>

#include <kiid.h>
#include <layer_ids.h>
#include <math/vector2d.h>

class BOARD;
class PCB_TRACK;


/**
 * The tracks as they were before routing.
 *
 * The router splits tracks where the new one joins them and removes what became a loop, so without
 * this it can't be told afterwards what is new.
 */
class ROUTING_SNAPSHOT
{
public:
    ROUTING_SNAPSHOT( const BOARD* aBoard );

    /// @return true if \a aTrack is neither an old track nor a piece of one.
    bool IsNew( const PCB_TRACK* aTrack ) const;

    /// @return true if an old track passed \a aPos, or if several met there.
    bool WasPassed( const VECTOR2I& aPos, PCB_LAYER_ID aLayer, int aNetCode ) const;

private:
    struct TRACK
    {
        VECTOR2I     m_Start;
        VECTOR2I     m_Mid;
        VECTOR2I     m_End;
        PCB_LAYER_ID m_Layer;
        int          m_NetCode;
        bool         m_IsArc;

        bool Contains( const VECTOR2I& aPos ) const;
    };

    std::set<KIID>     m_ids;
    std::vector<TRACK> m_tracks;
};


/**
 * A dead end which became superfluous because of a new track.
 */
struct TRACK_STUB
{
    std::vector<PCB_TRACK*> m_Tracks;       ///< Tracks and arcs, from the loose end on
    VECTOR2I                m_LooseEnd;
    int                     m_Distance = 0; ///< From the loose end to the nearest new connection

    bool Empty() const { return m_Tracks.empty(); }
};


/**
 * Look for the dead end that a new track made superfluous.
 *
 * It runs from its loose end up to the first junction, pad or via.  If it isn't attached to the
 * place where the new track is connected, then nothing of the net may be left to route, as it could
 * be the start of another connection.  Locked tracks, tuning patterns, tracks in a zone of the same
 * net and tracks which the new one continues are not stubs.
 *
 * The connectivity of the board must be up to date.
 *
 * @param aBefore are the tracks from before the new one.
 * @param aNetCode is the net of the new track.
 * @param aMaxDistance is the distance between the loose end and a connection of the new track.
 * @return the stub whose loose end is the nearest to a connection of the new track, if any.
 */
TRACK_STUB FindTrackStub( const BOARD* aBoard, const ROUTING_SNAPSHOT& aBefore, int aNetCode,
                          int aMaxDistance );

#endif // TRACK_STUB_H

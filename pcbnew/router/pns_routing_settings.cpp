/*
 * KiRouter - a push-and-(sometimes-)shove PCB router
 *
 * Copyright (C) 2013-2014 CERN
 * Copyright The KiCad Developers, see AUTHORS.txt for contributors.
 * Author: Tomasz Wlostowski <tomasz.wlostowski@cern.ch>
 *
 * This program is free software: you can redistribute it and/or modify it
 * under the terms of the GNU General Public License as published by the
 * Free Software Foundation, either version 3 of the License, or (at your
 * option) any later version.
 *
 * This program is distributed in the hope that it will be useful, but
 * WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <https://www.gnu.org/licenses/>.
 */

#include <geometry/direction45.h>
#include <settings/parameters.h>

#include "pns_routing_settings.h"

namespace PNS {

const int pnsSchemaVersion = 0;


ROUTING_SETTINGS::ROUTING_SETTINGS( JSON_SETTINGS* aParent, const std::string& aPath ) :
        NESTED_SETTINGS( "pns", pnsSchemaVersion, aParent, aPath )
{
    m_routingMode = RM_Walkaround;
    m_optimizerEffort = OE_MEDIUM;
    m_removeLoops = true;
    m_smartPads = true;
    m_shoveVias = true;
    m_suggestFinish = false;
    m_followMouse = true;
    m_startDiagonal = false;
    m_shoveIterationLimit = 250;
    m_shoveTimeLimit = 1000;
    m_walkaroundIterationLimit = 40;
    m_jumpOverObstacles = false;
    m_smoothDraggedSegments = true;
    m_allowDRCViolations = false;
    m_freeAngleMode = false;
    m_snapToTracks = false;
    m_snapToPads = false;
    m_optimizeEntireDraggedTrack = false;
    m_cornerMode = DIRECTION_45::CORNER_MODE::MITERED_45;
    m_cornerOrder = CO_AUTOMATIC;
    m_walkaroundHugLengthThreshold = 1.5;
    m_diffPairGapPickupRatioThreshold = 2.5;
    m_diffPairGapCouplingRecognitionThreshold = 0.05;
    m_diffPairWidthToMiterRatio = 3.0;
    m_autoPosture = true;
    m_fixAllSegments = true;
    m_restrictAngles = false;
    m_viaForcePropIterationLimit = 40;
    m_keepDPCouplingWhenDragging = true;
    m_spreadTracksDistance = 0;

    m_params.emplace_back( new PARAM<int>( "mode", reinterpret_cast<int*>( &m_routingMode ),
            static_cast<int>( RM_Walkaround ) ) );

    m_params.emplace_back( new PARAM<int>( "effort", reinterpret_cast<int*>( &m_optimizerEffort ),
            static_cast<int>( OE_MEDIUM ) ) );

    m_params.emplace_back( new PARAM<bool>( "remove_loops",     &m_removeLoops,     true ) );
    m_params.emplace_back( new PARAM<bool>( "smart_pads",       &m_smartPads,       true ) );
    m_params.emplace_back( new PARAM<bool>( "shove_vias",       &m_shoveVias,       true ) );
    m_params.emplace_back( new PARAM<bool>( "suggest_finish",   &m_suggestFinish,   false ) );
    m_params.emplace_back( new PARAM<bool>( "follow_mouse",     &m_followMouse,     true ) );
    m_params.emplace_back( new PARAM<bool>( "start_diagonal",   &m_startDiagonal,   false ) );
    m_params.emplace_back( new PARAM<int>( "shove_iteration_limit", &m_shoveIterationLimit, 250 ) );
    m_params.emplace_back( new PARAM<int>( "via_force_prop_iteration_limit", &m_viaForcePropIterationLimit, 40 ) );
    m_params.emplace_back( new PARAM<int>( "spread_tracks_distance", &m_spreadTracksDistance, 0 ) );
    
    m_params.emplace_back( new PARAM_LAMBDA<int>( "shove_time_limit",
            [this] () -> int
            {
                return m_shoveTimeLimit.Get();
            },
            [this] ( int aVal )
            {
                m_shoveTimeLimit.Set( aVal );
            },
            1000 ) );

    m_params.emplace_back( new PARAM<int>( "walkaround_iteration_limit", &m_walkaroundIterationLimit, 40 ) );
    m_params.emplace_back( new PARAM<bool>( "jump_over_obstacles",       &m_jumpOverObstacles, false ) );

    m_params.emplace_back( new PARAM<bool>( "smooth_dragged_segments",   &m_smoothDraggedSegments, true ) );

    m_params.emplace_back( new PARAM<bool>( "can_violate_drc", &m_allowDRCViolations, false ) );
    m_params.emplace_back( new PARAM<bool>( "free_angle_mode",  &m_freeAngleMode,     false ) );
    m_params.emplace_back( new PARAM<bool>( "snap_to_tracks",   &m_snapToTracks,      false ) );
    m_params.emplace_back( new PARAM<bool>( "snap_to_pads",     &m_snapToPads,        false ) );
    m_params.emplace_back( new PARAM<bool>( "optimize_dragged_track",
                                            &m_optimizeEntireDraggedTrack, false ) );

    m_params.emplace_back( new PARAM<bool>( "auto_posture",     &m_autoPosture,       true ) );
    m_params.emplace_back( new PARAM<bool>( "fix_all_segments", &m_fixAllSegments,    true ) );
    m_params.emplace_back( new PARAM<bool>( "restrict_angles",  &m_restrictAngles,    false ) );
    m_params.emplace_back( new PARAM<bool>( "keep_diff_pair_coupling_when_dragging",  &m_keepDPCouplingWhenDragging,    true ) );

    m_params.emplace_back( new PARAM_ENUM<DIRECTION_45::CORNER_MODE>(
            "corner_mode", &m_cornerMode, DIRECTION_45::CORNER_MODE::MITERED_45,
            DIRECTION_45::CORNER_MODE::MITERED_45, DIRECTION_45::CORNER_MODE::ROUNDED_90 ) );

    m_params.emplace_back( new PARAM_ENUM<CORNER_ORDER>( "corner_order", &m_cornerOrder, CO_AUTOMATIC,
                                                         CO_AUTOMATIC, CO_SECOND ) );

    m_params.emplace_back( new PARAM<double>( "walkaround_hug_length_threshold",     &m_walkaroundHugLengthThreshold,     1.5 ) );
    m_params.emplace_back( new PARAM<double>( "diff_pair_width_to_miter_ratio",     &m_diffPairWidthToMiterRatio,     3.0 ) );

    LoadFromFile();
}


const DIRECTION_45 ROUTING_SETTINGS::InitialDirection() const
{
    if( m_startDiagonal )
        return DIRECTION_45( DIRECTION_45::NE );
    else
        return DIRECTION_45( DIRECTION_45::N );
}


void ROUTING_SETTINGS::CycleCornerMode( bool aAllowFreeAngle )
{
    if( aAllowFreeAngle && m_freeAngleMode )
    {
        m_freeAngleMode = false;
        m_cornerMode = DIRECTION_45::CORNER_MODE::MITERED_45;
        return;
    }

    switch( m_cornerMode )
    {
    case DIRECTION_45::CORNER_MODE::MITERED_45: m_cornerMode = DIRECTION_45::CORNER_MODE::ROUNDED_45; break;
    case DIRECTION_45::CORNER_MODE::ROUNDED_45: m_cornerMode = DIRECTION_45::CORNER_MODE::MITERED_90; break;
    case DIRECTION_45::CORNER_MODE::MITERED_90: m_cornerMode = DIRECTION_45::CORNER_MODE::ROUNDED_90; break;
    case DIRECTION_45::CORNER_MODE::ROUNDED_90:
        m_cornerMode = DIRECTION_45::CORNER_MODE::MITERED_45;

        if( aAllowFreeAngle )
            m_freeAngleMode = true;

        break;
    }
}


CORNER_SHAPE ROUTING_SETTINGS::GetCornerShape() const
{
    if( m_freeAngleMode )
        return CS_FREE_ANGLE;

    if( m_cornerOrder == CO_AUTOMATIC )
        return CS_AUTOMATIC;

    int shape = CS_45_STRAIGHT_FIRST;

    switch( m_cornerMode )
    {
    case DIRECTION_45::CORNER_MODE::MITERED_45: shape = CS_45_STRAIGHT_FIRST;           break;
    case DIRECTION_45::CORNER_MODE::ROUNDED_45: shape = CS_45_ROUNDED_STRAIGHT_FIRST;   break;
    case DIRECTION_45::CORNER_MODE::MITERED_90: shape = CS_90_HORIZONTAL_FIRST;         break;
    case DIRECTION_45::CORNER_MODE::ROUNDED_90: shape = CS_90_ROUNDED_HORIZONTAL_FIRST; break;
    }

    return static_cast<CORNER_SHAPE>( m_cornerOrder == CO_SECOND ? shape + 1 : shape );
}


void ROUTING_SETTINGS::SetCornerShape( CORNER_SHAPE aShape )
{
    m_freeAngleMode = aShape == CS_FREE_ANGLE;

    switch( aShape )
    {
    case CS_45_STRAIGHT_FIRST:
    case CS_45_DIAGONAL_FIRST:
        m_cornerMode = DIRECTION_45::CORNER_MODE::MITERED_45;
        break;

    case CS_45_ROUNDED_STRAIGHT_FIRST:
    case CS_45_ROUNDED_DIAGONAL_FIRST:
        m_cornerMode = DIRECTION_45::CORNER_MODE::ROUNDED_45;
        break;

    case CS_90_HORIZONTAL_FIRST:
    case CS_90_VERTICAL_FIRST:
        m_cornerMode = DIRECTION_45::CORNER_MODE::MITERED_90;
        break;

    case CS_90_ROUNDED_HORIZONTAL_FIRST:
    case CS_90_ROUNDED_VERTICAL_FIRST:
        m_cornerMode = DIRECTION_45::CORNER_MODE::ROUNDED_90;
        break;

    case CS_AUTOMATIC:
        m_cornerOrder = CO_AUTOMATIC;
        return;

    default:
        return;
    }

    m_cornerOrder = ( aShape - CS_45_STRAIGHT_FIRST ) % 2 ? CO_SECOND : CO_FIRST;
}


CORNER_SHAPE ROUTING_SETTINGS::OtherOrder( CORNER_SHAPE aShape )
{
    if( aShape <= CS_AUTOMATIC || aShape >= CS_FREE_ANGLE )
        return aShape;

    return static_cast<CORNER_SHAPE>( ( aShape - CS_45_STRAIGHT_FIRST ) % 2 ? aShape - 1 : aShape + 1 );
}


CORNER_SHAPE ROUTING_SETTINGS::NextCornerShape( CORNER_SHAPE aShape, bool aOnlyFlip, bool& aOrderSeen )
{
    if( aOnlyFlip )
        return OtherOrder( aShape );

    if( aShape != CS_FREE_ANGLE && !aOrderSeen )
    {
        aOrderSeen = true;
        return OtherOrder( aShape );
    }

    aOrderSeen = false;

    if( aShape == CS_FREE_ANGLE )
        return CS_45_STRAIGHT_FIRST;

    // The types are pairs, and free angle follows the last pair
    int type = ( aShape - CS_45_STRAIGHT_FIRST ) / 2;

    return static_cast<CORNER_SHAPE>( CS_45_STRAIGHT_FIRST + 2 * ( type + 1 ) );
}


TIME_LIMIT ROUTING_SETTINGS::ShoveTimeLimit() const
{
    return TIME_LIMIT ( m_shoveTimeLimit );
}


int ROUTING_SETTINGS::ShoveIterationLimit() const
{
    return m_shoveIterationLimit;
}

}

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

#include <plus_crosshair.h>

#include <tools/pcb_actions.h>


KIGFX::CROSSHAIR_STYLE PlusCrosshairStyle( const PLUS_SETTINGS& aSettings, const PLUS_CROSSHAIR_CONTEXT& aContext )
{
    using SHAPE = PLUS_SETTINGS::CURSOR_SHAPE;

    auto isTool = [&]( const TOOL_ACTION& aAction )
    {
        return aContext.toolName == aAction.GetName();
    };

    KIGFX::CROSSHAIR_STYLE style;
    SHAPE                  shape = aSettings.m_CursorDefault;

    if( aContext.dragsTracks || isTool( PCB_ACTIONS::routeSingleTrack ) || isTool( PCB_ACTIONS::routeDiffPair ) )
        shape = aSettings.m_CursorRoute;
    else if( isTool( PCB_ACTIONS::ripupTool ) )
        shape = aSettings.m_CursorRipup;
    else if( isTool( PCB_ACTIONS::changeTool ) )
        shape = aSettings.m_CursorChange;
    else if( isTool( PCB_ACTIONS::showTool ) )
        shape = aSettings.m_CursorShow;

    switch( shape )
    {
    case SHAPE::STANDARD:            break;
    case SHAPE::HIDDEN:              style.hidden = true; break;
    case SHAPE::SMALL_CROSS:         style.mode = KIGFX::CROSS_HAIR_MODE::SMALL_CROSS; break;
    case SHAPE::FULLSCREEN_CROSS:    style.mode = KIGFX::CROSS_HAIR_MODE::FULLSCREEN_CROSS; break;
    case SHAPE::FULLSCREEN_DIAGONAL: style.mode = KIGFX::CROSS_HAIR_MODE::FULLSCREEN_DIAGONAL; break;
    }

    const bool onGrid = aSettings.m_CursorSnapModifier == PLUS_SETTINGS::SNAP_MODIFIER::SHIFT && aContext.shiftDown;

    if( aSettings.m_CursorMotion != PLUS_SETTINGS::CURSOR_MOTION::FREE || onGrid || aContext.menuOpen )
        return style;

    style.free = true;
    style.system = aSettings.m_SystemCursor;

    // These use the mouse position itself, so the snapped position means nothing to them
    const bool usesMousePosition = isTool( PCB_ACTIONS::ripupTool ) || isTool( PCB_ACTIONS::changeTool )
                                   || isTool( PCB_ACTIONS::showTool ) || isTool( PCB_ACTIONS::localRatsnestTool )
                                   || isTool( ACTIONS::deleteTool ) || isTool( ACTIONS::zoomTool );

    style.landingDot = aSettings.m_LandingDot && aContext.toolShowsCursor && !usesMousePosition;

    return style;
}

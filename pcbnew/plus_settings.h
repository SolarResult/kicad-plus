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

#ifndef PLUS_SETTINGS_H
#define PLUS_SETTINGS_H

/**
 * The settings of the KiCad Plus tools in the board editor (Preferences > PCB Editor > KiCad Plus).
 *
 * They are stored under "plus." in pcbnew.json; the ids of the "new" dots are the same paths.
 */
struct PLUS_SETTINGS
{
    enum class CURSOR_MOTION : int
    {
        FREE = 0, ///< The crosshair follows the mouse; only the edit itself is snapped
        SNAPPED   ///< The crosshair jumps from grid point to grid point (stock KiCad)
    };

    enum class SNAP_MODIFIER : int
    {
        NONE = 0,
        SHIFT ///< Holding shift puts a free crosshair on the grid
    };

    enum class CURSOR_SHAPE : int
    {
        STANDARD = 0, ///< As chosen in the display options
        HIDDEN,
        SMALL_CROSS,
        FULLSCREEN_CROSS,
        FULLSCREEN_DIAGONAL
    };

    enum class RIGHT_CLICK : int
    {
        FLIP = 0, ///< Only swap straight-first and diagonal-first
        FLIP_THEN_NEXT ///< First the other order, then the next type of corner
    };

    enum class STUB_MODE : int
    {
        OFF = 0,
        ON_ENTER, ///< Enter marks the stub, delete removes it
        AUTOMATIC ///< The stub is marked as soon as the track is finished
    };

    CURSOR_MOTION m_CursorMotion = CURSOR_MOTION::FREE;
    bool          m_SystemCursor = true; ///< A small free crosshair is the mouse cursor itself
    SNAP_MODIFIER m_CursorSnapModifier = SNAP_MODIFIER::SHIFT;
    bool          m_LandingDot = true; ///< Mark where a click will land if the crosshair is free

    CURSOR_SHAPE m_CursorDefault = CURSOR_SHAPE::STANDARD;
    CURSOR_SHAPE m_CursorRoute = CURSOR_SHAPE::STANDARD;
    CURSOR_SHAPE m_CursorRipup = CURSOR_SHAPE::HIDDEN;
    CURSOR_SHAPE m_CursorChange = CURSOR_SHAPE::STANDARD;
    CURSOR_SHAPE m_CursorShow = CURSOR_SHAPE::HIDDEN;

    RIGHT_CLICK m_RightClick = RIGHT_CLICK::FLIP_THEN_NEXT;
    STUB_MODE   m_StubMode = STUB_MODE::ON_ENTER;
    int         m_StubDistanceMM = 25;

    int  m_RipupHitPercent = 150; ///< Width of the clickable area, relative to the track width
    int  m_ShowHitPercent = 150;
    bool m_ShowHover = true; ///< Slightly highlight what a click with the show tool would show

    bool m_HatchCollisions = true; ///< Hatch the overlap of colliding copper
};

#endif // PLUS_SETTINGS_H

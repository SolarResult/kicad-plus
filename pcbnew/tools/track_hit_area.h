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

#ifndef TRACK_HIT_AREA_H
#define TRACK_HIT_AREA_H

#include <math/vector2d.h>

class BOARD;
class BOARD_ITEM;

/**
 * The clickable area of tracks, which can be wider than the copper.
 *
 * Its width is a percentage of the width of the track: 150 adds a quarter of the width on each
 * side.  It never gets smaller than the normal tolerance, and other items just have that.
 */
namespace TRACK_HIT_AREA
{
/// @return how far (in internal units) from the copper of \a aItem a click still hits it.
int Tolerance( const BOARD_ITEM* aItem, int aWidthPercent, int aMinTolerance );

/// @return the largest tolerance of all tracks on the board.
int LargestTolerance( const BOARD& aBoard, int aWidthPercent, int aMinTolerance );

/// @return true if \a aPos is in the clickable area of \a aItem.
bool Hits( const BOARD_ITEM* aItem, const VECTOR2I& aPos, int aWidthPercent, int aMinTolerance );
} // namespace TRACK_HIT_AREA

#endif // TRACK_HIT_AREA_H

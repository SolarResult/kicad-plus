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

#ifndef COPPER_COLLISIONS_H
#define COPPER_COLLISIONS_H

#include <functional>
#include <vector>

#include <geometry/shape_poly_set.h>
#include <lset.h>

class BOARD;
class BOARD_ITEM;
class ZONE;

/**
 * Two copper items of different nets which overlap, or which are too close to each other.
 */
struct COPPER_COLLISION
{
    BOARD_ITEM*    m_ItemA = nullptr;
    BOARD_ITEM*    m_ItemB = nullptr;
    LSET           m_Layers;          ///< The layers on which m_Area is the same
    bool           m_Overlap = false; ///< The copper itself overlaps

    /// The common copper, or for a clearance violation what the items have in common when each is
    /// inflated by half the clearance.
    SHAPE_POLY_SET m_Area;
};


/**
 * Finds colliding copper by the rules of the DRC clearance test, but without running the DRC and
 * for the given items only.
 */
namespace COPPER_COLLISIONS
{
using ZONE_FILTER = std::function<bool( const ZONE* )>;

/// @return the copper items in \a aItem: the item itself, or the pads and graphics of a footprint.
std::vector<BOARD_ITEM*> CopperItems( BOARD_ITEM* aItem );

/**
 * Find what \a aItems collide with.  Zone fills are left out, because they are out of date as soon
 * as something next to them changes.
 *
 * @param aItems are copper items, see CopperItems().
 */
std::vector<COPPER_COLLISION> Find( BOARD& aBoard, const std::vector<BOARD_ITEM*>& aItems );

/**
 * Find all collisions on the board.
 *
 * @param aUseFill tells if the fill of a zone can be trusted.
 */
std::vector<COPPER_COLLISION> FindAll( BOARD& aBoard, const ZONE_FILTER& aUseFill );
} // namespace COPPER_COLLISIONS

#endif // COPPER_COLLISIONS_H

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

#ifndef KIGFX_CROSSHAIR_H
#define KIGFX_CROSSHAIR_H

#include <optional>

#include <gal/gal_display_options.h>
#include <math/vector2d.h>

namespace KIGFX
{

/**
 * How a canvas shows its crosshair.  The default is the crosshair of the display options at the
 * position the tools use.
 */
struct CROSSHAIR_STYLE
{
    bool free = false;       ///< Follow the mouse instead of the (snapped) position the tools use
    bool landingDot = false; ///< Mark the position the tools use while the crosshair is elsewhere
    bool system = false;     ///< Let the window system draw a small free crosshair as its mouse cursor
    bool hidden = false;

    std::optional<CROSS_HAIR_MODE> mode; ///< Instead of the shape in the display options

    bool operator==( const CROSSHAIR_STYLE& aOther ) const = default;
};


/**
 * What a frame draws for the crosshair, in world coordinates.
 */
struct CROSSHAIR
{
    VECTOR2D                       position;
    std::optional<VECTOR2D>        landingDot;
    std::optional<CROSS_HAIR_MODE> mode;
    bool                           hidden = false;

    bool operator==( const CROSSHAIR& aOther ) const = default;
};

} // namespace KIGFX

#endif // KIGFX_CROSSHAIR_H

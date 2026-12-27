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

#ifndef PLUS_CROSSHAIR_H
#define PLUS_CROSSHAIR_H

#include <string>

#include <gal/crosshair.h>
#include <plus_settings.h>

/**
 * What the crosshair of the board editor depends on besides the settings.
 */
struct PLUS_CROSSHAIR_CONTEXT
{
    std::string toolName;             ///< TOOLS_HOLDER::CurrentToolName()
    bool        dragsTracks = false;  ///< The router is at work without a routing tool, for a drag
    bool        toolShowsCursor = false; ///< The tool asked for a crosshair
    bool        menuOpen = false;     ///< A context menu holds the cursor where it was opened
    bool        shiftDown = false;
};

/**
 * Decide how the crosshair is shown, for every tool of the board editor.
 */
KIGFX::CROSSHAIR_STYLE PlusCrosshairStyle( const PLUS_SETTINGS& aSettings, const PLUS_CROSSHAIR_CONTEXT& aContext );

#endif // PLUS_CROSSHAIR_H

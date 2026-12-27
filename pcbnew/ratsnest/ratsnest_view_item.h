/*
 * This program source code file is part of KICAD, a free EDA CAD application.
 *
 * Copyright (C) 2013 CERN
 * Copyright The KiCad Developers, see AUTHORS.txt for contributors.
 *
 * @author Maciej Suminski <maciej.suminski@cern.ch>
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

/**
 * @brief Class that draws missing connections on a PCB.
 */

#ifndef RATSNEST_VIEW_ITEM_H
#define RATSNEST_VIEW_ITEM_H

#include <memory>
#include <set>
#include <eda_item.h>
#include <layer_ids.h>
#include <lset.h>
#include <math/box2.h>
#include <math/vector2d.h>
#include <project/net_settings.h>

class GAL;
class CONNECTIVITY_DATA;
class CN_EDGE;
class PCBNEW_SETTINGS;

namespace KIGFX
{
class PCB_RENDER_SETTINGS;
class VIEW;
}


/**
 * Decides which static ratsnest lines are on display.
 *
 * Shared by the drawing code and by tools which need to know what the user can see.
 */
struct RATSNEST_FILTER
{
    bool          m_ShowGlobal = true;          ///< Global ratsnest is switched on
    bool          m_OnlyVisibleLayers = false;  ///< Both ends must be on a visible layer
    LSET          m_VisibleLayers;              ///< Only used with m_OnlyVisibleLayers
    std::set<int> m_HiddenNets;                 ///< Nets with their ratsnest hidden
    std::set<int> m_ShownNets;                  ///< Nets displayed regardless of all of the above

    bool IsNetDisplayed( int aNetCode ) const
    {
        return m_ShownNets.contains( aNetCode ) || !m_HiddenNets.contains( aNetCode );
    }

    /**
     * @return true if @a aEdge has two valid ends and was not excluded by the user.
     */
    static bool IsEdgeValid( const CN_EDGE& aEdge );

    /**
     * @return true if @a aEdge, belonging to net @a aNetCode, is on display.
     */
    bool IsEdgeDisplayed( int aNetCode, const CN_EDGE& aEdge ) const;
};


class RATSNEST_VIEW_ITEM : public EDA_ITEM
{
public:
    /**
     * The lines an item draws. A retained scene caches the board's lines apart from those of
     * moving items, which change every frame.
     */
    enum class PART
    {
        ALL,
        BOARD,
        LOCAL
    };

    /** The local part is drawn on a UI layer, which every canvas keeps on its overlay */
    static constexpr int LOCAL_LAYER = static_cast<int>( LAYER_UI_START ) + 2;

    RATSNEST_VIEW_ITEM( std::shared_ptr<CONNECTIVITY_DATA> aData, PART aPart = PART::ALL );

    const BOX2I ViewBBox() const override;

    void ViewDraw( int aLayer, KIGFX::VIEW* aView ) const override;

    std::vector<int> ViewGetLayers() const override;

    /**
     * Return true when a ratsnest line between @a aSource and @a aTarget can contribute to
     * @a aViewport.
     *
     * The ratsnest is a single entry in the #VIEW R-tree with an infinite bounding box, so the
     * view's own spatial culling stops at the item and never reaches the individual lines.  They
     * are tested here instead.
     *
     * @param aSource is one end of the line in world coordinates.
     * @param aTarget is the other end of the line in world coordinates.
     * @param aViewport is the world coordinate area being repainted.
     * @param aCurved is true when the line is drawn as a curve, which bulges off its chord.
     * @return true if the line has to be drawn.
     */
    static bool LineInViewport( const VECTOR2I& aSource, const VECTOR2I& aTarget,
                                const BOX2D& aViewport, bool aCurved );

    /**
     * Return the doubled Bezier control point used to bow a curved ratsnest line.
     */
    static VECTOR2D CurveControlPoint( const VECTOR2D& aSource, const VECTOR2D& aTarget );

    /**
     * Return true when an input to the board's lines other than connectivity has changed since the
     * last call, or the last draw found the connectivity locked and drew nothing.
     */
    bool BoardInputsChanged( KIGFX::VIEW* aView );

    const std::shared_ptr<CONNECTIVITY_DATA>& GetConnectivity() const { return m_data; }

    /**
     * Return the distance from @a aPoint to a ratsnest line, as it is drawn.
     *
     * @param aCurved is true when the line is drawn as a curve.
     */
    static double DistanceToLine( const VECTOR2D& aPoint, const VECTOR2I& aSource,
                                  const VECTOR2I& aTarget, bool aCurved );

    /**
     * Build the filter matching the current display settings.
     */
    static RATSNEST_FILTER MakeFilter( const PCBNEW_SETTINGS&            aCfg,
                                       const KIGFX::PCB_RENDER_SETTINGS& aRenderSettings,
                                       const KIGFX::VIEW&                aView );

    bool HitTest( const VECTOR2I& aPoint, int aAccuracy = 0 ) const override
    {
        return false;   // Not selectable
    }

#if defined(DEBUG)
    void Show( int x, std::ostream& st ) const override { }
#endif

    virtual wxString GetClass() const override
    {
        return wxT( "RATSNEST_VIEW_ITEM" );
    }

protected:
    std::shared_ptr<CONNECTIVITY_DATA> m_data;      ///< Object containing ratsnest data.
    PART                               m_part;
    size_t                             m_boardInputs = 0;   /**< see BoardInputsChanged() */
    mutable bool                       m_drawSkipped = false;
};


#endif /* RATSNEST_VIEW_ITEM_H */

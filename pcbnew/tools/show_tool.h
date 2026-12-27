/*
 * This program source code file is part of KiCad, a free EDA CAD application.
 *
 * Copyright (C) 2015 CERN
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
 * along with this program; if not, you may find one here:
 * http://www.gnu.org/licenses/old-licenses/gpl-2.0.html
 * or you may search the http://www.gnu.org website for the version 2 license,
 * or you may write to the Free Software Foundation, Inc.,
 * 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301, USA
 */

#ifndef SHOW_TOOL_H
#define SHOW_TOOL_H

#include <memory>
#include <optional>
#include <set>
#include <vector>

#include <kiid.h>
#include <math/box2.h>
#include <math/vector2d.h>
#include <wx/string.h>

#include <tools/pcb_tool_base.h>

class BOARD;
class BOARD_CONNECTED_ITEM;
class CONNECTIVITY_DATA;
class FOOTPRINT;
class SHOW_HOVER_ITEM;
class wxMouseEvent;
struct RATSNEST_FILTER;

namespace KIGFX
{
class PCB_RENDER_SETTINGS;
}


/**
 * What the Show tool currently has lit: whole nets and individual components.
 */
class SHOW_SET
{
public:
    /**
     * Show a net.
     *
     * @param aToggle true to add the net to, or remove it from, what is already shown; false to
     *                show only this net.
     */
    void PickNet( int aNetCode, bool aToggle );

    /// Show a component.  See PickNet().
    void PickFootprint( const KIID& aFootprint, bool aToggle );

    void AddNet( int aNetCode );
    void AddFootprint( const KIID& aFootprint ) { m_footprints.insert( aFootprint ); }

    void Clear();
    bool Empty() const { return m_nets.empty() && m_footprints.empty(); }

    const std::set<int>&  Nets() const { return m_nets; }
    const std::set<KIID>& Footprints() const { return m_footprints; }

    /// Nets whose airwires are to be shown: the shown nets and every net on a shown component.
    std::set<int> AirwireNets( const BOARD& aBoard ) const;

    /// Resolve the shown components; those which no longer exist are skipped.
    std::vector<FOOTPRINT*> ResolveFootprints( const BOARD& aBoard ) const;

private:
    std::set<int>  m_nets;
    std::set<KIID> m_footprints;
};


/**
 * Applies a #SHOW_SET to the board and render settings, and puts everything back afterwards.
 */
class SHOW_HIGHLIGHT
{
public:
    /// Remember the current highlight, to be put back by Restore().
    void Capture( const BOARD& aBoard, const KIGFX::PCB_RENDER_SETTINGS& aSettings );

    /**
     * Light up @a aSet and nothing else.
     *
     * @return the footprints whose brightness changed and need to be redrawn.
     */
    std::vector<FOOTPRINT*> Apply( BOARD& aBoard, KIGFX::PCB_RENDER_SETTINGS& aSettings,
                                   const SHOW_SET& aSet );

    /**
     * Put back the highlight found by Capture().
     *
     * @return the footprints whose brightness changed and need to be redrawn.
     */
    std::vector<FOOTPRINT*> Restore( BOARD& aBoard, KIGFX::PCB_RENDER_SETTINGS& aSettings );

    /// Forget everything, for when the board was replaced.
    void Discard();

private:
    std::vector<FOOTPRINT*> clearBrightened( BOARD& aBoard );

    bool           m_settingsEnabled = false;
    std::set<int>  m_settingsNets;
    bool           m_boardEnabled = false;
    std::set<int>  m_boardNets;
    std::set<KIID> m_brightened;       ///< Items brightened by us, and not by somebody else
};


struct SHOW_AIRWIRE_HIT
{
    int    m_NetCode = 0;
    double m_Distance = 0.0;      ///< Distance to the airwire, in internal units
};


struct SHOW_PICK
{
    int        m_NetCode = 0;     ///< 0 for none
    FOOTPRINT* m_Footprint = nullptr;

    bool Empty() const { return m_NetCode <= 0 && !m_Footprint; }
};


/**
 * The nets that can be meant by the copper under the cursor; 0 if there is none.
 */
struct SHOW_NETS_AT
{
    int m_Item = 0;   ///< Pad, via, track or graphic under the cursor, or very close to it
    int m_Margin = 0; ///< Track which is only hit because its clickable area is wider than its copper
};


struct SHOW_NAME_RESULT
{
    SHOW_SET              m_Set;
    std::vector<wxString> m_NotFound;
};


struct SHOW_STATS
{
    int    m_UnroutedAirwires = 0;
    double m_RoutedLength = 0.0;  ///< Sum of all track and arc lengths, in internal units
    int    m_PadCount = 0;
};


/**
 * The parts of the Show tool which do not depend on a user interface.
 */
namespace SHOW_LOGIC
{
/**
 * Find the displayed airwire nearest to @a aPosition.
 *
 * @param aTolerance is the largest distance accepted, in internal units.
 * @param aCurved is true when the ratsnest is drawn with curved lines.
 */
std::optional<SHOW_AIRWIRE_HIT> HitTestAirwires( CONNECTIVITY_DATA&     aConnectivity,
                                                 const RATSNEST_FILTER& aFilter,
                                                 const VECTOR2D& aPosition, double aTolerance,
                                                 bool aCurved );

/**
 * Decide which of the things under the cursor is meant.
 *
 * An airwire clicked right on the line wins from everything.  Next are pads, vias and tracks,
 * airwires close to the cursor, components, tracks of which just the widened clickable area is
 * hit, and finally zones, which would otherwise make everything on top of a copper pour unreachable.
 *
 * @param aOnLineDistance is the distance up to which an airwire is considered hit exactly.
 * @param aItemNet is the net of the pad, via or track under the cursor, 0 if none.
 * @param aZoneNet is the net of the zone under the cursor, 0 if none.
 * @param aMarginNet is the net of a track that is only hit in its margin, 0 if none.
 */
SHOW_PICK ResolvePick( const std::optional<SHOW_AIRWIRE_HIT>& aAirwire, double aOnLineDistance,
                       int aItemNet, FOOTPRINT* aFootprint, int aZoneNet, int aMarginNet = 0 );

/**
 * Find the nets of the pads, vias, tracks and graphics at a position.
 *
 * What is really under the cursor goes before what is merely close to it, and in the margin of
 * several tracks the nearest one counts.
 *
 * @param aItems are the candidates, the preferred ones first.
 * @param aTolerance is how far from its copper an item still counts as hit.
 * @param aTrackWidthPercent is the width of the clickable area of tracks, see TRACK_HIT_AREA.
 */
SHOW_NETS_AT FindNets( const std::vector<const BOARD_CONNECTED_ITEM*>& aItems,
                       const VECTOR2I& aPosition, int aTolerance, int aTrackWidthPercent );

/// Split typed text at white space.  Double quotes keep a name with spaces together.
std::vector<wxString> SplitNames( const wxString& aText );

/**
 * Look up nets and reference designators.
 *
 * Case is ignored and * and ? are wildcards.  Nets can be given by their full name or without
 * the sheet path; a name which is the full name of a net selects only that net.
 */
SHOW_NAME_RESULT FindByName( const BOARD& aBoard, const wxString& aText );

SHOW_STATS ComputeStats( const BOARD& aBoard, const std::set<int>& aNets );

/**
 * Return the area to zoom to in order to see everything in @a aSet.
 *
 * @return nothing if each shown net and component is at least partly inside @a aViewport.
 */
std::optional<BOX2I> AreaToReveal( const BOARD& aBoard, const SHOW_SET& aSet,
                                   const BOX2I& aViewport );
} // namespace SHOW_LOGIC


/**
 * Eagle-style Show: click on an airwire, copper item or component, or type a name, to light up
 * the net or component together with its airwires.
 */
class SHOW_TOOL : public PCB_TOOL_BASE
{
public:
    SHOW_TOOL();
    ~SHOW_TOOL() override;

    /// @copydoc TOOL_INTERACTIVE::Init()
    bool Init() override;

    /// @copydoc TOOL_INTERACTIVE::Reset()
    void Reset( RESET_REASON aReason ) override;

    /// Tool main loop.
    int Run( const TOOL_EVENT& aEvent );

private:
    KIGFX::PCB_RENDER_SETTINGS* renderSettings() const;

    SHOW_PICK pick( const VECTOR2D& aPosition ) const;
    void      showByName();

    /// Slightly highlight what a click at \a aPosition would show, unless that is shown already.
    void updateHover( const VECTOR2D& aPosition );
    void clearHover();
    void onMouseLeave( wxMouseEvent& aEvent );
    void      reveal();

    /// Light up m_shown and report about it.
    void apply();
    void restore();
    void redraw( const std::vector<FOOTPRINT*>& aFootprints );
    void updateMsgPanel();

    /// @copydoc TOOL_INTERACTIVE::setTransitions()
    void setTransitions() override;

    SHOW_SET       m_shown;
    SHOW_HIGHLIGHT m_highlight;
    wxString       m_lastNames;       ///< Most recently typed names, offered again next time
    bool           m_running;

    std::unique_ptr<SHOW_HOVER_ITEM> m_hoverItem;

    /// The net and component that the hover belongs to, so that moving along an item does no work.
    /// Unset if it has to be worked out again.
    std::optional<std::pair<int, KIID>> m_hoverKey;
};

#endif // SHOW_TOOL_H

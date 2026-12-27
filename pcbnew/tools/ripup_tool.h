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

#ifndef RIPUP_TOOL_H
#define RIPUP_TOOL_H

#include <functional>
#include <memory>
#include <optional>
#include <set>
#include <vector>

#include <kiid.h>
#include <layer_ids.h>
#include <lset.h>
#include <math/vector2d.h>
#include <geometry/shape_poly_set.h>
#include <tools/pcb_tool_base.h>

class BOARD;
class BOARD_COMMIT;
class BOARD_CONNECTED_ITEM;
class BOARD_ITEM;
class CONNECTIVITY_DATA;
class RIPUP_PREVIEW_ITEM;
class SHAPE;
class STATUS_TEXT_POPUP;


/**
 * How far a ripup reaches.  Every further click at the same spot moves one stage up.
 */
enum class RIPUP_STAGE
{
    SEGMENT,  ///< Only the clicked segment, arc, via or tuning pattern
    JUNCTION, ///< Everything up to the next junction, via or pad in both directions.  Vias that
              ///< merely change layer are passed on request, see RIPUP_TOOL::CollectConnected().
    PAD,      ///< Everything up to the pads
    NET,      ///< All routing of the net
    DONE      ///< Nothing left
};


/**
 * Restrictions on what may be ripped up.  An unset function allows everything.
 */
struct RIPUP_FILTER
{
    /// Selection filter.  Copper that fails is kept, and is not followed either.
    std::function<bool( BOARD_ITEM* )> m_PassesFilter;

    /// Entered group.  Copper out of scope is kept, but is followed.
    std::function<bool( BOARD_ITEM* )> m_InScope;
};


/**
 * What the next click would remove.
 */
struct RIPUP_STEP
{
    RIPUP_STAGE              m_Stage = RIPUP_STAGE::DONE;
    std::vector<BOARD_ITEM*> m_Items;           ///< Tracks, arcs, vias and whole generators
    int                      m_LockedCount = 0; ///< Items kept because they are locked
};


/**
 * What the canvas announces: the next click removes m_Click, and if that turns out to be a double
 * click it removes m_DoubleClick as well.
 */
struct RIPUP_PREVIEW
{
    RIPUP_STEP m_Click;
    RIPUP_STEP m_DoubleClick;
};


struct RIPUP_AIRWIRE
{
    int                   m_NetCode = 0;
    BOARD_CONNECTED_ITEM* m_Source = nullptr;
    BOARD_CONNECTED_ITEM* m_Target = nullptr;
    VECTOR2D              m_SourcePos;
    VECTOR2D              m_TargetPos;
    bool                  m_Curved = false;
};


/**
 * The state of clicking repeatedly at one spot.
 *
 * All stages are worked out when the first click lands, because the clicked copper that connects
 * them is gone after stage one.  Items are remembered by KIID, so a stale entry is harmless.
 *
 * The spot is not a point: it is the zone around all copper of the first stage, and around the
 * airwire if that is what was clicked.  This geometry is copied, because the copper is gone.
 */
class RIPUP_ESCALATION
{
public:
    /// Within this distance (in pixels) of the first click it is always the same spot.
    static constexpr double SAME_SPOT_PIXELS = 4.0;

    /// Up to this distance (in pixels) from the copper of the first stage it is the same spot,
    /// unless the cursor is on other copper.
    static constexpr double LEAVE_SPOT_PIXELS = 20.0;

    /**
     * @param aSeeds is the copper that the first click removes.
     * @param aNetCodes are the nets that the last stage removes.
     * @param aThroughVias lets the junction stage pass vias that merely change layer.
     * @param aLastStage leaves out the stages beyond it, which is cheaper if only a preview of
     *                   the first double click is needed.
     */
    RIPUP_ESCALATION( BOARD* aBoard, const RIPUP_FILTER& aFilter,
                      const std::vector<BOARD_ITEM*>& aSeeds, const std::set<int>& aNetCodes,
                      const VECTOR2D& aOrigin, bool aThroughVias = false,
                      RIPUP_STAGE aLastStage = RIPUP_STAGE::NET );

    /// Make the zone around \a aAirwire part of the spot.
    void SetAirwire( const RIPUP_AIRWIRE& aAirwire );

    /// Change the option.  This has no effect once the junction stage has been executed.
    void SetThroughVias( bool aThroughVias );

    /**
     * Return what the next click removes.  Later stages which would not remove anything are
     * skipped, so that every click has a visible effect.  The first stage is never skipped.
     */
    RIPUP_STEP NextStep() const;

    /**
     * Return what the second half of a double click removes, after its first half was executed.
     *
     * A double click that starts an escalation never goes beyond the junction stage.  One that
     * continues an escalation is simply two clicks.
     */
    RIPUP_STEP DoubleClickStep() const;

    /// @return what the next click removes, and what a double click would add to that.
    RIPUP_PREVIEW Preview() const;

    /// Mark \a aStep as executed.
    void Advance( const RIPUP_STEP& aStep );

    /**
     * Decide if a click continues this escalation.
     *
     * @param aWorldPerPixel is the size of a screen pixel in board units.
     * @param aHit is the rippable copper right under the cursor, if any.
     */
    bool IsSameSpot( const VECTOR2D& aPos, double aWorldPerPixel, const BOARD_ITEM* aHit ) const;

    /// @return true if the cursor is not near the copper or airwire of the first stage any more.
    bool HasLeftSpot( const VECTOR2D& aPos, double aWorldPerPixel ) const;

private:
    void addTo( std::vector<KIID>& aStage, const std::set<BOARD_ITEM*>& aUnits );

    /// @return the ids that \a aStage adds to the stage before it.
    std::vector<KIID> idsOf( int aStage ) const;

    /// @return the first step from \a aFirst up to and including \a aLast that removes something.
    RIPUP_STEP findStep( int aFirst, RIPUP_STAGE aLast ) const;

    /// @return how far the second half of a double click may go after \a aClicks clicks.
    static RIPUP_STAGE doubleClickLimit( int aClicks );

    BOARD*                              m_board;
    VECTOR2D                            m_origin;
    int                                 m_next;
    int                                 m_clicks;     ///< Number of executed steps
    bool                                m_throughVias;
    std::vector<std::vector<KIID>>      m_stages;     ///< What each stage adds to the previous one
    std::vector<KIID>                   m_behindVias; ///< Junction stage if m_throughVias, or else pad
    std::set<KIID>                      m_known;      ///< Everything in the stages
    std::vector<std::shared_ptr<SHAPE>> m_shapes;     ///< Copies of the copper of the first stage
    std::optional<RIPUP_AIRWIRE>        m_airwire;    ///< Only for its geometry
};


/**
 * What the canvas shows of the ratsnest, see RATSNEST_VIEW_ITEM::ViewDraw().
 */
struct RIPUP_RATSNEST_VIEW
{
    bool          m_ShowGlobal = true;
    bool          m_Curved = false;
    bool          m_OnlyVisibleLayers = false;
    LSET          m_VisibleLayers;
    std::set<int> m_HiddenNets;
};


/**
 * Eagle-style "Ripup" tool: choose the tool first, then click items.
 *
 * Each click at the same spot goes one RIPUP_STAGE further, a double click counts as two clicks
 * but stops at the junction stage when it is the start.  Airwires can be clicked as well, which rips
 * up the copper attached to their ends.
 *
 * What the next click removes is brightened, and what a double click adds is outlined.
 */
class RIPUP_TOOL : public PCB_TOOL_BASE
{
public:
    RIPUP_TOOL();
    ~RIPUP_TOOL() override;

    bool Init() override;
    void Reset( RESET_REASON aReason ) override;

    /// Tool main loop.
    int Run( const TOOL_EVENT& aEvent );

    /// Toggle whether the junction stage passes vias that merely change layer.
    int ToggleThroughVias( const TOOL_EVENT& aEvent );

    // The functions below hold the logic of the tool and do not need a GUI.

    /// @return the generator (e.g. tuning pattern) that owns \a aItem, or else \a aItem itself.
    static BOARD_ITEM* RipupUnit( BOARD_ITEM* aItem );

    /**
     * Collect \a aSeeds and the copper connected to them.
     *
     * @param aStage is either JUNCTION or PAD.
     * @param aThroughVias lets JUNCTION pass a via that joins exactly two tracks on different
     *                     layers and nothing else.  That via is collected too.
     */
    static std::set<BOARD_ITEM*> CollectConnected( BOARD* aBoard, const RIPUP_FILTER& aFilter,
                                                   const std::vector<BOARD_ITEM*>& aSeeds,
                                                   RIPUP_STAGE aStage, bool aThroughVias = false );

    /// Collect all tracks, arcs and vias of the given nets.
    static std::set<BOARD_ITEM*> CollectNets( BOARD* aBoard, const RIPUP_FILTER& aFilter,
                                              const std::set<int>& aNetCodes );

    /// @return the nets of the given items, without the "no net" code.
    static std::set<int> NetCodes( const std::vector<BOARD_ITEM*>& aItems );

    /// Choose the item the user most likely means when several are under the cursor.
    static BOARD_ITEM* PickBest( const std::vector<BOARD_ITEM*>& aItems, const VECTOR2I& aPos,
                                 PCB_LAYER_ID aActiveLayer );

    /// Find the nearest drawn ratsnest line within \a aMaxDistance of \a aPos.
    static std::optional<RIPUP_AIRWIRE> FindAirwire( CONNECTIVITY_DATA&         aConnectivity,
                                                     const RIPUP_RATSNEST_VIEW& aView,
                                                     const VECTOR2D& aPos, double aMaxDistance );

    /// @return the tracks, arcs, vias and generators attached to the ends of \a aAirwire.
    static std::vector<BOARD_ITEM*> AirwireSeeds( BOARD* aBoard, const RIPUP_FILTER& aFilter,
                                                  const RIPUP_AIRWIRE& aAirwire );

    /// @return true if \a aPos is on the copper of \a aUnit, or within \a aMaxDistance of it.
    static bool IsOnCopper( BOARD_ITEM* aUnit, const VECTOR2D& aPos, double aMaxDistance );

    /**
     * Outline the copper that a double click adds.
     *
     * @param aBright is the copper that is brightened, and keeps its own look where they overlap
     *                on the same layer.
     */
    static SHAPE_POLY_SET PreviewOutline( const std::vector<BOARD_ITEM*>& aItems,
                                          const std::vector<BOARD_ITEM*>& aBright );

    /// Stage the removal of \a aItems, generators including their children.
    static void StageRemoval( BOARD_COMMIT& aCommit, const std::vector<BOARD_ITEM*>& aItems );

private:
    void setTransitions() override;

    RIPUP_FILTER        makeFilter() const;
    RIPUP_RATSNEST_VIEW ratsnestView() const;
    double              worldPerPixel() const;

    /**
     * Find the rippable copper under the cursor.
     *
     * @param aGrouped is set if there is only copper in a group that has not been entered.
     */
    BOARD_ITEM* pickCopper( const VECTOR2D& aPos, bool& aGrouped ) const;

    /// Find the visible airwire under the cursor.
    std::optional<RIPUP_AIRWIRE> pickAirwire( const VECTOR2D& aPos ) const;

    /// Start an escalation for the copper or else the airwire under the cursor.
    std::unique_ptr<RIPUP_ESCALATION> start( const VECTOR2D& aPos, BOARD_ITEM* aHit,
                                             const std::optional<RIPUP_AIRWIRE>& aAirwire,
                                             RIPUP_STAGE aLastStage ) const;

    /// Drop the escalation if the cursor has left its spot.
    void checkSpot( const VECTOR2D& aPos, BOARD_ITEM* aHit );

    void handleClick( const VECTOR2D& aPos, bool aIsDoubleClick );
    void updateHighlight( const VECTOR2D& aPos );
    void setHighlight( const RIPUP_PREVIEW& aPreview );
    void showStatus( const wxString& aText );

    std::unique_ptr<RIPUP_ESCALATION>  m_escalation;
    bool                               m_running;     ///< Run() is waiting for events
    VECTOR2D                           m_menuPos;     ///< Where the context menu was opened
    bool                               m_mergeUndo;   ///< The next double click joins the last undo step
    std::vector<KIID>                  m_highlighted; ///< Brightened items

    /// What the highlight belongs to, so that moving the mouse along an item does no work.  Unset if
    /// it has to be worked out again.
    std::optional<std::vector<KIID>>   m_highlightKey;

    std::unique_ptr<RIPUP_PREVIEW_ITEM> m_previewItem; ///< Outline of what a double click adds
    std::unique_ptr<STATUS_TEXT_POPUP> m_statusPopup;
};

#endif // RIPUP_TOOL_H

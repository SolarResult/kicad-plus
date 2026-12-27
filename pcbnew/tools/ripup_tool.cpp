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

#include "ripup_tool.h"

#include <algorithm>
#include <limits>
#include <map>
#include <tuple>
#include <unordered_map>

#include <board.h>
#include <board_commit.h>
#include <board_connected_item.h>
#include <collectors.h>
#include <connectivity/connectivity_algo.h>
#include <connectivity/connectivity_data.h>
#include <core/kicad_algo.h>
#include <gal/graphics_abstraction_layer.h>
#include <geometry/seg.h>
#include <geometry/shape.h>
#include <kiplatform/ui.h>
#include <pad.h>
#include <pcb_base_edit_frame.h>
#include <pcb_draw_panel_gal.h>
#include <pcb_generator.h>
#include <pcb_group.h>
#include <pcb_painter.h>
#include <pcb_track.h>
#include <pcbnew_settings.h>
#include <ratsnest/ratsnest_data.h>
#include <ratsnest/ratsnest_view_item.h>
#include <status_popup.h>
#include <tool/actions.h>
#include <tool/tool_manager.h>
#include <tools/pcb_actions.h>
#include <tools/pcb_selection_tool.h>
#include <tools/track_hit_area.h>
#include <tools/zone_filler_tool.h>
#include <view/view_controls.h>


/// How close (in pixels) the cursor has to be to copper or to an airwire.
static constexpr int HITTEST_THRESHOLD_PIXELS = 5;

/// How close (in pixels) other copper has to be to end an escalation.  This is less than above, so
/// that the gap left by the first click is easy to hit between neighbouring tracks.
static constexpr int DIRECT_HIT_PIXELS = 2;

/// Line width (in pixels) of the outline around what a double click adds.
static constexpr double PREVIEW_LINE_PIXELS = 1.0;

/// Half the size of the cross that is drawn for a zero length airwire, see ratsnest_view_item.cpp
static constexpr int AIRWIRE_CROSS_SIZE = 200000;


/**
 * A thin outline around the copper that a double click would remove as well.
 *
 * The copper itself keeps its color, so this is weaker than brightened copper.  The outline
 * contrasts with the background, so it stands out from normal copper whatever the layer colors are.
 * The polygons are a copy, so this never refers to the board.
 */
class RIPUP_PREVIEW_ITEM : public EDA_ITEM
{
public:
    RIPUP_PREVIEW_ITEM( SHAPE_POLY_SET&& aOutline ) :
            EDA_ITEM( NOT_USED ), // This item is never added to a BOARD so it needs no type
            m_outline( std::move( aOutline ) )
    {
    }

    const BOX2I ViewBBox() const override
    {
        // The line has a fixed width on the screen, so the extents depend on the zoom level
        BOX2I bbox;
        bbox.SetMaximum();
        return bbox;
    }

    std::vector<int> ViewGetLayers() const override { return { LAYER_GP_OVERLAY }; }

    void ViewDraw( int aLayer, KIGFX::VIEW* aView ) const override
    {
        KIGFX::GAL*              gal = aView->GetGAL();
        KIGFX::GAL_SCOPED_ATTRS  scopedAttrs( *gal, KIGFX::GAL_SCOPED_ATTRS::ALL_ATTRS );
        KIGFX::RENDER_SETTINGS*  settings = aView->GetPainter()->GetSettings();
        const KIGFX::COLOR4D     color = settings->IsBackgroundDark() ? KIGFX::COLOR4D( WHITE )
                                                                      : KIGFX::COLOR4D( BLACK );

        gal->SetIsStroke( true );
        gal->SetIsFill( false );
        gal->SetStrokeColor( color.WithAlpha( 0.6 ) );
        gal->SetLineWidth( PREVIEW_LINE_PIXELS / gal->GetWorldScale() );

        for( int i = 0; i < m_outline.OutlineCount(); ++i )
        {
            for( const SHAPE_LINE_CHAIN& contour : m_outline.CPolygon( i ) )
                gal->DrawPolyline( contour );
        }
    }

    wxString GetClass() const override { return wxT( "RIPUP_PREVIEW_ITEM" ); }

#if defined( DEBUG )
    void Show( int, std::ostream& ) const override {}
#endif

private:
    SHAPE_POLY_SET m_outline;
};


static bool isTrackSegment( const BOARD_ITEM* aItem )
{
    return aItem->Type() == PCB_TRACE_T || aItem->Type() == PCB_ARC_T;
}


static bool isRouting( const BOARD_ITEM* aItem )
{
    return isTrackSegment( aItem ) || aItem->Type() == PCB_VIA_T;
}


/// @return the routing in a rippable unit: the item itself, or the children of a generator.
static std::vector<BOARD_CONNECTED_ITEM*> routingOf( BOARD_ITEM* aUnit )
{
    std::vector<BOARD_CONNECTED_ITEM*> routing;

    if( isRouting( aUnit ) )
    {
        routing.push_back( static_cast<BOARD_CONNECTED_ITEM*>( aUnit ) );
    }
    else if( aUnit->Type() == PCB_GENERATOR_T )
    {
        for( BOARD_ITEM* child : static_cast<PCB_GENERATOR*>( aUnit )->GetBoardItems() )
        {
            if( isRouting( child ) )
                routing.push_back( static_cast<BOARD_CONNECTED_ITEM*>( child ) );
        }
    }

    return routing;
}


static bool isUnitLocked( BOARD_ITEM* aUnit )
{
    if( aUnit->IsLocked() )
        return true;

    for( const BOARD_CONNECTED_ITEM* item : routingOf( aUnit ) )
    {
        if( item->IsLocked() )
            return true;
    }

    return false;
}


static bool passesFilter( const RIPUP_FILTER& aFilter, BOARD_ITEM* aUnit )
{
    return !aFilter.m_PassesFilter || aFilter.m_PassesFilter( aUnit );
}


static bool isAllowed( const RIPUP_FILTER& aFilter, BOARD_ITEM* aUnit )
{
    return passesFilter( aFilter, aUnit ) && ( !aFilter.m_InScope || aFilter.m_InScope( aUnit ) );
}


/// @return the items of the same net which directly touch \a aItem.
static std::set<BOARD_CONNECTED_ITEM*> touchingItems( const CONNECTIVITY_DATA&    aConnectivity,
                                                      const BOARD_CONNECTED_ITEM* aItem )
{
    std::set<BOARD_CONNECTED_ITEM*> touching;

    for( CN_ITEM* cnItem : aConnectivity.GetConnectivityAlgo()->ItemEntry( aItem ).GetItems() )
    {
        for( CN_ITEM* connected : cnItem->ConnectedItems() )
        {
            if( connected->Valid() && connected->Parent() != aItem
                && connected->Parent()->GetNetCode() == aItem->GetNetCode() )
            {
                touching.insert( connected->Parent() );
            }
        }
    }

    return touching;
}


/**
 * One place where a track, arc or via is joined to other copper.  A track has one at each end,
 * plus one for everything that joins it halfway.  A via has just one.
 */
struct RIPUP_JOINT
{
    VECTOR2I                           m_Pos;
    std::vector<BOARD_CONNECTED_ITEM*> m_Routing; ///< Tracks, arcs and vias
    std::vector<BOARD_CONNECTED_ITEM*> m_Shapes;  ///< Copper graphics
    bool                               m_Halfway = false;
};


static std::vector<RIPUP_JOINT> findJoints( const BOARD_CONNECTED_ITEM*            aItem,
                                            const std::set<BOARD_CONNECTED_ITEM*>& aTouching )
{
    std::vector<RIPUP_JOINT> joints;

    auto addTo =
            []( RIPUP_JOINT& aJoint, BOARD_CONNECTED_ITEM* aOther )
            {
                if( isRouting( aOther ) )
                    aJoint.m_Routing.push_back( aOther );
                else if( aOther->Type() == PCB_SHAPE_T && !aOther->GetParentFootprint() )
                    aJoint.m_Shapes.push_back( aOther );
            };

    if( aItem->Type() == PCB_VIA_T )
    {
        joints.push_back( { aItem->GetPosition(), {}, {}, false } );

        for( BOARD_CONNECTED_ITEM* other : aTouching )
            addTo( joints[0], other );

        return joints;
    }

    const PCB_TRACK* track = static_cast<const PCB_TRACK*>( aItem );
    const VECTOR2I   ends[2] = { track->GetStart(), track->GetEnd() };

    joints.push_back( { ends[0], {}, {}, false } );
    joints.push_back( { ends[1], {}, {}, false } );

    for( BOARD_CONNECTED_ITEM* other : aTouching )
    {
        if( !isRouting( other ) )
        {
            for( int i = 0; i < 2; ++i )
            {
                if( other->HitTest( ends[i] ) )
                    addTo( joints[i], other );
            }

            continue;
        }

        // For a via both of these are its position
        const VECTOR2I otherEnds[2] = { static_cast<PCB_TRACK*>( other )->GetStart(),
                                        static_cast<PCB_TRACK*>( other )->GetEnd() };
        bool           joined = false;

        // Shared end points are the normal case, and they are not ambiguous on short segments
        for( int i = 0; i < 2; ++i )
        {
            if( ends[i] == otherEnds[0] || ends[i] == otherEnds[1] )
            {
                addTo( joints[i], other );
                joined = true;
            }
        }

        if( joined )
            continue;

        // Otherwise one of our ends lies somewhere on the other item
        for( int i = 0; i < 2; ++i )
        {
            if( other->HitTest( ends[i] ) )
            {
                addTo( joints[i], other );
                joined = true;
                break;
            }
        }

        if( joined )
            continue;

        // Or an end of the other item lies on us, which is a T-junction unless it is at our tip
        for( const VECTOR2I& otherEnd : otherEnds )
        {
            if( !track->HitTest( otherEnd ) )
                continue;

            for( int i = 0; i < 2 && !joined; ++i )
            {
                if( ( ends[i] - otherEnd ).EuclideanNorm() <= track->GetWidth() / 2 )
                {
                    addTo( joints[i], other );
                    joined = true;
                }
            }

            if( !joined )
            {
                joints.push_back( { otherEnd, {}, {}, true } );
                addTo( joints.back(), other );
                joined = true;
            }

            break;
        }
    }

    return joints;
}


/**
 * Tracks that meet in a pad are joined by the pad, so that is where the routing ends.  The
 * exception is a short segment that lies entirely inside the pad, on the way to its centre.
 */
static bool isPadBetween( const std::vector<PAD*>& aPads, const BOARD_CONNECTED_ITEM* aFrom,
                          const BOARD_CONNECTED_ITEM* aTo, const VECTOR2I& aPos )
{
    for( const PAD* pad : aPads )
    {
        // On their common layers only: a track on the far side of a via in a pad is not at that pad
        if( !( pad->GetLayerSet() & aFrom->GetLayerSet() & aTo->GetLayerSet() ).any()
            || !pad->HitTest( aPos ) )
        {
            continue;
        }

        if( pad->GetPosition() == aPos || !isTrackSegment( aTo ) )
            return true;

        const PCB_TRACK* track = static_cast<const PCB_TRACK*>( aTo );

        if( !pad->HitTest( track->GetStart() ) || !pad->HitTest( track->GetEnd() ) )
            return true;
    }

    return false;
}


/**
 * Find out if a via merely moves one track to another layer.
 *
 * @return all routing at the via, or nothing if the via is a junction.  That is the case if there are
 *         not exactly two tracks, if these are on the same layer, or if anything else is attached.
 */
static std::vector<BOARD_CONNECTED_ITEM*> layerChangeAt( const CONNECTIVITY_DATA&    aConnectivity,
                                                         const BOARD_CONNECTED_ITEM* aVia )
{
    std::vector<BOARD_CONNECTED_ITEM*> routing;
    std::vector<const PCB_TRACK*>      tracks;

    for( BOARD_CONNECTED_ITEM* other : touchingItems( aConnectivity, aVia ) )
    {
        // A pad, a zone, copper graphics or another via
        if( !isTrackSegment( other ) )
            return {};

        const PCB_TRACK* track = static_cast<const PCB_TRACK*>( other );

        routing.push_back( other );

        if( track->GetStart() == track->GetEnd() )
            continue;

        // A track that runs on past the via counts as two
        for( const RIPUP_JOINT& joint : findJoints( track, touchingItems( aConnectivity, track ) ) )
        {
            if( joint.m_Halfway && alg::contains( joint.m_Routing, aVia ) )
                return {};
        }

        tracks.push_back( track );
    }

    if( tracks.size() != 2 || tracks[0]->GetLayer() == tracks[1]->GetLayer() )
        return {};

    return routing;
}


static double centreDistance( const BOARD_ITEM* aItem, const VECTOR2I& aPos )
{
    if( aItem->Type() == PCB_TRACE_T )
    {
        const PCB_TRACK* track = static_cast<const PCB_TRACK*>( aItem );
        return SEG( track->GetStart(), track->GetEnd() ).Distance( aPos );
    }

    double distance = ( VECTOR2D( aPos ) - VECTOR2D( aItem->GetPosition() ) ).EuclideanNorm();

    if( aItem->Type() == PCB_ARC_T )
        distance = std::abs( distance - static_cast<const PCB_ARC*>( aItem )->GetRadius() );

    return distance;
}


static double distanceToSegment( const VECTOR2D& aPos, const VECTOR2D& aA, const VECTOR2D& aB )
{
    // Doubles, because the span between two board corners overflows an int
    const VECTOR2D span = aB - aA;
    const double   lengthSq = span.x * span.x + span.y * span.y;
    double         t = 0.0;

    if( lengthSq > 0.0 )
    {
        t = ( ( aPos.x - aA.x ) * span.x + ( aPos.y - aA.y ) * span.y ) / lengthSq;
        t = std::clamp( t, 0.0, 1.0 );
    }

    return ( aPos - ( aA + span * t ) ).EuclideanNorm();
}


static double distanceToAirwire( const VECTOR2D& aPos, const VECTOR2D& aSource,
                                 const VECTOR2D& aTarget, bool aCurved )
{
    if( aSource == aTarget )
    {
        const VECTOR2D down( AIRWIRE_CROSS_SIZE, AIRWIRE_CROSS_SIZE );
        const VECTOR2D up( AIRWIRE_CROSS_SIZE, -AIRWIRE_CROSS_SIZE );

        return std::min( distanceToSegment( aPos, aSource - down, aSource + down ),
                         distanceToSegment( aPos, aSource - up, aSource + up ) );
    }

    if( !aCurved )
        return distanceToSegment( aPos, aSource, aTarget );

    // The canvas draws a cubic Bezier with both control points in the same place
    constexpr int  steps = 32;
    const VECTOR2D control = RATSNEST_VIEW_ITEM::CurveControlPoint( aSource, aTarget );
    VECTOR2D       previous = aSource;
    double         best = std::numeric_limits<double>::max();

    for( int i = 1; i <= steps; ++i )
    {
        const double   t = static_cast<double>( i ) / steps;
        const double   u = 1.0 - t;
        const VECTOR2D point = aSource * ( u * u * u ) + control * ( 3.0 * u * t )
                               + aTarget * ( t * t * t );

        best = std::min( best, distanceToSegment( aPos, previous, point ) );
        previous = point;
    }

    return best;
}


/// @return the live items with the given ids.  Ids that are not on the board are left out.
static std::vector<BOARD_ITEM*> resolveRouting( BOARD* aBoard, const std::vector<KIID>& aIds )
{
    std::vector<BOARD_ITEM*> items;

    if( aIds.empty() )
        return items;

    // BOARD::ResolveItem() scans the entire board for each id that no longer exists
    std::unordered_map<KIID, BOARD_ITEM*> live;

    for( PCB_TRACK* track : aBoard->Tracks() )
        live[track->m_Uuid] = track;

    for( PCB_GENERATOR* generator : aBoard->Generators() )
        live[generator->m_Uuid] = generator;

    for( const KIID& id : aIds )
    {
        if( auto it = live.find( id ); it != live.end() )
            items.push_back( it->second );
    }

    return items;
}


RIPUP_ESCALATION::RIPUP_ESCALATION( BOARD* aBoard, const RIPUP_FILTER& aFilter,
                                    const std::vector<BOARD_ITEM*>& aSeeds,
                                    const std::set<int>& aNetCodes, const VECTOR2D& aOrigin,
                                    bool aThroughVias, RIPUP_STAGE aLastStage ) :
        m_board( aBoard ),
        m_origin( aOrigin ),
        m_next( 0 ),
        m_clicks( 0 ),
        m_throughVias( aThroughVias ),
        m_stages( static_cast<size_t>( RIPUP_STAGE::DONE ) )
{
    std::set<BOARD_ITEM*> seeds;

    for( BOARD_ITEM* seed : aSeeds )
    {
        BOARD_ITEM* unit = RIPUP_TOOL::RipupUnit( seed );

        if( isAllowed( aFilter, unit ) )
            seeds.insert( unit );
    }

    addTo( m_stages[static_cast<size_t>( RIPUP_STAGE::SEGMENT )], seeds );

    for( BOARD_ITEM* seed : seeds )
    {
        for( const BOARD_CONNECTED_ITEM* item : routingOf( seed ) )
            m_shapes.push_back( item->GetEffectiveShape() );
    }

    if( aLastStage >= RIPUP_STAGE::JUNCTION )
    {
        // Both variants, because the option can still change when the clicked copper is gone
        addTo( m_stages[static_cast<size_t>( RIPUP_STAGE::JUNCTION )],
               RIPUP_TOOL::CollectConnected( aBoard, aFilter, aSeeds, RIPUP_STAGE::JUNCTION, false ) );
        addTo( m_behindVias,
               RIPUP_TOOL::CollectConnected( aBoard, aFilter, aSeeds, RIPUP_STAGE::JUNCTION, true ) );
    }

    if( aLastStage >= RIPUP_STAGE::PAD )
    {
        addTo( m_stages[static_cast<size_t>( RIPUP_STAGE::PAD )],
               RIPUP_TOOL::CollectConnected( aBoard, aFilter, aSeeds, RIPUP_STAGE::PAD ) );
    }

    if( aLastStage >= RIPUP_STAGE::NET )
    {
        addTo( m_stages[static_cast<size_t>( RIPUP_STAGE::NET )],
               RIPUP_TOOL::CollectNets( aBoard, aFilter, aNetCodes ) );
    }
}


void RIPUP_ESCALATION::SetAirwire( const RIPUP_AIRWIRE& aAirwire )
{
    m_airwire = aAirwire;
    m_airwire->m_Source = nullptr;
    m_airwire->m_Target = nullptr;
}


void RIPUP_ESCALATION::SetThroughVias( bool aThroughVias )
{
    // Whatever the junction stage left behind belongs to the pad stage from then on
    if( m_next <= static_cast<int>( RIPUP_STAGE::JUNCTION ) )
        m_throughVias = aThroughVias;
}


void RIPUP_ESCALATION::addTo( std::vector<KIID>& aStage, const std::set<BOARD_ITEM*>& aUnits )
{
    for( const BOARD_ITEM* unit : aUnits )
    {
        if( m_known.insert( unit->m_Uuid ).second )
            aStage.push_back( unit->m_Uuid );
    }
}


std::vector<KIID> RIPUP_ESCALATION::idsOf( int aStage ) const
{
    std::vector<KIID> ids = m_stages[aStage];
    const RIPUP_STAGE behindVias = m_throughVias ? RIPUP_STAGE::JUNCTION : RIPUP_STAGE::PAD;

    if( aStage == static_cast<int>( behindVias ) )
        ids.insert( ids.end(), m_behindVias.begin(), m_behindVias.end() );

    return ids;
}


RIPUP_STEP RIPUP_ESCALATION::findStep( int aFirst, RIPUP_STAGE aLast ) const
{
    RIPUP_STEP step;

    for( int stage = aFirst; stage <= static_cast<int>( aLast ); ++stage )
    {
        for( BOARD_ITEM* unit : resolveRouting( m_board, idsOf( stage ) ) )
        {
            if( isUnitLocked( unit ) )
                step.m_LockedCount++;
            else
                step.m_Items.push_back( unit );
        }

        if( !step.m_Items.empty() )
        {
            step.m_Stage = static_cast<RIPUP_STAGE>( stage );
            break;
        }

        // Clicking something locked must not rip up its neighbours instead
        if( stage == static_cast<int>( RIPUP_STAGE::SEGMENT ) )
            break;
    }

    return step;
}


RIPUP_STAGE RIPUP_ESCALATION::doubleClickLimit( int aClicks )
{
    return aClicks <= 1 ? RIPUP_STAGE::JUNCTION : RIPUP_STAGE::NET;
}


RIPUP_STEP RIPUP_ESCALATION::NextStep() const
{
    return findStep( m_next, RIPUP_STAGE::NET );
}


RIPUP_STEP RIPUP_ESCALATION::DoubleClickStep() const
{
    return findStep( m_next, doubleClickLimit( m_clicks ) );
}


RIPUP_PREVIEW RIPUP_ESCALATION::Preview() const
{
    RIPUP_PREVIEW preview;

    preview.m_Click = NextStep();

    if( !preview.m_Click.m_Items.empty() )
    {
        preview.m_DoubleClick = findStep( static_cast<int>( preview.m_Click.m_Stage ) + 1,
                                          doubleClickLimit( m_clicks + 1 ) );
    }

    return preview;
}


void RIPUP_ESCALATION::Advance( const RIPUP_STEP& aStep )
{
    m_next = std::min( static_cast<int>( aStep.m_Stage ) + 1,
                       static_cast<int>( RIPUP_STAGE::DONE ) );
    m_clicks++;
}


bool RIPUP_ESCALATION::IsSameSpot( const VECTOR2D& aPos, double aWorldPerPixel,
                                   const BOARD_ITEM* aHit ) const
{
    if( HasLeftSpot( aPos, aWorldPerPixel ) )
        return false;

    // The second half of a double click must not hit what was underneath the first
    if( ( aPos - m_origin ).EuclideanNorm() <= SAME_SPOT_PIXELS * aWorldPerPixel )
        return true;

    return !aHit || m_known.count( aHit->m_Uuid ) > 0;
}


bool RIPUP_ESCALATION::HasLeftSpot( const VECTOR2D& aPos, double aWorldPerPixel ) const
{
    const double maxDistance = LEAVE_SPOT_PIXELS * aWorldPerPixel;

    if( ( aPos - m_origin ).EuclideanNorm() <= SAME_SPOT_PIXELS * aWorldPerPixel )
        return false;

    if( m_airwire
        && distanceToAirwire( aPos, m_airwire->m_SourcePos, m_airwire->m_TargetPos,
                              m_airwire->m_Curved ) <= maxDistance )
    {
        return false;
    }

    return std::none_of( m_shapes.begin(), m_shapes.end(),
                         [&]( const std::shared_ptr<SHAPE>& aShape )
                         {
                             return aShape->Collide( KiROUND( aPos ), KiROUND( maxDistance ) );
                         } );
}


RIPUP_TOOL::RIPUP_TOOL() :
        PCB_TOOL_BASE( "pcbnew.RipupTool" ),
        m_running( false ),
        m_mergeUndo( false )
{
}


RIPUP_TOOL::~RIPUP_TOOL() = default;


bool RIPUP_TOOL::Init()
{
    CONDITIONAL_MENU& menu = m_menu->GetMenu();

    menu.AddItem( ACTIONS::cancelInteractive, SELECTION_CONDITIONS::ShowAlways, 1 );
    menu.AddSeparator( 1 );
    menu.AddCheckItem( PCB_ACTIONS::ripupThroughVias, SELECTION_CONDITIONS::ShowAlways, 2 );
    menu.AddSeparator( 2 );

    frame()->AddStandardSubMenus( *m_menu.get() );

    return true;
}


void RIPUP_TOOL::Reset( RESET_REASON aReason )
{
    m_highlightKey.reset();

    // The board stays, and so does the highlight
    if( aReason == REDRAW || aReason == GAL_SWITCH )
        return;

    // The board may be gone already, so don't touch the items
    m_highlighted.clear();
    m_previewItem.reset();
    m_escalation.reset();
    m_mergeUndo = false;
}


BOARD_ITEM* RIPUP_TOOL::RipupUnit( BOARD_ITEM* aItem )
{
    EDA_GROUP* parent = aItem->GetParentGroup();

    if( parent && parent->AsEdaItem()->Type() == PCB_GENERATOR_T )
        return static_cast<PCB_GENERATOR*>( parent->AsEdaItem() );

    return aItem;
}


std::set<int> RIPUP_TOOL::NetCodes( const std::vector<BOARD_ITEM*>& aItems )
{
    std::set<int> netCodes;

    for( BOARD_ITEM* item : aItems )
    {
        for( const BOARD_CONNECTED_ITEM* routing : routingOf( item ) )
        {
            if( routing->GetNetCode() > 0 )
                netCodes.insert( routing->GetNetCode() );
        }
    }

    return netCodes;
}


std::set<BOARD_ITEM*> RIPUP_TOOL::CollectConnected( BOARD* aBoard, const RIPUP_FILTER& aFilter,
                                                    const std::vector<BOARD_ITEM*>& aSeeds,
                                                    RIPUP_STAGE aStage, bool aThroughVias )
{
    std::shared_ptr<CONNECTIVITY_DATA> connectivity = aBoard->GetConnectivity();
    std::set<BOARD_ITEM*>              units;
    std::set<BOARD_CONNECTED_ITEM*>    seeds;
    std::set<BOARD_CONNECTED_ITEM*>    visited;
    std::vector<BOARD_CONNECTED_ITEM*> pending;

    auto visit =
            [&]( BOARD_CONNECTED_ITEM* aItem )
            {
                BOARD_ITEM* unit = RipupUnit( aItem );

                if( !passesFilter( aFilter, unit ) || !visited.insert( aItem ).second )
                    return;

                if( isRouting( aItem ) && isAllowed( aFilter, unit ) )
                    units.insert( unit );

                pending.push_back( aItem );
            };

    for( BOARD_ITEM* seed : aSeeds )
    {
        for( BOARD_CONNECTED_ITEM* item : routingOf( RipupUnit( seed ) ) )
        {
            seeds.insert( item );
            visit( item );
        }
    }

    while( !pending.empty() )
    {
        BOARD_CONNECTED_ITEM* item = pending.back();
        pending.pop_back();

        const std::set<BOARD_CONNECTED_ITEM*> touching = touchingItems( *connectivity, item );

        // Only reached for the pad stage: graphics are kept, but routing can continue behind them
        if( !isRouting( item ) )
        {
            for( BOARD_CONNECTED_ITEM* other : touching )
            {
                if( isRouting( other ) )
                    visit( other );
            }

            continue;
        }

        // A via that is not a seed is only reached for the junction stage if it can be passed
        if( aStage == RIPUP_STAGE::JUNCTION && item->Type() == PCB_VIA_T && !seeds.count( item ) )
        {
            for( BOARD_CONNECTED_ITEM* other : layerChangeAt( *connectivity, item ) )
                visit( other );

            continue;
        }

        std::vector<PAD*> pads;

        for( BOARD_CONNECTED_ITEM* other : touching )
        {
            if( other->Type() == PCB_PAD_T )
                pads.push_back( static_cast<PAD*>( other ) );
        }

        const std::vector<RIPUP_JOINT> joints = findJoints( item, touching );
        const bool                     isSeed = seeds.count( item ) > 0;

        const bool hasBranch = std::any_of( joints.begin(), joints.end(),
                                            []( const RIPUP_JOINT& aJoint )
                                            {
                                                return aJoint.m_Halfway;
                                            } );

        // A track with a branch halfway is itself the junction, unless the user clicked it
        if( aStage == RIPUP_STAGE::JUNCTION && !isSeed && hasBranch )
            continue;

        for( const RIPUP_JOINT& joint : joints )
        {
            std::vector<BOARD_CONNECTED_ITEM*> next;
            int                                trackCount = 0;
            bool                               hasVia = false;

            for( BOARD_CONNECTED_ITEM* other : joint.m_Routing )
            {
                if( isPadBetween( pads, item, other, joint.m_Pos ) )
                    continue;

                next.push_back( other );

                if( other->Type() == PCB_VIA_T )
                {
                    hasVia = true;
                }
                else
                {
                    const PCB_TRACK* track = static_cast<const PCB_TRACK*>( other );

                    if( track->GetStart() != track->GetEnd() )
                        trackCount++;
                }
            }

            if( aStage == RIPUP_STAGE::JUNCTION )
            {
                // A clicked via is not an obstacle: go on into all tracks that leave it
                const bool isStartVia = isSeed && item->Type() == PCB_VIA_T;

                if( aThroughVias && hasVia && !isStartVia && !joint.m_Halfway && trackCount == 0
                    && joint.m_Shapes.empty() )
                {
                    for( BOARD_CONNECTED_ITEM* other : next )
                    {
                        if( other->Type() == PCB_VIA_T && !layerChangeAt( *connectivity, other ).empty() )
                            visit( other );
                    }
                }

                if( joint.m_Halfway || hasVia || !joint.m_Shapes.empty()
                    || ( trackCount > 1 && !isStartVia ) )
                {
                    continue;
                }

                // Ending halfway on another track makes a T-junction as well
                if( !isStartVia )
                {
                    std::erase_if( next,
                                   [&]( BOARD_CONNECTED_ITEM* aOther )
                                   {
                                       for( const RIPUP_JOINT& otherJoint :
                                            findJoints( aOther, touchingItems( *connectivity, aOther ) ) )
                                       {
                                           if( otherJoint.m_Halfway
                                               && alg::contains( otherJoint.m_Routing, item ) )
                                           {
                                               return true;
                                           }
                                       }

                                       return false;
                                   } );
                }
            }
            else
            {
                for( BOARD_CONNECTED_ITEM* shape : joint.m_Shapes )
                    visit( shape );
            }

            for( BOARD_CONNECTED_ITEM* other : next )
                visit( other );
        }
    }

    return units;
}


std::set<BOARD_ITEM*> RIPUP_TOOL::CollectNets( BOARD* aBoard, const RIPUP_FILTER& aFilter,
                                               const std::set<int>& aNetCodes )
{
    std::set<BOARD_ITEM*> units;

    for( PCB_TRACK* track : aBoard->Tracks() )
    {
        // Routing without a net has nothing in common, so never treat that as one net
        if( track->GetNetCode() <= 0 || !aNetCodes.count( track->GetNetCode() ) )
            continue;

        BOARD_ITEM* unit = RipupUnit( track );

        if( isAllowed( aFilter, unit ) )
            units.insert( unit );
    }

    return units;
}


BOARD_ITEM* RIPUP_TOOL::PickBest( const std::vector<BOARD_ITEM*>& aItems, const VECTOR2I& aPos,
                                  PCB_LAYER_ID aActiveLayer )
{
    // Items right under the cursor go first, then vias, then the active layer, then the nearest
    using RANK = std::tuple<bool, bool, bool, double>;

    BOARD_ITEM*         best = nullptr;
    std::optional<RANK> bestRank;

    for( BOARD_ITEM* unit : aItems )
    {
        for( const BOARD_CONNECTED_ITEM* item : routingOf( unit ) )
        {
            RANK rank( !item->HitTest( aPos ), item->Type() != PCB_VIA_T,
                       !item->IsOnLayer( aActiveLayer ), centreDistance( item, aPos ) );

            if( !bestRank || rank < *bestRank )
            {
                bestRank = rank;
                best = unit;
            }
        }
    }

    return best;
}


std::optional<RIPUP_AIRWIRE> RIPUP_TOOL::FindAirwire( CONNECTIVITY_DATA&         aConnectivity,
                                                      const RIPUP_RATSNEST_VIEW& aView,
                                                      const VECTOR2D& aPos, double aMaxDistance )
{
    std::unique_lock<KISPINLOCK> lock( aConnectivity.GetLock(), std::try_to_lock );

    if( !lock )
        return std::nullopt;

    std::optional<RIPUP_AIRWIRE> best;
    double                       bestDistance = aMaxDistance;

    // The conditions are those of RATSNEST_VIEW_ITEM::ViewDraw(): what is not drawn can't be hit
    for( int netCode = 1; netCode < aConnectivity.GetNetCount(); ++netCode )
    {
        if( aView.m_HiddenNets.count( netCode ) )
            continue;

        const RN_NET* net = aConnectivity.GetRatsnestForNet( netCode );

        if( !net || aConnectivity.GetConnectivityAlgo()->IsNetDirty( netCode ) )
            continue;

        for( const CN_EDGE& edge : net->GetUnsortedEdges() )
        {
            if( !edge.IsVisible() )
                continue;

            const std::shared_ptr<const CN_ANCHOR>& source = edge.GetSourceNode();
            const std::shared_ptr<const CN_ANCHOR>& target = edge.GetTargetNode();

            if( !source || source->Dirty() || !target || target->Dirty() )
                continue;

            if( source->GetNoLine() || target->GetNoLine() )
                continue;

            BOARD_CONNECTED_ITEM* sourceItem = source->Parent();
            BOARD_CONNECTED_ITEM* targetItem = target->Parent();
            const bool            sourceVisible = sourceItem->GetLocalRatsnestVisible();
            const bool            targetVisible = targetItem->GetLocalRatsnestVisible();

            if( aView.m_ShowGlobal ? !( sourceVisible && targetVisible )
                                   : !( sourceVisible || targetVisible ) )
            {
                continue;
            }

            if( aView.m_OnlyVisibleLayers
                && ( !( sourceItem->GetLayerSet() & aView.m_VisibleLayers ).any()
                     || !( targetItem->GetLayerSet() & aView.m_VisibleLayers ).any() ) )
            {
                continue;
            }

            const double distance = distanceToAirwire( aPos, source->Pos(), target->Pos(),
                                                       aView.m_Curved );

            if( distance <= bestDistance )
            {
                bestDistance = distance;
                best = RIPUP_AIRWIRE{ netCode, sourceItem, targetItem, source->Pos(), target->Pos(),
                                      aView.m_Curved };
            }
        }
    }

    return best;
}


std::vector<BOARD_ITEM*> RIPUP_TOOL::AirwireSeeds( BOARD* aBoard, const RIPUP_FILTER& aFilter,
                                                   const RIPUP_AIRWIRE& aAirwire )
{
    std::set<BOARD_ITEM*> seeds;

    auto add =
            [&]( BOARD_ITEM* aItem )
            {
                BOARD_ITEM* unit = RipupUnit( aItem );

                if( isAllowed( aFilter, unit ) )
                    seeds.insert( unit );
            };

    for( BOARD_CONNECTED_ITEM* end : { aAirwire.m_Source, aAirwire.m_Target } )
    {
        if( isRouting( end ) )
        {
            add( end );
        }
        else if( end->Type() == PCB_PAD_T )
        {
            for( BOARD_CONNECTED_ITEM* item : touchingItems( *aBoard->GetConnectivity(), end ) )
            {
                if( isRouting( item ) )
                    add( item );
            }
        }
    }

    return std::vector<BOARD_ITEM*>( seeds.begin(), seeds.end() );
}


bool RIPUP_TOOL::IsOnCopper( BOARD_ITEM* aUnit, const VECTOR2D& aPos, double aMaxDistance )
{
    for( const BOARD_CONNECTED_ITEM* item : routingOf( aUnit ) )
    {
        if( item->GetEffectiveShape()->Collide( KiROUND( aPos ), KiROUND( aMaxDistance ) ) )
            return true;
    }

    return false;
}


SHAPE_POLY_SET RIPUP_TOOL::PreviewOutline( const std::vector<BOARD_ITEM*>& aItems,
                                           const std::vector<BOARD_ITEM*>& aBright )
{
    // Per layer, so that bright copper does not hide what lies underneath it on another layer
    std::map<PCB_LAYER_ID, SHAPE_POLY_SET> added;
    std::map<PCB_LAYER_ID, SHAPE_POLY_SET> bright;
    SHAPE_POLY_SET                         outline;

    auto collect =
            []( const std::vector<BOARD_ITEM*>&         aUnits,
                std::map<PCB_LAYER_ID, SHAPE_POLY_SET>& aPolys )
            {
                for( BOARD_ITEM* unit : aUnits )
                {
                    for( const BOARD_CONNECTED_ITEM* item : routingOf( unit ) )
                    {
                        for( PCB_LAYER_ID layer : LSET( item->GetLayerSet() & LSET::AllCuMask() ).Seq() )
                        {
                            item->TransformShapeToPolygon( aPolys[layer], layer, 0, ARC_HIGH_DEF,
                                                           ERROR_INSIDE );
                        }
                    }
                }
            };

    collect( aItems, added );
    collect( aBright, bright );

    for( auto& [layer, polys] : added )
    {
        polys.Simplify();

        if( auto it = bright.find( layer ); it != bright.end() )
            polys.BooleanSubtract( it->second );

        outline.Append( polys );
    }

    outline.Simplify();

    return outline;
}


void RIPUP_TOOL::StageRemoval( BOARD_COMMIT& aCommit, const std::vector<BOARD_ITEM*>& aItems )
{
    for( BOARD_ITEM* item : aItems )
    {
        // Children first, like PCB_SELECTION_TOOL::unrouteSegment()
        if( item->Type() == PCB_GENERATOR_T )
        {
            item->RunOnChildren(
                    [&]( BOARD_ITEM* aChild )
                    {
                        aCommit.Remove( aChild );
                    },
                    RECURSE_MODE::RECURSE );
        }

        aCommit.Remove( item );
    }
}


RIPUP_FILTER RIPUP_TOOL::makeFilter() const
{
    PCB_SELECTION_TOOL* selectionTool = m_toolMgr->GetTool<PCB_SELECTION_TOOL>();
    RIPUP_FILTER        filter;

    filter.m_PassesFilter =
            [selectionTool]( BOARD_ITEM* aItem )
            {
                // The "Locked items" box is left out on purpose.  It is off by default, and would hide
                // locked routing from this tool, while the user should be told why it stays.
                const PCB_SELECTION_FILTER_OPTIONS& options = selectionTool->GetFilter();

                return aItem->Type() == PCB_VIA_T ? options.vias : options.tracks;
            };

    filter.m_InScope =
            [selectionTool]( BOARD_ITEM* aItem )
            {
                if( const PCB_GROUP* entered = selectionTool->GetEnteredGroup() )
                    return PCB_GROUP::WithinScope( *aItem, entered, false );

                return aItem->GetParentGroup() == nullptr;
            };

    return filter;
}


RIPUP_RATSNEST_VIEW RIPUP_TOOL::ratsnestView() const
{
    const PCBNEW_SETTINGS::DISPLAY_OPTIONS& display = frame()->GetPcbNewSettings()->m_Display;

    const KIGFX::PCB_RENDER_SETTINGS* settings =
            static_cast<const KIGFX::PCB_RENDER_SETTINGS*>( view()->GetPainter()->GetSettings() );

    RIPUP_RATSNEST_VIEW ratsnest;

    ratsnest.m_ShowGlobal = display.m_ShowGlobalRatsnest;
    ratsnest.m_Curved = display.m_DisplayRatsnestLinesCurved;
    ratsnest.m_OnlyVisibleLayers = display.m_RatsnestMode == RATSNEST_MODE::VISIBLE;
    ratsnest.m_HiddenNets = settings->GetHiddenNets();

    if( settings->m_ContrastModeDisplay == HIGH_CONTRAST_MODE::HIDDEN )
    {
        if( settings->GetPrimaryHighContrastLayer() > UNDEFINED_LAYER )
            ratsnest.m_VisibleLayers.set( settings->GetPrimaryHighContrastLayer() );
    }
    else
    {
        LSET::AllCuMask().RunOnLayers(
                [&]( PCB_LAYER_ID aLayer )
                {
                    if( view()->IsLayerVisible( aLayer ) )
                        ratsnest.m_VisibleLayers.set( aLayer );
                } );
    }

    return ratsnest;
}


double RIPUP_TOOL::worldPerPixel() const
{
    return std::abs( getView()->ToWorld( 1.0 ) );
}


BOARD_ITEM* RIPUP_TOOL::pickCopper( const VECTOR2D& aPos, bool& aGrouped ) const
{
    PCB_SELECTION_TOOL*      selectionTool = m_toolMgr->GetTool<PCB_SELECTION_TOOL>();
    const RIPUP_FILTER       filter = makeFilter();
    GENERAL_COLLECTORS_GUIDE guide = frame()->GetCollectorsGuide();
    GENERAL_COLLECTOR        collector;
    std::vector<BOARD_ITEM*> candidates;

    aGrouped = false;

    const int tolerance = KiROUND( HITTEST_THRESHOLD_PIXELS * worldPerPixel() );
    const int widthPercent = frame()->GetPcbNewSettings()->m_Plus.m_RipupHitPercent;

    // The collector knows just one tolerance, so what is too far from its own item goes out below
    guide.SetAccuracy( TRACK_HIT_AREA::LargestTolerance( *board(), widthPercent, tolerance ) );
    collector.Collect( board(), { PCB_TRACE_T, PCB_ARC_T, PCB_VIA_T, PCB_GENERATOR_T }, aPos, guide );

    for( int i = 0; i < collector.GetCount(); ++i )
    {
        BOARD_ITEM* item = collector[i];

        if( !TRACK_HIT_AREA::Hits( item, aPos, widthPercent, tolerance ) )
            continue;

        // Selectable() also drops the tracks in a generator, in favour of the generator itself
        if( !selectionTool->Selectable( item ) || !filter.m_PassesFilter( item ) )
            continue;

        if( filter.m_InScope( item ) )
            candidates.push_back( item );
        else
            aGrouped = true;
    }

    BOARD_ITEM* best = PickBest( candidates, aPos, frame()->GetActiveLayer() );

    if( best )
        aGrouped = false;

    // The wider area of a track must not cover the airwire under the cursor
    if( best && !TRACK_HIT_AREA::Hits( best, aPos, 100, tolerance ) && pickAirwire( aPos ) )
        return nullptr;

    return best;
}


std::optional<RIPUP_AIRWIRE> RIPUP_TOOL::pickAirwire( const VECTOR2D& aPos ) const
{
    if( !view()->IsLayerVisible( LAYER_RATSNEST ) )
        return std::nullopt;

    return FindAirwire( *board()->GetConnectivity(), ratsnestView(), aPos,
                        HITTEST_THRESHOLD_PIXELS * worldPerPixel() );
}


std::unique_ptr<RIPUP_ESCALATION> RIPUP_TOOL::start( const VECTOR2D& aPos, BOARD_ITEM* aHit,
                                                     const std::optional<RIPUP_AIRWIRE>& aAirwire,
                                                     RIPUP_STAGE aLastStage ) const
{
    const RIPUP_FILTER filter = makeFilter();
    const bool         throughVias = frame()->GetPcbNewSettings()->m_RipupThroughVias;

    if( aHit )
    {
        const std::vector<BOARD_ITEM*> seeds = { aHit };
        return std::make_unique<RIPUP_ESCALATION>( board(), filter, seeds, NetCodes( seeds ), aPos,
                                                   throughVias, aLastStage );
    }

    if( !aAirwire )
        return nullptr;

    std::unique_ptr<RIPUP_ESCALATION> escalation = std::make_unique<RIPUP_ESCALATION>(
            board(), filter, AirwireSeeds( board(), filter, *aAirwire ),
            std::set<int>{ aAirwire->m_NetCode }, aPos, throughVias, aLastStage );

    escalation->SetAirwire( *aAirwire );

    return escalation;
}


void RIPUP_TOOL::checkSpot( const VECTOR2D& aPos, BOARD_ITEM* aHit )
{
    if( !m_escalation )
        return;

    const double pixel = worldPerPixel();

    // Copper that is merely close by does not count, or else a narrow gap could not be clicked
    if( aHit && !IsOnCopper( aHit, aPos, DIRECT_HIT_PIXELS * pixel ) )
        aHit = nullptr;

    if( !m_escalation->IsSameSpot( aPos, pixel, aHit ) )
        m_escalation.reset();
}


void RIPUP_TOOL::handleClick( const VECTOR2D& aPos, bool aIsDoubleClick )
{
    bool        grouped = false;
    BOARD_ITEM* hit = pickCopper( aPos, grouped );

    checkSpot( aPos, hit );

    if( !m_escalation )
    {
        m_mergeUndo = false;

        // The first click of this double click had nothing to rip up, and gave feedback already
        if( aIsDoubleClick )
            return;

        if( grouped )
        {
            showStatus( _( "Item is in a group. Enter the group to rip it up." ) );
            return;
        }

        m_escalation = start( aPos, hit, hit ? std::nullopt : pickAirwire( aPos ), RIPUP_STAGE::NET );

        if( !m_escalation )
            return;

        const RIPUP_STEP first = m_escalation->NextStep();

        if( first.m_Items.empty() )
        {
            if( first.m_LockedCount > 0 )
                showStatus( _( "Item locked." ) );
            else
                showStatus( _( "No routed copper attached to this airwire." ) );

            m_escalation.reset();
            return;
        }
    }

    const RIPUP_STEP step = aIsDoubleClick ? m_escalation->DoubleClickStep()
                                           : m_escalation->NextStep();

    if( step.m_Items.empty() )
    {
        // Keep the escalation, so that clicking on does not hit whatever lies underneath
        if( step.m_LockedCount > 0 && aIsDoubleClick )
            showStatus( wxString::Format( _( "Locked items skipped: %d" ), step.m_LockedCount ) );
        else if( step.m_LockedCount > 0 )
            showStatus( _( "Only locked items left." ) );
        else if( !aIsDoubleClick )
            showStatus( _( "Nothing left to rip up here." ) );

        m_mergeUndo = false;
        return;
    }

    setHighlight( {} );

    BOARD_COMMIT commit( this );
    StageRemoval( commit, step.m_Items );
    commit.Push( _( "Ripup" ), aIsDoubleClick && m_mergeUndo ? APPEND_UNDO : 0 );

    m_escalation->Advance( step );
    m_mergeUndo = !aIsDoubleClick;

    if( step.m_LockedCount > 0 )
        showStatus( wxString::Format( _( "Locked items skipped: %d" ), step.m_LockedCount ) );

    updateHighlight( aPos );
    canvas()->Refresh();
}


void RIPUP_TOOL::updateHighlight( const VECTOR2D& aPos )
{
    bool                         grouped = false;
    BOARD_ITEM*                  hit = pickCopper( aPos, grouped );
    std::optional<RIPUP_AIRWIRE> airwire;
    std::vector<KIID>            key;

    checkSpot( aPos, hit );

    if( m_escalation )
    {
        key = { niluuid };
    }
    else if( hit )
    {
        key = { hit->m_Uuid };
    }
    else if( !grouped )
    {
        airwire = pickAirwire( aPos );

        if( airwire )
            key = { airwire->m_Source->m_Uuid, airwire->m_Target->m_Uuid };
    }

    if( m_highlightKey == key )
        return;

    if( m_escalation )
        setHighlight( m_escalation->Preview() );
    else if( std::unique_ptr<RIPUP_ESCALATION> fresh = start( aPos, hit, airwire, RIPUP_STAGE::JUNCTION ) )
        setHighlight( fresh->Preview() );
    else
        setHighlight( {} );

    m_highlightKey = std::move( key );
}


void RIPUP_TOOL::setHighlight( const RIPUP_PREVIEW& aPreview )
{
    m_highlightKey.reset();
    m_previewItem.reset();

    if( !aPreview.m_DoubleClick.m_Items.empty() )
    {
        m_previewItem = std::make_unique<RIPUP_PREVIEW_ITEM>(
                PreviewOutline( aPreview.m_DoubleClick.m_Items, aPreview.m_Click.m_Items ) );
        view()->Add( m_previewItem.get() );
    }

    std::vector<KIID> ids;

    for( const BOARD_ITEM* item : aPreview.m_Click.m_Items )
        ids.push_back( item->m_Uuid );

    if( ids == m_highlighted )
        return;

    PCB_SELECTION_TOOL* selectionTool = m_toolMgr->GetTool<PCB_SELECTION_TOOL>();

    for( BOARD_ITEM* item : resolveRouting( board(), m_highlighted ) )
        selectionTool->UnbrightenItem( item );

    for( BOARD_ITEM* item : aPreview.m_Click.m_Items )
        selectionTool->BrightenItem( item );

    m_highlighted = std::move( ids );
}


void RIPUP_TOOL::showStatus( const wxString& aText )
{
    m_statusPopup = std::make_unique<STATUS_TEXT_POPUP>( frame() );
    m_statusPopup->SetText( aText );
    m_statusPopup->PopupFor( 2000 );
    m_statusPopup->Move( KIPLATFORM::UI::GetMousePosition() + wxPoint( 20, 20 ) );
}


int RIPUP_TOOL::Run( const TOOL_EVENT& aEvent )
{
    if( m_isFootprintEditor )
        return 0;

    m_toolMgr->RunAction( ACTIONS::selectionClear );

    frame()->PushTool( aEvent );
    Activate();

    controls()->CaptureCursor( false );
    controls()->SetAutoPan( false );
    controls()->ForceCursorPosition( false );

    m_escalation.reset();
    m_mergeUndo = false;
    m_running = true;

    while( TOOL_EVENT* evt = Wait() )
    {
        // Anything but moving the mouse can change the board, or what may be ripped up
        if( !evt->IsMotion() )
            m_highlightKey.reset();

        frame()->GetCanvas()->SetCurrentCursor( KICURSOR::REMOVE );
        controls()->ShowCursor( true );

        // Without grid or object snapping: this points at existing copper
        const VECTOR2D cursorPos = controls()->GetMousePosition();

        if( evt->IsCancelInteractive() || evt->IsActivate() )
        {
            frame()->PopTool( aEvent );
            break;
        }
        else if( evt->IsClick( BUT_LEFT ) )
        {
            // A double click arrives as a click followed by a double click, so handling each of
            // them as one step makes it land one stage beyond a single click.
            handleClick( cursorPos, false );
        }
        else if( evt->IsDblClick( BUT_LEFT ) )
        {
            handleClick( cursorPos, true );
        }
        else if( evt->IsMotion() )
        {
            updateHighlight( cursorPos );
        }
        else if( evt->IsDrag( BUT_LEFT ) )
        {
            // No box selection while this tool is active
        }
        else if( evt->IsClick( BUT_RIGHT ) )
        {
            m_menuPos = cursorPos;
            m_menu->ShowContextMenu( selection() );
        }
        else if( evt->Matches( EVENTS::UndoRedoPreEvent ) )
        {
            // Undo brings the copper back, so the next click starts again at the first stage
            setHighlight( {} );
            m_escalation.reset();
            m_mergeUndo = false;
            evt->SetPassEvent();
        }
        else if( evt->Matches( EVENTS::UndoRedoPostEvent ) )
        {
            updateHighlight( cursorPos );
            evt->SetPassEvent();
        }
        else if( ZONE_FILLER_TOOL::IsZoneFillAction( evt ) )
        {
            wxBell();
        }
        else
        {
            evt->SetPassEvent();
        }
    }

    m_running = false;

    // On shutdown or reload the board is gone, and Reset() has dropped the highlight already
    if( !m_highlighted.empty() )
        setHighlight( {} );

    m_previewItem.reset();
    m_highlightKey.reset();

    m_escalation.reset();
    m_statusPopup.reset();

    frame()->GetCanvas()->SetCurrentCursor( KICURSOR::ARROW );
    controls()->ShowCursor( false );
    frame()->GetCanvas()->Refresh();

    return 0;
}


int RIPUP_TOOL::ToggleThroughVias( const TOOL_EVENT& aEvent )
{
    PCBNEW_SETTINGS* settings = frame()->GetPcbNewSettings();

    settings->m_RipupThroughVias = !settings->m_RipupThroughVias;

    if( m_escalation )
        m_escalation->SetThroughVias( settings->m_RipupThroughVias );

    m_highlightKey.reset();

    if( m_running )
    {
        // While the context menu is open the mouse is on the menu, not on the copper
        updateHighlight( m_toolMgr->IsContextMenuActive() ? m_menuPos : controls()->GetMousePosition() );
        canvas()->Refresh();
    }

    return 0;
}


void RIPUP_TOOL::setTransitions()
{
    Go( &RIPUP_TOOL::Run, PCB_ACTIONS::ripupTool.MakeEvent() );
    Go( &RIPUP_TOOL::ToggleThroughVias, PCB_ACTIONS::ripupThroughVias.MakeEvent() );
}

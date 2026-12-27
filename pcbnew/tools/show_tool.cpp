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

#include "show_tool.h"

#include <algorithm>
#include <limits>
#include <mutex>

#include <board.h>
#include <collectors.h>
#include <connectivity/connectivity_data.h>
#include <dialogs/dialog_text_entry.h>
#include <footprint.h>
#include <gal/graphics_abstraction_layer.h>
#include <netclass.h>
#include <netinfo.h>
#include <pad.h>
#include <pcb_draw_panel_gal.h>
#include <pcb_edit_frame.h>
#include <pcb_painter.h>
#include <pcb_track.h>
#include <pcbnew_settings.h>
#include <ratsnest/ratsnest_data.h>
#include <ratsnest/ratsnest_view_item.h>
#include <string_utils.h>
#include <tool/actions.h>
#include <tool/tool_manager.h>
#include <tools/pcb_actions.h>
#include <tools/pcb_selection.h>
#include <tools/track_hit_area.h>
#include <view/view_controls.h>
#include <widgets/msgpanel.h>
#include <widgets/wx_infobar.h>
#include <zone.h>


// How far from an airwire a click still counts, in pixels
static constexpr double AIRWIRE_TOLERANCE = 10.0;

// Closer than this, in pixels, the click is on the airwire itself
static constexpr double AIRWIRE_ON_LINE = 3.0;

// Opacity of the haze over what a click would show.  Little, to stay well below the real highlight
static constexpr double HOVER_FILL_ALPHA = 0.25;
static constexpr double HOVER_LINE_ALPHA = 0.5;


/**
 * A light haze over the net or component that a click would show.
 *
 * All geometry is a copy, so this never refers to the board.  The shapes are not merged, because
 * that takes too long for a ground net.  They are at the same depth, so overlaps don't add up.
 */
class SHOW_HOVER_ITEM : public EDA_ITEM
{
public:
    SHOW_HOVER_ITEM() :
            EDA_ITEM( NOT_USED ) // This item is never added to a BOARD so it needs no type
    {
    }

    void AddNet( const BOARD& aBoard, int aNetCode, const KIGFX::VIEW& aView )
    {
        for( const PCB_TRACK* track : aBoard.Tracks() )
        {
            if( track->GetNetCode() != aNetCode )
                continue;

            if( track->Type() == PCB_VIA_T )
            {
                const PCB_VIA* via = static_cast<const PCB_VIA*>( track );
                const int      width = via->GetWidth( via->TopLayer() );

                m_tracks.push_back( { via->GetPosition(), via->GetPosition(), width } );
            }
            else if( !aView.IsLayerVisible( track->GetLayer() ) )
            {
                continue;
            }
            else if( track->Type() == PCB_ARC_T )
            {
                const PCB_ARC*         arc = static_cast<const PCB_ARC*>( track );
                const SHAPE_ARC        shape( arc->GetStart(), arc->GetMid(), arc->GetEnd(), 0 );
                const SHAPE_LINE_CHAIN chain = shape.ConvertToPolyline( ARC_HIGH_DEF );

                for( int i = 0; i < chain.SegmentCount(); ++i )
                    m_tracks.push_back( { chain.CSegment( i ).A, chain.CSegment( i ).B, arc->GetWidth() } );
            }
            else
            {
                m_tracks.push_back( { track->GetStart(), track->GetEnd(), track->GetWidth() } );
            }
        }

        for( const FOOTPRINT* footprint : aBoard.Footprints() )
        {
            for( const PAD* pad : footprint->Pads() )
            {
                if( pad->GetNetCode() == aNetCode )
                    addPad( pad, aView );
            }
        }

        // Only the border of a zone, or else half the board would light up while moving over it
        for( const ZONE* zone : aBoard.Zones() )
        {
            if( zone->GetNetCode() != aNetCode || zone->IsTeardropArea() )
                continue;

            for( PCB_LAYER_ID layer : zone->GetLayerSet() )
            {
                if( aView.IsLayerVisible( layer ) )
                {
                    addLines( *zone->Outline() );
                    break;
                }
            }
        }
    }

    void AddFootprint( const FOOTPRINT& aFootprint, const KIGFX::VIEW& aView )
    {
        for( const PAD* pad : aFootprint.Pads() )
            addPad( pad, aView );

        addLines( SHAPE_POLY_SET( aFootprint.GetBoundingHull() ) );
    }

    const BOX2I ViewBBox() const override
    {
        // The lines have a fixed width on the screen, so the extents depend on the zoom level
        BOX2I bbox;
        bbox.SetMaximum();
        return bbox;
    }

    std::vector<int> ViewGetLayers() const override { return { LAYER_GP_OVERLAY }; }

    void ViewDraw( int aLayer, KIGFX::VIEW* aView ) const override
    {
        KIGFX::GAL*             gal = aView->GetGAL();
        KIGFX::GAL_SCOPED_ATTRS scopedAttrs( *gal, KIGFX::GAL_SCOPED_ATTRS::ALL_ATTRS );
        const bool              dark = aView->GetPainter()->GetSettings()->IsBackgroundDark();
        const KIGFX::COLOR4D    color = dark ? KIGFX::COLOR4D( WHITE ) : KIGFX::COLOR4D( BLACK );
        const BOX2I             viewport = BOX2ISafe( aView->GetViewport() );

        gal->SetIsStroke( false );
        gal->SetIsFill( true );
        gal->SetFillColor( color.WithAlpha( HOVER_FILL_ALPHA ) );

        for( const TRACK_SHAPE& track : m_tracks )
        {
            BOX2I bbox( track.m_Start );
            bbox.Merge( track.m_End );
            bbox.Inflate( track.m_Width );

            if( !viewport.Intersects( bbox ) )
                continue;

            if( track.m_Start == track.m_End )
                gal->DrawCircle( track.m_Start, track.m_Width / 2.0 );
            else
                gal->DrawSegment( track.m_Start, track.m_End, track.m_Width );
        }

        for( const auto& [polygon, bbox] : m_pads )
        {
            if( viewport.Intersects( bbox ) )
                gal->DrawPolygon( polygon );
        }

        gal->SetIsStroke( true );
        gal->SetIsFill( false );
        gal->SetStrokeColor( color.WithAlpha( HOVER_LINE_ALPHA ) );
        gal->SetLineWidth( 1.0 / gal->GetWorldScale() );

        for( const SHAPE_LINE_CHAIN& line : m_lines )
            gal->DrawPolyline( line );
    }

    wxString GetClass() const override { return wxT( "SHOW_HOVER_ITEM" ); }

#if defined( DEBUG )
    void Show( int, std::ostream& ) const override {}
#endif

private:
    struct TRACK_SHAPE
    {
        VECTOR2I m_Start;
        VECTOR2I m_End;
        int      m_Width;
    };

    void addPad( const PAD* aPad, const KIGFX::VIEW& aView )
    {
        for( PCB_LAYER_ID layer : LSET( aPad->GetLayerSet() & LSET::AllCuMask() ) )
        {
            if( !aView.IsLayerVisible( layer ) )
                continue;

            const std::shared_ptr<SHAPE_POLY_SET>& polygon = aPad->GetEffectivePolygon( layer, ERROR_INSIDE );
            m_pads.emplace_back( *polygon, polygon->BBox() );
            break;
        }
    }

    void addLines( const SHAPE_POLY_SET& aPolygons )
    {
        for( int i = 0; i < aPolygons.OutlineCount(); ++i )
        {
            for( const SHAPE_LINE_CHAIN& contour : aPolygons.CPolygon( i ) )
                m_lines.push_back( contour );
        }
    }

    std::vector<TRACK_SHAPE>                      m_tracks; ///< Vias have the same start and end
    std::vector<std::pair<SHAPE_POLY_SET, BOX2I>> m_pads;
    std::vector<SHAPE_LINE_CHAIN>                 m_lines;
};


void SHOW_SET::PickNet( int aNetCode, bool aToggle )
{
    if( aToggle )
    {
        if( m_nets.erase( aNetCode ) == 0 )
            AddNet( aNetCode );
    }
    else
    {
        Clear();
        AddNet( aNetCode );
    }
}


void SHOW_SET::PickFootprint( const KIID& aFootprint, bool aToggle )
{
    if( aToggle )
    {
        if( m_footprints.erase( aFootprint ) == 0 )
            AddFootprint( aFootprint );
    }
    else
    {
        Clear();
        AddFootprint( aFootprint );
    }
}


void SHOW_SET::AddNet( int aNetCode )
{
    // Net 0 is "no net"
    if( aNetCode > 0 )
        m_nets.insert( aNetCode );
}


void SHOW_SET::Clear()
{
    m_nets.clear();
    m_footprints.clear();
}


std::vector<FOOTPRINT*> SHOW_SET::ResolveFootprints( const BOARD& aBoard ) const
{
    std::vector<FOOTPRINT*> footprints;

    for( const KIID& id : m_footprints )
    {
        BOARD_ITEM* item = aBoard.ResolveItem( id, true );

        if( item && item->Type() == PCB_FOOTPRINT_T )
            footprints.push_back( static_cast<FOOTPRINT*>( item ) );
    }

    return footprints;
}


std::set<int> SHOW_SET::AirwireNets( const BOARD& aBoard ) const
{
    std::set<int> nets = m_nets;

    for( FOOTPRINT* footprint : ResolveFootprints( aBoard ) )
    {
        for( PAD* pad : footprint->Pads() )
        {
            if( pad->GetNetCode() > 0 )
                nets.insert( pad->GetNetCode() );
        }
    }

    return nets;
}


static void setBoardHighlight( BOARD& aBoard, const std::set<int>& aNets, bool aEnabled )
{
    aBoard.ResetNetHighLight();

    for( int netCode : aNets )
        aBoard.SetHighLightNet( netCode, true );

    aBoard.HighLightON( aEnabled );
}


void SHOW_HIGHLIGHT::Capture( const BOARD& aBoard, const KIGFX::PCB_RENDER_SETTINGS& aSettings )
{
    m_settingsEnabled = aSettings.IsHighlightEnabled();
    m_settingsNets = aSettings.GetHighlightNetCodes();
    m_boardEnabled = aBoard.IsHighLightNetON();
    m_boardNets = aBoard.GetHighLightNetCodes();
}


void SHOW_HIGHLIGHT::Discard()
{
    m_settingsEnabled = false;
    m_settingsNets.clear();
    m_boardEnabled = false;
    m_boardNets.clear();
    m_brightened.clear();
}


std::vector<FOOTPRINT*> SHOW_HIGHLIGHT::clearBrightened( BOARD& aBoard )
{
    std::set<FOOTPRINT*> changed;

    for( const KIID& id : m_brightened )
    {
        BOARD_ITEM* item = aBoard.ResolveItem( id, true );

        if( !item )
            continue;

        item->ClearBrightened();

        if( item->Type() == PCB_FOOTPRINT_T )
            changed.insert( static_cast<FOOTPRINT*>( item ) );
        else if( FOOTPRINT* parent = item->GetParentFootprint() )
            changed.insert( parent );
    }

    m_brightened.clear();

    return { changed.begin(), changed.end() };
}


std::vector<FOOTPRINT*> SHOW_HIGHLIGHT::Apply( BOARD& aBoard, KIGFX::PCB_RENDER_SETTINGS& aSettings,
                                               const SHOW_SET& aSet )
{
    std::vector<FOOTPRINT*> changed = clearBrightened( aBoard );

    auto brighten =
            [&]( BOARD_ITEM* aItem )
            {
                if( !aItem->IsBrightened() )
                {
                    aItem->SetBrightened();
                    m_brightened.insert( aItem->m_Uuid );
                }
            };

    for( FOOTPRINT* footprint : aSet.ResolveFootprints( aBoard ) )
    {
        brighten( footprint );
        footprint->RunOnChildren( brighten, RECURSE_MODE::RECURSE );

        if( std::find( changed.begin(), changed.end(), footprint ) == changed.end() )
            changed.push_back( footprint );
    }

    std::set<int> nets = aSet.Nets();

    // Listeners of the board may touch the render settings, so those go last
    setBoardHighlight( aBoard, nets, !nets.empty() );

    // With only components shown there is no net to highlight, but everything else still dims
    aSettings.SetHighlight( nets, !aSet.Empty() );
    aSettings.SetShownRatsnestNets( aSet.AirwireNets( aBoard ) );

    return changed;
}


std::vector<FOOTPRINT*> SHOW_HIGHLIGHT::Restore( BOARD& aBoard,
                                                 KIGFX::PCB_RENDER_SETTINGS& aSettings )
{
    std::vector<FOOTPRINT*> changed = clearBrightened( aBoard );

    setBoardHighlight( aBoard, m_boardNets, m_boardEnabled );
    aSettings.SetHighlight( m_settingsNets, m_settingsEnabled );
    aSettings.SetShownRatsnestNets( {} );

    return changed;
}


std::optional<SHOW_AIRWIRE_HIT> SHOW_LOGIC::HitTestAirwires( CONNECTIVITY_DATA& aConnectivity,
                                                             const RATSNEST_FILTER& aFilter,
                                                             const VECTOR2D& aPosition,
                                                             double aTolerance, bool aCurved )
{
    std::unique_lock<KISPINLOCK> lock( aConnectivity.GetLock(), std::try_to_lock );

    if( !lock )
        return std::nullopt;

    std::optional<SHOW_AIRWIRE_HIT> best;

    for( int netCode = 1; netCode < aConnectivity.GetNetCount(); ++netCode )
    {
        const RN_NET* net = aConnectivity.GetRatsnestForNet( netCode );

        if( !net || !aFilter.IsNetDisplayed( netCode ) )
            continue;

        if( aConnectivity.GetConnectivityAlgo()->IsNetDirty( netCode ) )
            continue;

        for( const CN_EDGE& edge : net->GetUnsortedEdges() )
        {
            if( !aFilter.IsEdgeDisplayed( netCode, edge ) )
                continue;

            double distance = RATSNEST_VIEW_ITEM::DistanceToLine( aPosition, edge.GetSourcePos(),
                                                                  edge.GetTargetPos(), aCurved );

            if( distance <= aTolerance && ( !best || distance < best->m_Distance ) )
                best = SHOW_AIRWIRE_HIT{ netCode, distance };
        }
    }

    return best;
}


SHOW_PICK SHOW_LOGIC::ResolvePick( const std::optional<SHOW_AIRWIRE_HIT>& aAirwire,
                                   double aOnLineDistance, int aItemNet, FOOTPRINT* aFootprint,
                                   int aZoneNet, int aMarginNet )
{
    if( aAirwire && aAirwire->m_Distance <= aOnLineDistance )
        return { aAirwire->m_NetCode, nullptr };

    if( aItemNet > 0 )
        return { aItemNet, nullptr };

    if( aAirwire )
        return { aAirwire->m_NetCode, nullptr };

    if( aFootprint )
        return { 0, aFootprint };

    if( aMarginNet > 0 )
        return { aMarginNet, nullptr };

    return { std::max( aZoneNet, 0 ), nullptr };
}


SHOW_NETS_AT SHOW_LOGIC::FindNets( const std::vector<const BOARD_CONNECTED_ITEM*>& aItems,
                                   const VECTOR2I& aPosition, int aTolerance,
                                   int aTrackWidthPercent )
{
    SHOW_NETS_AT nets;
    int          nearest = std::numeric_limits<int>::max();

    for( const BOARD_CONNECTED_ITEM* item : aItems )
    {
        if( item->GetNetCode() <= 0 )
            continue;

        if( item->HitTest( aPosition ) )
        {
            nets.m_Item = item->GetNetCode();
            return nets;
        }

        if( nets.m_Item > 0 )
            continue;

        if( item->HitTest( aPosition, aTolerance ) )
        {
            nets.m_Item = item->GetNetCode();
        }
        else if( TRACK_HIT_AREA::Hits( item, aPosition, aTrackWidthPercent, aTolerance ) )
        {
            const int margin = TRACK_HIT_AREA::Tolerance( item, aTrackWidthPercent, aTolerance ) + 1;
            int       distance = margin;

            item->GetEffectiveShape()->Collide( aPosition, margin, &distance );

            if( nets.m_Margin == 0 || distance < nearest )
            {
                nets.m_Margin = item->GetNetCode();
                nearest = distance;
            }
        }
    }

    return nets;
}


std::vector<wxString> SHOW_LOGIC::SplitNames( const wxString& aText )
{
    std::vector<wxString> names;
    wxString              current;
    bool                  quoted = false;

    for( wxUniChar c : aText )
    {
        if( c == '"' )
        {
            quoted = !quoted;
        }
        else if( !quoted && ( c == ' ' || c == '\t' || c == '\n' || c == '\r' ) )
        {
            if( !current.IsEmpty() )
                names.push_back( current );

            current.Clear();
        }
        else
        {
            current += c;
        }
    }

    if( !current.IsEmpty() )
        names.push_back( current );

    return names;
}


/**
 * Bring a net name in the form a user would type it: upper case and without the escape sequences
 * and overbar markup.
 */
static wxString typedForm( const wxString& aName )
{
    wxString name = UnescapeString( aName );

    if( name.Contains( wxT( "~{" ) ) )
    {
        name.Replace( wxT( "~{" ), wxEmptyString );
        name.Replace( wxT( "}" ), wxEmptyString );
    }

    return name.Upper();
}


SHOW_NAME_RESULT SHOW_LOGIC::FindByName( const BOARD& aBoard, const wxString& aText )
{
    SHOW_NAME_RESULT result;

    for( const wxString& name : SplitNames( aText ) )
    {
        const wxString pattern = typedForm( name );
        std::set<int>  fullMatches;
        std::set<int>  shortMatches;
        bool           found = false;

        for( const NETINFO_ITEM* net : aBoard.GetNetInfo() )
        {
            if( net->GetNetCode() <= 0 )
                continue;

            if( typedForm( net->GetNetname() ).Matches( pattern ) )
                fullMatches.insert( net->GetNetCode() );
            else if( typedForm( net->GetShortNetname() ).Matches( pattern ) )
                shortMatches.insert( net->GetNetCode() );
        }

        const bool wildcard = pattern.Contains( wxT( "*" ) ) || pattern.Contains( wxT( "?" ) );

        // "SDA" means the net SDA if there is one, and otherwise any /sheet/SDA
        if( wildcard || fullMatches.empty() )
            fullMatches.insert( shortMatches.begin(), shortMatches.end() );

        for( int netCode : fullMatches )
        {
            result.m_Set.AddNet( netCode );
            found = true;
        }

        for( const FOOTPRINT* footprint : aBoard.Footprints() )
        {
            const wxString& reference = footprint->GetReference();

            if( !reference.IsEmpty() && reference.Upper().Matches( pattern ) )
            {
                result.m_Set.AddFootprint( footprint->m_Uuid );
                found = true;
            }
        }

        if( !found )
            result.m_NotFound.push_back( name );
    }

    return result;
}


SHOW_STATS SHOW_LOGIC::ComputeStats( const BOARD& aBoard, const std::set<int>& aNets )
{
    SHOW_STATS                         stats;
    std::shared_ptr<CONNECTIVITY_DATA> connectivity = aBoard.GetConnectivity();

    for( int netCode : aNets )
    {
        if( const RN_NET* net = connectivity->GetRatsnestForNet( netCode ) )
        {
            stats.m_UnroutedAirwires += std::ranges::count_if( net->GetUnsortedEdges(),
                                                               &RATSNEST_FILTER::IsEdgeValid );
        }
    }

    for( const PCB_TRACK* track : aBoard.Tracks() )
    {
        if( track->Type() != PCB_VIA_T && aNets.contains( track->GetNetCode() ) )
            stats.m_RoutedLength += track->GetLength();
    }

    for( const FOOTPRINT* footprint : aBoard.Footprints() )
    {
        for( const PAD* pad : footprint->Pads() )
        {
            if( aNets.contains( pad->GetNetCode() ) )
                stats.m_PadCount++;
        }
    }

    return stats;
}


std::optional<BOX2I> SHOW_LOGIC::AreaToReveal( const BOARD& aBoard, const SHOW_SET& aSet,
                                               const BOX2I& aViewport )
{
    struct EXTENT
    {
        BOX2I m_Box;
        bool  m_Valid = false;
        bool  m_Visible = false;
    };

    std::map<int, EXTENT> nets;
    EXTENT                all;
    bool                  hidden = false;

    auto extend =
            [&]( EXTENT& aExtent, const BOX2I& aBox )
            {
                if( aExtent.m_Valid )
                    aExtent.m_Box.Merge( aBox );
                else
                    aExtent.m_Box = aBox;

                aExtent.m_Valid = true;
                aExtent.m_Visible |= aViewport.Intersects( aBox );
            };

    auto extendNet =
            [&]( const BOARD_CONNECTED_ITEM* aItem )
            {
                if( aSet.Nets().contains( aItem->GetNetCode() ) )
                    extend( nets[aItem->GetNetCode()], aItem->GetBoundingBox() );
            };

    for( const PCB_TRACK* track : aBoard.Tracks() )
        extendNet( track );

    for( const ZONE* zone : aBoard.Zones() )
        extendNet( zone );

    for( const FOOTPRINT* footprint : aBoard.Footprints() )
    {
        for( const PAD* pad : footprint->Pads() )
            extendNet( pad );
    }

    for( const auto& [netCode, extent] : nets )
    {
        extend( all, extent.m_Box );
        hidden |= !extent.m_Visible;
    }

    for( const FOOTPRINT* footprint : aSet.ResolveFootprints( aBoard ) )
    {
        const BOX2I box = footprint->GetBoundingBox( false );

        extend( all, box );
        hidden |= !aViewport.Intersects( box );
    }

    if( !hidden )
        return std::nullopt;

    return all.m_Box;
}


SHOW_TOOL::SHOW_TOOL() :
        PCB_TOOL_BASE( "pcbnew.ShowTool" ),
        m_running( false )
{
}


SHOW_TOOL::~SHOW_TOOL() = default;


bool SHOW_TOOL::Init()
{
    CONDITIONAL_MENU& menu = m_menu->GetMenu();

    menu.AddItem( ACTIONS::cancelInteractive, SELECTION_CONDITIONS::ShowAlways, 1 );
    menu.AddSeparator( 1 );
    menu.AddItem( PCB_ACTIONS::showByName, SELECTION_CONDITIONS::ShowAlways, 2 );
    menu.AddSeparator( 2 );

    frame()->AddStandardSubMenus( *m_menu.get() );

    return true;
}


void SHOW_TOOL::Reset( RESET_REASON aReason )
{
    clearHover();

    if( aReason != MODEL_RELOAD && aReason != SUPERMODEL_RELOAD )
        return;

    // Net codes and items of the previous board mean nothing on the new one
    m_shown.Clear();
    m_highlight.Discard();

    if( getView() )
        renderSettings()->SetShownRatsnestNets( {} );
}


KIGFX::PCB_RENDER_SETTINGS* SHOW_TOOL::renderSettings() const
{
    return static_cast<KIGFX::PCB_RENDER_SETTINGS*>( getView()->GetPainter()->GetSettings() );
}


int SHOW_TOOL::Run( const TOOL_EVENT& aEvent )
{
    if( m_running )
        return 0;

    REENTRANCY_GUARD guard( &m_running );

    // Selected items are drawn in their own color, which would hide the highlight
    m_toolMgr->RunAction( ACTIONS::selectionClear );

    m_shown.Clear();
    m_highlight.Capture( *board(), *renderSettings() );

    frame()->PushTool( aEvent );
    Activate();

    controls()->ShowCursor( true );
    controls()->ForceCursorPosition( false );
    canvas()->SetCurrentCursor( KICURSOR::BULLSEYE );
    canvas()->Bind( wxEVT_LEAVE_WINDOW, &SHOW_TOOL::onMouseLeave, this );

    while( TOOL_EVENT* evt = Wait() )
    {
        // Anything but moving the mouse can change the board, or what is visible of it
        if( !evt->IsMotion() )
            m_hoverKey.reset();

        canvas()->SetCurrentCursor( KICURSOR::BULLSEYE );

        if( evt->IsCancelInteractive() )
        {
            break;
        }
        else if( evt->IsActivate() )
        {
            // The point editor runs in the background and does not replace us
            if( evt->IsPointEditor() )
            {
                evt->SetPassEvent();
                continue;
            }

            break;
        }
        else if( evt->IsClick( BUT_LEFT ) )
        {
            const bool      toggle = evt->Modifier( MD_CTRL ) || evt->Modifier( MD_SHIFT );
            const SHOW_PICK picked = pick( controls()->GetMousePosition() );

            if( picked.m_Footprint )
                m_shown.PickFootprint( picked.m_Footprint->m_Uuid, toggle );
            else if( !picked.Empty() )
                m_shown.PickNet( picked.m_NetCode, toggle );
            else if( !toggle )
                m_shown.Clear();

            clearHover();
            apply();
        }
        else if( evt->IsMotion() )
        {
            updateHover( controls()->GetMousePosition() );
            evt->SetPassEvent();
        }
        else if( evt->IsDblClick( BUT_LEFT ) || evt->IsDrag( BUT_LEFT ) )
        {
            // Swallow these, or the selection tool would act on them
        }
        else if( evt->IsClick( BUT_RIGHT ) )
        {
            m_menu->ShowContextMenu( selection() );
        }
        else if( evt->IsAction( &PCB_ACTIONS::showByName ) )
        {
            showByName();
        }
        else
        {
            evt->SetPassEvent();
        }
    }

    canvas()->Unbind( wxEVT_LEAVE_WINDOW, &SHOW_TOOL::onMouseLeave, this );
    clearHover();
    restore();
    canvas()->SetCurrentCursor( KICURSOR::ARROW );
    frame()->PopTool( aEvent );

    return 0;
}


SHOW_PICK SHOW_TOOL::pick( const VECTOR2D& aPosition ) const
{
    KIGFX::PCB_RENDER_SETTINGS* settings = renderSettings();
    const PCBNEW_SETTINGS&      cfg = *frame()->GetPcbNewSettings();
    const double                pixel = 1.0 / getView()->GetGAL()->GetWorldScale();

    std::optional<SHOW_AIRWIRE_HIT> airwire = SHOW_LOGIC::HitTestAirwires(
            *board()->GetConnectivity(),
            RATSNEST_VIEW_ITEM::MakeFilter( cfg, *settings, *getView() ), aPosition,
            AIRWIRE_TOLERANCE * pixel, cfg.m_Display.m_DisplayRatsnestLinesCurved );

    GENERAL_COLLECTORS_GUIDE guide = frame()->GetCollectorsGuide();
    guide.SetIgnoreZoneFills( false );
    guide.SetIgnoreNoNets( true );
    guide.SetPreferredLayer( static_cast<PCB_LAYER_ID>( getView()->GetTopLayer() ) );

    const bool         highContrast = settings->GetHighContrast();
    const PCB_LAYER_ID contrastLayer = settings->GetPrimaryHighContrastLayer();

    auto copperUnderCursor =
            [&]( const std::vector<KICAD_T>& aTypes )
            {
                std::vector<const BOARD_CONNECTED_ITEM*> items;
                GENERAL_COLLECTOR                        collector;

                collector.Collect( board(), aTypes, aPosition, guide );

                for( int i = 0; i < collector.GetCount(); ++i )
                {
                    const BOARD_ITEM* item = collector[i];
                    const LSET        layers = item->GetLayerSet();

                    if( !item->IsConnected() || ( layers & LSET::AllCuMask() ).none() )
                        continue;

                    if( highContrast && !layers.Contains( contrastLayer ) )
                        continue;

                    items.push_back( static_cast<const BOARD_CONNECTED_ITEM*>( item ) );
                }

                return items;
            };

    const int tolerance = guide.Accuracy();
    const int widthPercent = cfg.m_Plus.m_ShowHitPercent;

    // The collector knows just one tolerance; FindNets() has the one of each item
    guide.SetAccuracy( TRACK_HIT_AREA::LargestTolerance( *board(), widthPercent, tolerance ) );

    const SHOW_NETS_AT nets = SHOW_LOGIC::FindNets(
            copperUnderCursor( { PCB_PAD_T, PCB_VIA_T, PCB_TRACE_T, PCB_ARC_T, PCB_SHAPE_T } ),
            aPosition, tolerance, widthPercent );

    // Copper goes before everything that would still have to be looked for
    if( nets.m_Item > 0 )
        return SHOW_LOGIC::ResolvePick( airwire, AIRWIRE_ON_LINE * pixel, nets.m_Item, nullptr, 0 );

    guide.SetAccuracy( tolerance );

    int zoneNet = 0;

    for( const BOARD_CONNECTED_ITEM* zone : copperUnderCursor( { PCB_ZONE_T } ) )
    {
        if( zone->GetNetCode() > 0 )
        {
            zoneNet = zone->GetNetCode();
            break;
        }
    }

    GENERAL_COLLECTORS_GUIDE footprintGuide = frame()->GetCollectorsGuide();
    GENERAL_COLLECTOR        footprints;
    FOOTPRINT*               footprint = nullptr;

    footprints.Collect( board(), { PCB_FOOTPRINT_T }, aPosition, footprintGuide );

    // A small component can sit inside the outline of a larger one
    for( int i = 0; i < footprints.GetCount(); ++i )
    {
        FOOTPRINT* candidate = static_cast<FOOTPRINT*>( footprints[i] );

        if( !footprint
            || candidate->GetBoundingBox( false ).GetArea()
                       < footprint->GetBoundingBox( false ).GetArea() )
        {
            footprint = candidate;
        }
    }

    return SHOW_LOGIC::ResolvePick( airwire, AIRWIRE_ON_LINE * pixel, 0, footprint, zoneNet,
                                    nets.m_Margin );
}


void SHOW_TOOL::updateHover( const VECTOR2D& aPosition )
{
    if( !frame()->GetPcbNewSettings()->m_Plus.m_ShowHover )
    {
        clearHover();
        return;
    }

    const SHOW_PICK           picked = pick( aPosition );
    const std::pair<int, KIID> key( picked.m_NetCode,
                                    picked.m_Footprint ? picked.m_Footprint->m_Uuid : niluuid );

    if( m_hoverKey == key )
        return;

    clearHover();
    m_hoverKey = key;

    const bool shown = picked.m_Footprint ? m_shown.Footprints().contains( key.second )
                                          : m_shown.Nets().contains( key.first );

    if( picked.Empty() || shown )
        return;

    m_hoverItem = std::make_unique<SHOW_HOVER_ITEM>();

    if( picked.m_Footprint )
        m_hoverItem->AddFootprint( *picked.m_Footprint, *getView() );
    else
        m_hoverItem->AddNet( *board(), picked.m_NetCode, *getView() );

    getView()->Add( m_hoverItem.get() );
}


void SHOW_TOOL::clearHover()
{
    m_hoverKey.reset();

    // The item takes itself out of the view
    m_hoverItem.reset();
}


void SHOW_TOOL::onMouseLeave( wxMouseEvent& aEvent )
{
    clearHover();
    canvas()->Refresh();
    aEvent.Skip();
}


void SHOW_TOOL::showByName()
{
    WX_TEXT_ENTRY_DIALOG dlg( frame(),
                              _( "Net names or reference designators, separated by spaces.\n"
                                 "* and ? are wildcards." ),
                              _( "Show by Name" ), m_lastNames, true );

    if( dlg.ShowModal() != wxID_OK )
        return;

    const wxString text = dlg.GetValue();

    if( SHOW_LOGIC::SplitNames( text ).empty() )
        return;

    m_lastNames = text;

    SHOW_NAME_RESULT result = SHOW_LOGIC::FindByName( *board(), text );

    if( !result.m_Set.Empty() )
    {
        m_shown = result.m_Set;
        apply();
        reveal();
    }

    if( result.m_NotFound.empty() )
    {
        frame()->GetInfoBar()->Dismiss();
    }
    else
    {
        wxString names;

        for( const wxString& name : result.m_NotFound )
            names += ( names.IsEmpty() ? wxString() : wxString( wxT( ", " ) ) ) + name;

        frame()->GetInfoBar()->ShowMessageFor( wxString::Format( _( "Not found: %s" ), names ),
                                               10000, wxICON_WARNING );
    }
}


void SHOW_TOOL::reveal()
{
    KIGFX::VIEW* view = getView();
    const BOX2D  viewport = view->GetViewport();

    std::optional<BOX2I> area = SHOW_LOGIC::AreaToReveal( *board(), m_shown,
                                                          BOX2ISafe( viewport ) );

    if( !area )
        return;

    // Keep the zoom level when the area fits, and otherwise zoom out just far enough
    constexpr double MARGIN = 1.2;
    const double     excess = std::max( area->GetWidth() * MARGIN / viewport.GetWidth(),
                                        area->GetHeight() * MARGIN / viewport.GetHeight() );

    if( excess > 1.0 )
        view->SetScale( view->GetScale() / excess );

    view->SetCenter( VECTOR2D( area->Centre() ) );
    canvas()->Refresh();
}


void SHOW_TOOL::apply()
{
    redraw( m_highlight.Apply( *board(), *renderSettings(), m_shown ) );
    updateMsgPanel();
}


void SHOW_TOOL::restore()
{
    m_shown.Clear();
    redraw( m_highlight.Restore( *board(), *renderSettings() ) );
    frame()->SetMsgPanel( board() );
}


void SHOW_TOOL::redraw( const std::vector<FOOTPRINT*>& aFootprints )
{
    for( FOOTPRINT* footprint : aFootprints )
        view()->Update( footprint, KIGFX::REPAINT );

    getView()->UpdateAllLayersColor();
    canvas()->RedrawRatsnest();
    canvas()->Refresh();
}


void SHOW_TOOL::updateMsgPanel()
{
    if( m_shown.Empty() )
    {
        frame()->SetMsgPanel( board() );
        return;
    }

    const std::vector<FOOTPRINT*> footprints = m_shown.ResolveFootprints( *board() );
    const std::set<int>           airwireNets = m_shown.AirwireNets( *board() );
    std::vector<MSG_PANEL_ITEM>   items;

    if( footprints.size() == 1 && m_shown.Nets().empty() )
    {
        const FOOTPRINT* footprint = footprints.front();

        items.emplace_back( _( "Reference" ), footprint->GetReference() );
        items.emplace_back( _( "Value" ), footprint->GetValue() );
        items.emplace_back( _( "Footprint" ), footprint->GetFPID().GetUniStringLibId() );
        items.emplace_back( _( "Pads" ), wxString::Format( wxT( "%zu" ), footprint->Pads().size() ) );
        items.emplace_back( _( "Nets" ), wxString::Format( wxT( "%zu" ), airwireNets.size() ) );
        items.emplace_back( _( "Unrouted Airwires on Nets" ),
                            wxString::Format( wxT( "%d" ),
                                              SHOW_LOGIC::ComputeStats( *board(), airwireNets )
                                                      .m_UnroutedAirwires ) );
    }
    else
    {
        if( m_shown.Nets().size() == 1 && footprints.empty() )
        {
            if( NETINFO_ITEM* net = board()->FindNet( *m_shown.Nets().begin() ) )
            {
                items.emplace_back( _( "Net Name" ), UnescapeString( net->GetNetname() ) );
                items.emplace_back( _( "Net Class" ),
                                    net->GetNetClass()->GetHumanReadableName() );
            }
        }
        else
        {
            items.emplace_back( _( "Shown Nets" ),
                                wxString::Format( wxT( "%zu" ), m_shown.Nets().size() ) );
            items.emplace_back( _( "Shown Components" ),
                                wxString::Format( wxT( "%zu" ), footprints.size() ) );
        }

        const SHOW_STATS stats = SHOW_LOGIC::ComputeStats( *board(), airwireNets );

        items.emplace_back( _( "Unrouted Airwires" ),
                            wxString::Format( wxT( "%d" ), stats.m_UnroutedAirwires ) );
        items.emplace_back( _( "Routed Length" ),
                            frame()->MessageTextFromValue( stats.m_RoutedLength ) );
        items.emplace_back( _( "Pads" ), wxString::Format( wxT( "%d" ), stats.m_PadCount ) );
    }

    frame()->SetMsgPanel( items );
}


void SHOW_TOOL::setTransitions()
{
    Go( &SHOW_TOOL::Run, PCB_ACTIONS::showTool.MakeEvent() );
}

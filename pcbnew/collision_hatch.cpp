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

#include "collision_hatch.h"

#include <algorithm>

#include <core/profile.h>
#include <footprint.h>
#include <gal/graphics_abstraction_layer.h>
#include <pcb_painter.h>
#include <view/view.h>
#include <wx/log.h>
#include <zone.h>


/// Distance between the hatch lines; closer together in a small area, so that it has a few too.
static constexpr int HATCH_SPACING = pcbIUScale.mmToIU( 0.2 );
static constexpr int HATCH_MIN_SPACING = pcbIUScale.mmToIU( 0.02 );
static constexpr int HATCH_LINES_PER_AREA = 6;

/// Width of the hatch lines, relative to their distance and at least in pixels.
static constexpr double HATCH_LINE_WIDTH = 0.25;
static constexpr double HATCH_MIN_PIXELS = 1.2;

static const wxChar traceCollisionHatch[] = wxT( "KICAD_COLLISION_HATCH" );


static int hatchSpacing( const SHAPE_POLY_SET& aArea )
{
    const BOX2I box = aArea.BBox();

    // The lines are diagonal, so this many cross the box
    const int64_t spacing = ( static_cast<int64_t>( box.GetWidth() ) + box.GetHeight() )
                            / HATCH_LINES_PER_AREA;

    return static_cast<int>( std::clamp<int64_t>( spacing, HATCH_MIN_SPACING, HATCH_SPACING ) );
}


COLLISION_HATCH_ITEM::COLLISION_HATCH_ITEM( COPPER_COLLISION&& aCollision ) :
        EDA_ITEM( NOT_USED ), // This item is never added to a BOARD so it needs no type
        m_area( std::move( aCollision.m_Area ) ),
        m_layers( aCollision.m_Layers ),
        m_overlap( aCollision.m_Overlap )
{
    m_lines = m_area.GenerateHatchLines( { 1.0 }, hatchSpacing( m_area ), -1 );

    for( const BOARD_ITEM* item : { aCollision.m_ItemA, aCollision.m_ItemB } )
    {
        m_owners.insert( item->m_Uuid );

        if( const FOOTPRINT* footprint = item->GetParentFootprint() )
            m_owners.insert( footprint->m_Uuid );

        // The cells of a table report their changes as the table
        if( item->Type() == PCB_TABLECELL_T )
            m_owners.insert( item->GetParent()->m_Uuid );
    }
}


const BOX2I COLLISION_HATCH_ITEM::ViewBBox() const
{
    return m_area.BBox( HATCH_SPACING );
}


std::vector<int> COLLISION_HATCH_ITEM::ViewGetLayers() const
{
    // On top of the copper and below the DRC markers.  It can't be selected on this layer
    return { LAYER_MARKER_SHADOWS };
}


double COLLISION_HATCH_ITEM::ViewGetLOD( int aLayer, const KIGFX::VIEW* aView ) const
{
    const KIGFX::RENDER_SETTINGS* settings = aView->GetPainter()->GetSettings();

    if( settings->GetHighContrast() )
        return m_layers.Contains( settings->GetPrimaryHighContrastLayer() ) ? LOD_SHOW : LOD_HIDE;

    for( PCB_LAYER_ID layer : m_layers )
    {
        if( aView->IsLayerVisible( layer ) )
            return LOD_SHOW;
    }

    return LOD_HIDE;
}


void COLLISION_HATCH_ITEM::ViewDraw( int aLayer, KIGFX::VIEW* aView ) const
{
    KIGFX::GAL*             gal = aView->GetGAL();
    KIGFX::GAL_SCOPED_ATTRS scopedAttrs( *gal, KIGFX::GAL_SCOPED_ATTRS::ALL_ATTRS );

    // Lighter than the markers, because the default colors of these and of the front copper are
    // almost the same.  The dark edge keeps the lines visible on light copper.
    const KIGFX::COLOR4D error = aView->GetPainter()->GetSettings()->GetLayerColor( LAYER_DRC_ERROR );
    const KIGFX::COLOR4D color = error.Brightened( 0.6 ).WithAlpha( 1.0 );
    const KIGFX::COLOR4D edge = error.Darkened( 0.7 ).WithAlpha( 0.8 );
    const double         pixel = 1.0 / gal->GetWorldScale();
    const double         width = std::max( hatchSpacing( m_area ) * HATCH_LINE_WIDTH,
                                           HATCH_MIN_PIXELS * pixel );

    gal->SetIsFill( false );
    gal->SetIsStroke( true );

    auto draw =
            [&]( const KIGFX::COLOR4D& aColor, double aWidth )
            {
                gal->SetStrokeColor( aColor );
                gal->SetLineWidth( aWidth );

                for( const SEG& line : m_lines )
                    gal->DrawLine( line.A, line.B );

                for( int i = 0; i < m_area.OutlineCount(); ++i )
                {
                    for( const SHAPE_LINE_CHAIN& contour : m_area.CPolygon( i ) )
                        gal->DrawPolyline( contour );
                }
            };

    draw( edge, width * 2.0 );

    // A smaller depth is closer to the viewer
    gal->AdvanceDepth();
    draw( color, width );
}


COLLISION_HATCH::COLLISION_HATCH( KIGFX::VIEW* aView, std::function<bool()> aEnabled,
                                  std::function<void()> aRequestUpdate ) :
        m_board( nullptr ),
        m_view( aView ),
        m_enabled( std::move( aEnabled ) ),
        m_requestUpdate( std::move( aRequestUpdate ) ),
        m_checkAll( false ),
        m_wasEnabled( m_enabled() ),
        m_missedChanges( false )
{
}


COLLISION_HATCH::~COLLISION_HATCH() = default;


void COLLISION_HATCH::SetBoard( BOARD* aBoard )
{
    // The previous board is gone already, and its listeners with it
    m_board = aBoard;

    clear();
    m_changed.clear();
    m_staleFills.clear();
    m_checkAll = false;
    m_missedChanges = false;

    if( m_board )
        m_board->AddListener( this );
}


void COLLISION_HATCH::requestUpdate()
{
    if( m_requestUpdate )
        m_requestUpdate();
}


void COLLISION_HATCH::CheckAll()
{
    if( !m_board || !m_enabled() )
        return;

    m_checkAll = true;
    requestUpdate();
}


void COLLISION_HATCH::ZonesFilled( const std::vector<ZONE*>& aZones )
{
    if( !m_board || !m_enabled() )
        return;

    // Zones filled now are reliable again, even if changes were missed.  The others are not
    if( m_missedChanges )
    {
        for( const ZONE* zone : m_board->Zones() )
            m_staleFills.insert( zone->m_Uuid );

        m_missedChanges = false;
    }

    for( const ZONE* zone : aZones )
        m_staleFills.erase( zone->m_Uuid );

    CheckAll();
}


void COLLISION_HATCH::SettingsChanged()
{
    const bool enabled = m_enabled();

    if( enabled == m_wasEnabled )
        return;

    m_wasEnabled = enabled;

    if( enabled )
    {
        CheckAll();
    }
    else
    {
        clear();
        m_changed.clear();
        m_checkAll = false;
    }
}


void COLLISION_HATCH::clear()
{
    m_byOwner.clear();

    // The items take themselves out of the view
    m_items.clear();
}


void COLLISION_HATCH::drop( const KIID& aOwner )
{
    auto it = m_byOwner.find( aOwner );

    if( it == m_byOwner.end() )
        return;

    const std::set<const COLLISION_HATCH_ITEM*> items = std::move( it->second );
    m_byOwner.erase( it );

    for( const COLLISION_HATCH_ITEM* item : items )
    {
        for( const KIID& owner : item->GetOwners() )
        {
            if( auto other = m_byOwner.find( owner ); other != m_byOwner.end() )
            {
                other->second.erase( item );

                if( other->second.empty() )
                    m_byOwner.erase( other );
            }
        }

        m_items.erase( item );
    }
}


void COLLISION_HATCH::add( std::vector<COPPER_COLLISION>&& aCollisions )
{
    for( COPPER_COLLISION& collision : aCollisions )
    {
        auto item = std::make_unique<COLLISION_HATCH_ITEM>( std::move( collision ) );

        for( const KIID& owner : item->GetOwners() )
            m_byOwner[owner].insert( item.get() );

        if( m_view )
            m_view->Add( item.get() );

        const COLLISION_HATCH_ITEM* key = item.get();
        m_items.emplace( key, std::move( item ) );
    }
}


void COLLISION_HATCH::itemRemoved( const BOARD_ITEM* aItem )
{
    if( !m_enabled() )
        return;

    drop( aItem->m_Uuid );
    m_changed.erase( aItem->m_Uuid );
}


void COLLISION_HATCH::itemChanged( const BOARD_ITEM* aItem )
{
    if( aItem->Type() == PCB_MARKER_T || aItem->Type() == PCB_NETINFO_T )
        return;

    if( !m_enabled() )
    {
        m_missedChanges = true;
        return;
    }

    drop( aItem->m_Uuid );

    if( aItem->Type() == PCB_ZONE_T && !static_cast<const ZONE*>( aItem )->IsTeardropArea() )
    {
        // Until ZonesFilled() says otherwise
        m_staleFills.insert( aItem->m_Uuid );
        return;
    }

    m_changed.insert( aItem->m_Uuid );
    requestUpdate();
}


void COLLISION_HATCH::markStaleFills( const std::vector<BOARD_ITEM*>& aItems )
{
    const int clearance = m_board->GetMaxClearanceValue();

    for( const BOARD_ITEM* item : aItems )
    {
        BOX2I box = item->GetBoundingBox();
        box.Inflate( clearance );

        for( const ZONE* zone : m_board->Zones() )
        {
            if( zone != item && !zone->IsTeardropArea() && !zone->GetIsRuleArea()
                && zone->GetBoundingBox().Intersects( box )
                && ( zone->GetLayerSet() & item->GetLayerSet() ).any() )
            {
                m_staleFills.insert( zone->m_Uuid );
            }
        }
    }
}


void COLLISION_HATCH::Update()
{
    if( !m_board || !m_enabled() || ( !m_checkAll && m_changed.empty() ) )
        return;

    // Displaying the board anew empties the view
    if( m_view )
    {
        for( const auto& [key, item] : m_items )
        {
            if( !m_view->HasItem( item.get() ) )
                m_view->Add( item.get() );
        }
    }

    PROF_TIMER               timer;
    std::vector<BOARD_ITEM*> items;

    for( const KIID& id : m_changed )
    {
        if( BOARD_ITEM* item = m_board->ResolveItem( id, true ) )
        {
            for( BOARD_ITEM* copper : COPPER_COLLISIONS::CopperItems( item ) )
                items.push_back( copper );
        }
    }

    m_changed.clear();

    // A footprint and its pad can both be reported
    std::sort( items.begin(), items.end() );
    items.erase( std::unique( items.begin(), items.end() ), items.end() );

    markStaleFills( items );

    if( m_checkAll )
    {
        m_checkAll = false;
        clear();
        add( COPPER_COLLISIONS::FindAll( *m_board,
                [&]( const ZONE* aZone )
                {
                    return !m_missedChanges && aZone->IsFilled() && !aZone->NeedRefill()
                           && !m_staleFills.contains( aZone->m_Uuid );
                } ) );

        wxLogTrace( traceCollisionHatch, wxT( "entire board: %zu collisions in %.2f ms" ),
                    m_items.size(), timer.msecs() );
    }
    else
    {
        // An item can have been reported again after its hatching was made
        for( const BOARD_ITEM* item : items )
            drop( item->m_Uuid );

        const size_t before = m_items.size();
        add( COPPER_COLLISIONS::Find( *m_board, items ) );

        wxLogTrace( traceCollisionHatch, wxT( "%zu changed items: %zu collisions in %.2f ms" ),
                    items.size(), m_items.size() - before, timer.msecs() );
    }
}


void COLLISION_HATCH::OnBoardItemAdded( BOARD& aBoard, BOARD_ITEM* aItem )
{
    itemChanged( aItem );
}


void COLLISION_HATCH::OnBoardItemsAdded( BOARD& aBoard, std::vector<BOARD_ITEM*>& aItems )
{
    for( const BOARD_ITEM* item : aItems )
        itemChanged( item );
}


void COLLISION_HATCH::OnBoardItemRemoved( BOARD& aBoard, BOARD_ITEM* aItem )
{
    itemRemoved( aItem );
}


void COLLISION_HATCH::OnBoardItemsRemoved( BOARD& aBoard, std::vector<BOARD_ITEM*>& aItems )
{
    for( const BOARD_ITEM* item : aItems )
        itemRemoved( item );
}


void COLLISION_HATCH::OnBoardItemChanged( BOARD& aBoard, BOARD_ITEM* aItem )
{
    itemChanged( aItem );
}


void COLLISION_HATCH::OnBoardItemsChanged( BOARD& aBoard, std::vector<BOARD_ITEM*>& aItems )
{
    for( const BOARD_ITEM* item : aItems )
        itemChanged( item );
}


void COLLISION_HATCH::OnBoardNetSettingsChanged( BOARD& aBoard )
{
    if( !m_enabled() || m_items.empty() )
        return;

    // The clearances can be different now, so look again at what is hatched
    for( const auto& [owner, items] : m_byOwner )
    {
        const BOARD_ITEM* item = m_board->ResolveItem( owner, true );

        // The hatching at a zone stays until the next check of the entire board
        if( item && item->Type() != PCB_FOOTPRINT_T && item->Type() != PCB_ZONE_T )
            m_changed.insert( owner );
    }

    requestUpdate();
}


void COLLISION_HATCH::OnBoardCompositeUpdate( BOARD& aBoard, std::vector<BOARD_ITEM*>& aAdded,
                                              std::vector<BOARD_ITEM*>& aRemoved,
                                              std::vector<BOARD_ITEM*>& aChanged )
{
    for( const BOARD_ITEM* item : aRemoved )
        itemRemoved( item );

    for( const BOARD_ITEM* item : aAdded )
        itemChanged( item );

    for( const BOARD_ITEM* item : aChanged )
        itemChanged( item );
}

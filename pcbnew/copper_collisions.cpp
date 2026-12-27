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

#include "copper_collisions.h"

#include <algorithm>
#include <map>
#include <memory>
#include <unordered_map>
#include <unordered_set>

#include <board.h>
#include <board_connected_item.h>
#include <board_design_settings.h>
#include <drc/drc_engine.h>
#include <drc/drc_item.h>
#include <drc/drc_rule.h>
#include <footprint.h>
#include <geometry/rtree/packed_rtree.h>
#include <geometry/shape_null.h>
#include <pad.h>
#include <pcb_field.h>
#include <pcb_shape.h>
#include <pcb_table.h>
#include <pcb_tablecell.h>
#include <pcb_track.h>
#include <thread_pool.h>
#include <zone.h>


/// The copper of an item on one layer.
struct LAYER_COPPER
{
    BOARD_ITEM*               m_Item = nullptr;
    PCB_LAYER_ID              m_Layer = UNDEFINED_LAYER;
    std::shared_ptr<SHAPE>    m_Shape; ///< Keeps m_Parts alive
    std::vector<const SHAPE*> m_Parts;
};


struct COPPER_PART
{
    BOARD_ITEM*  m_Item;
    const SHAPE* m_Shape;
};


using COPPER_TREE = KIRTREE::PACKED_RTREE<COPPER_PART, int, 2>;
using COPPER_TREES = std::map<PCB_LAYER_ID, COPPER_TREE>;


static bool isTrackOrVia( const BOARD_ITEM* aItem )
{
    return aItem->Type() == PCB_TRACE_T || aItem->Type() == PCB_ARC_T || aItem->Type() == PCB_VIA_T;
}


/// A teardrop is stored as a zone, but it belongs to its track.
static bool isFilledZone( const BOARD_ITEM* aItem )
{
    return aItem->Type() == PCB_ZONE_T && !static_cast<const ZONE*>( aItem )->IsTeardropArea();
}


static bool isCopperItem( const BOARD_ITEM* aItem )
{
    switch( aItem->Type() )
    {
    case PCB_TRACE_T:
    case PCB_ARC_T:
    case PCB_VIA_T:
    case PCB_PAD_T:
        return true;

    case PCB_SHAPE_T:
    case PCB_TEXT_T:
    case PCB_TEXTBOX_T:
    case PCB_TABLE_T:
    case PCB_TABLECELL_T:
    case PCB_BARCODE_T:
    case PCB_DIM_ALIGNED_T:
    case PCB_DIM_CENTER_T:
    case PCB_DIM_RADIAL_T:
    case PCB_DIM_ORTHOGONAL_T:
    case PCB_DIM_LEADER_T:
        return aItem->IsOnCopperLayer();

    case PCB_FIELD_T:
        return aItem->IsOnCopperLayer() && static_cast<const PCB_FIELD*>( aItem )->IsVisible();

    case PCB_ZONE_T:
        return aItem->IsOnCopperLayer() && !static_cast<const ZONE*>( aItem )->GetIsRuleArea();

    default:
        return false;
    }
}


std::vector<BOARD_ITEM*> COPPER_COLLISIONS::CopperItems( BOARD_ITEM* aItem )
{
    std::vector<BOARD_ITEM*> items;

    auto add =
            [&]( BOARD_ITEM* aCandidate )
            {
                if( isCopperItem( aCandidate ) )
                    items.push_back( aCandidate );
            };

    if( aItem->Type() == PCB_FOOTPRINT_T )
    {
        FOOTPRINT* footprint = static_cast<FOOTPRINT*>( aItem );

        for( PAD* pad : footprint->Pads() )
            add( pad );

        for( BOARD_ITEM* graphic : footprint->GraphicalItems() )
            add( graphic );

        for( PCB_FIELD* field : footprint->GetFields() )
            add( field );

        for( ZONE* zone : footprint->Zones() )
            add( zone );
    }
    else
    {
        add( aItem );

        if( aItem->Type() == PCB_TABLE_T )
        {
            for( PCB_TABLECELL* cell : static_cast<PCB_TABLE*>( aItem )->GetCells() )
                add( cell );
        }
    }

    return items;
}


static int netCodeOf( const BOARD_ITEM* aItem )
{
    if( !aItem->IsConnected() )
        return 0;

    return std::max( static_cast<const BOARD_CONNECTED_ITEM*>( aItem )->GetNetCode(), 0 );
}


static bool isInSameNetTieGroup( const FOOTPRINT* aFootprint, const BOARD_ITEM* aA, const BOARD_ITEM* aB )
{
    if( !aFootprint->IsNetTie() )
        return false;

    const std::map<wxString, int> groups = aFootprint->MapPadNumbersToNetTieGroups();

    // -1 for a pad in no group, and nothing for a graphic
    auto groupOf =
            [&]( const BOARD_ITEM* aItem ) -> std::optional<int>
            {
                if( aItem->Type() != PCB_PAD_T )
                    return std::nullopt;

                auto it = groups.find( static_cast<const PAD*>( aItem )->GetNumber() );
                return it == groups.end() ? -1 : it->second;
            };

    const std::optional<int> groupA = groupOf( aA );
    const std::optional<int> groupB = groupOf( aB );

    if( groupA && groupB )
        return *groupA >= 0 && groupA == groupB;

    return groupA.value_or( -1 ) >= 0 || groupB.value_or( -1 ) >= 0;
}


/**
 * Decide if two items are supposed to keep distance at all.  These are the exceptions of
 * DRC_TEST_PROVIDER_COPPER_CLEARANCE.
 */
static bool mustKeepDistance( const BOARD_ITEM* aA, const BOARD_ITEM* aB )
{
    const int  netA = netCodeOf( aA );
    const int  netB = netCodeOf( aB );
    const bool padA = aA->Type() == PCB_PAD_T;
    const bool padB = aB->Type() == PCB_PAD_T;

    if( netA > 0 && netA == netB )
        return false;

    // Without a net, only pads are certain to be conductors of their own
    if( netA == 0 && netB == 0 && !( padA && ( padB || !aB->IsConnected() ) )
        && !( padB && !aA->IsConnected() ) )
    {
        return false;
    }

    // A free pad takes the net of its track
    if( ( padA && static_cast<const PAD*>( aA )->IsFreePad() && isTrackOrVia( aB ) )
        || ( padB && static_cast<const PAD*>( aB )->IsFreePad() && isTrackOrVia( aA ) ) )
    {
        return false;
    }

    if( const FOOTPRINT* footprint = aA->GetParentFootprint(); footprint && footprint == aB->GetParentFootprint() )
    {
        if( aA->Type() == PCB_SHAPE_T && aB->Type() == PCB_SHAPE_T )
            return false;

        if( padA && padB && static_cast<const PAD*>( aA )->SameLogicalPadAs( static_cast<const PAD*>( aB ) ) )
            return false;

        if( isInSameNetTieGroup( footprint, aA, aB ) )
            return false;
    }

    for( const auto& [item, other] : { std::pair( aA, aB ), std::pair( aB, aA ) } )
    {
        if( !isFilledZone( other ) )
            continue;

        // Knockout text is meant to lie in a zone, and the graphics of a net tie join a zone to a pad
        if( item->IsKnockout() )
            return false;

        if( item->Type() == PCB_SHAPE_T && item->GetParentFootprint()
            && item->GetParentFootprint()->IsNetTie() )
        {
            return false;
        }
    }

    return true;
}


class COLLISION_FINDER
{
public:
    COLLISION_FINDER( BOARD& aBoard ) :
            m_board( aBoard ),
            m_settings( aBoard.GetDesignSettings() ),
            m_engine( m_settings.m_DRCEngine ),
            m_copperLayers( LSET::AllCuMask( aBoard.GetCopperLayerCount() ) ),
            m_maxClearance( 0 )
    {
        if( m_engine && m_engine->RulesValid() )
            m_maxClearance = std::min( aBoard.GetMaxClearanceValue(), INT_MAX / 3 );

        // The rules look at this cache, which is otherwise only made by the DRC and the zone filler
        for( FOOTPRINT* footprint : aBoard.Footprints() )
        {
            if( footprint->IsNetTie() )
                footprint->BuildNetTieCache();
        }
    }

    bool IsReady() const { return m_engine && m_engine->RulesValid(); }

    std::vector<COPPER_COLLISION> Find( const std::vector<BOARD_ITEM*>& aItems )
    {
        // A handful of boxes is quicker to compare with than to have the whole area between them
        constexpr size_t maxBoxes = 16;

        std::vector<BOX2I> boxes;

        for( const BOARD_ITEM* item : aItems )
        {
            BOX2I box = item->GetBoundingBox();
            box.Inflate( m_maxClearance );

            if( boxes.size() < maxBoxes )
                boxes.push_back( box );
            else
                boxes.back().Merge( box );
        }

        std::vector<LAYER_COPPER> references;
        std::vector<LAYER_COPPER> others;

        for( BOARD_ITEM* item : aItems )
        {
            if( isFilledZone( item ) )
                continue;

            m_references.insert( item );
            addCopper( item, references );
        }

        if( references.empty() )
            return {};

        forEachCopperItem(
                [&]( BOARD_ITEM* aItem )
                {
                    if( isFilledZone( aItem ) )
                        return;

                    const BOX2I box = aItem->GetBoundingBox();

                    if( std::any_of( boxes.begin(), boxes.end(),
                                     [&]( const BOX2I& aBox )
                                     {
                                         return aBox.Intersects( box );
                                     } ) )
                    {
                        addCopper( aItem, others );
                    }
                } );

        m_items = buildTrees( others );

        return run( references );
    }

    std::vector<COPPER_COLLISION> FindAll( const COPPER_COLLISIONS::ZONE_FILTER& aUseFill )
    {
        std::vector<BOARD_ITEM*> items;
        std::vector<BOARD_ITEM*> filledZones;

        forEachCopperItem(
                [&]( BOARD_ITEM* aItem )
                {
                    m_references.insert( aItem );

                    if( !isFilledZone( aItem ) )
                        items.push_back( aItem );
                    else if( aUseFill( static_cast<ZONE*>( aItem ) ) )
                        filledZones.push_back( aItem );
                } );

        std::vector<LAYER_COPPER> references = copperOf( items );
        std::vector<LAYER_COPPER> zones = copperOf( filledZones );

        m_items = buildTrees( references );
        m_zones = buildTrees( zones );

        std::move( zones.begin(), zones.end(), std::back_inserter( references ) );

        return run( references );
    }

private:
    struct CONTACT
    {
        int                              m_Clearance = -1; ///< Not known yet
        bool                             m_Ignore = false;
        bool                             m_Overlap = false;
        bool                             m_NetTie = false; ///< One of both is in a net tie footprint
        std::unordered_set<const SHAPE*> m_PartsA;
        std::unordered_set<const SHAPE*> m_PartsB;

        /// The parts of which the copper itself overlaps
        std::unordered_set<const SHAPE*> m_OverlapA;
        std::unordered_set<const SHAPE*> m_OverlapB;
    };

    template <typename FUNC>
    void forEachCopperItem( FUNC aFunc )
    {
        for( PCB_TRACK* track : m_board.Tracks() )
            aFunc( track );

        for( FOOTPRINT* footprint : m_board.Footprints() )
        {
            for( BOARD_ITEM* item : COPPER_COLLISIONS::CopperItems( footprint ) )
                aFunc( item );
        }

        for( BOARD_ITEM* drawing : m_board.Drawings() )
        {
            for( BOARD_ITEM* item : COPPER_COLLISIONS::CopperItems( drawing ) )
                aFunc( item );
        }

        for( ZONE* zone : m_board.Zones() )
        {
            if( isCopperItem( zone ) )
                aFunc( zone );
        }
    }

    void addCopper( BOARD_ITEM* aItem, std::vector<LAYER_COPPER>& aCopper ) const
    {
        // The fill of a zone or teardrop can only be compared by its triangles
        if( aItem->Type() == PCB_ZONE_T )
            static_cast<ZONE*>( aItem )->CacheTriangulation();

        LSET( aItem->GetLayerSet() & m_copperLayers ).RunOnLayers(
                [&]( PCB_LAYER_ID aLayer )
                {
                    // Just a hole here, which has a clearance of its own
                    if( aItem->Type() == PCB_PAD_T && !static_cast<PAD*>( aItem )->FlashLayer( aLayer ) )
                        return;

                    if( aItem->Type() == PCB_VIA_T && !static_cast<PCB_VIA*>( aItem )->FlashLayer( aLayer ) )
                        return;

                    LAYER_COPPER copper{ aItem, aLayer, aItem->GetEffectiveShape( aLayer ), {} };

                    if( !copper.m_Shape || dynamic_cast<const SHAPE_NULL*>( copper.m_Shape.get() ) )
                        return;

                    if( copper.m_Shape->HasIndexableSubshapes() )
                        copper.m_Shape->GetIndexableSubshapes( copper.m_Parts );
                    else
                        copper.m_Parts.push_back( copper.m_Shape.get() );

                    aCopper.push_back( std::move( copper ) );
                } );
    }

    std::vector<LAYER_COPPER> copperOf( const std::vector<BOARD_ITEM*>& aItems ) const
    {
        std::vector<std::vector<LAYER_COPPER>> perItem( aItems.size() );
        std::vector<LAYER_COPPER>              copper;

        GetKiCadThreadPool().submit_loop( size_t( 0 ), aItems.size(),
                [&]( size_t aIndex )
                {
                    addCopper( aItems[aIndex], perItem[aIndex] );
                } ).wait();

        for( std::vector<LAYER_COPPER>& list : perItem )
            std::move( list.begin(), list.end(), std::back_inserter( copper ) );

        return copper;
    }

    static COPPER_TREES buildTrees( const std::vector<LAYER_COPPER>& aCopper )
    {
        std::map<PCB_LAYER_ID, COPPER_TREE::Builder> builders;
        COPPER_TREES                                 trees;

        for( const LAYER_COPPER& copper : aCopper )
        {
            COPPER_TREE::Builder& builder = builders[copper.m_Layer];

            for( const SHAPE* part : copper.m_Parts )
            {
                const BOX2I box = part->BBox();
                const int   min[2] = { box.GetLeft(), box.GetTop() };
                const int   max[2] = { box.GetRight(), box.GetBottom() };

                builder.Add( min, max, { copper.m_Item, part } );
            }
        }

        for( auto& [layer, builder] : builders )
            trees.emplace( layer, builder.Build() );

        return trees;
    }

    std::vector<COPPER_COLLISION> run( const std::vector<LAYER_COPPER>& aReferences )
    {
        std::vector<std::vector<COPPER_COLLISION>> found( aReferences.size() );

        auto test =
                [&]( size_t aIndex )
                {
                    found[aIndex] = testCopper( aReferences[aIndex] );
                };

        if( aReferences.size() < 100 )
        {
            for( size_t i = 0; i < aReferences.size(); ++i )
                test( i );
        }
        else
        {
            GetKiCadThreadPool().submit_loop( size_t( 0 ), aReferences.size(), test ).wait();
        }

        // Join the layers on which a pair collides in the same way, such as two through vias
        std::vector<COPPER_COLLISION>                                   collisions;
        std::map<std::pair<BOARD_ITEM*, BOARD_ITEM*>, std::vector<size_t>> pairs;

        for( std::vector<COPPER_COLLISION>& list : found )
        {
            for( COPPER_COLLISION& collision : list )
            {
                std::vector<size_t>& known = pairs[std::minmax( collision.m_ItemA, collision.m_ItemB )];

                auto it = std::find_if( known.begin(), known.end(),
                                        [&]( size_t aIndex )
                                        {
                                            return collisions[aIndex].m_Overlap == collision.m_Overlap
                                                   && collisions[aIndex].m_Area.GetHash()
                                                              == collision.m_Area.GetHash();
                                        } );

                if( it != known.end() )
                {
                    collisions[*it].m_Layers |= collision.m_Layers;
                }
                else
                {
                    known.push_back( collisions.size() );
                    collisions.push_back( std::move( collision ) );
                }
            }
        }

        return collisions;
    }

    /// Prevent that a pair is found from both sides.
    bool isTurnOf( const BOARD_ITEM* aItem, const BOARD_ITEM* aOther ) const
    {
        if( isFilledZone( aOther ) != isFilledZone( aItem ) )
            return isFilledZone( aOther );

        return !m_references.contains( aOther ) || aItem->m_Uuid < aOther->m_Uuid;
    }

    void prepare( CONTACT& aContact, BOARD_ITEM* aItem, BOARD_ITEM* aOther, PCB_LAYER_ID aLayer ) const
    {
        aContact.m_Clearance = 0;
        aContact.m_Ignore = true;

        if( !isTurnOf( aItem, aOther ) || !mustKeepDistance( aItem, aOther ) )
            return;

        const DRC_CONSTRAINT constraint = m_engine->EvalRules( CLEARANCE_CONSTRAINT, aItem, aOther, aLayer );

        if( constraint.GetSeverity() == RPT_SEVERITY_IGNORE )
            return;

        const int clearance = constraint.GetValue().Min();

        if( clearance <= 0 )
            return;

        aContact.m_Ignore = false;

        for( const BOARD_ITEM* item : { aItem, aOther } )
        {
            if( const FOOTPRINT* footprint = item->GetParentFootprint() )
                aContact.m_NetTie |= footprint->IsNetTie();
        }

        if( !m_settings.Ignore( DRCE_CLEARANCE ) )
            aContact.m_Clearance = clearance;
    }

    std::vector<COPPER_COLLISION> testCopper( const LAYER_COPPER& aCopper ) const
    {
        std::unordered_map<BOARD_ITEM*, CONTACT> contacts;

        for( const SHAPE* part : aCopper.m_Parts )
        {
            BOX2I box = part->BBox();
            box.Inflate( m_maxClearance );

            const int min[2] = { box.GetLeft(), box.GetTop() };
            const int max[2] = { box.GetRight(), box.GetBottom() };

            auto visit =
                    [&]( const COPPER_PART& aOther ) -> bool
                    {
                        if( aOther.m_Item != aCopper.m_Item )
                            testParts( contacts, aCopper, part, aOther );

                        return true;
                    };

            // Zones only have to be compared with other zones: the rest looks for them
            if( !isFilledZone( aCopper.m_Item ) )
            {
                if( auto it = m_items.find( aCopper.m_Layer ); it != m_items.end() )
                    it->second.Search( min, max, visit );
            }

            if( auto it = m_zones.find( aCopper.m_Layer ); it != m_zones.end() )
                it->second.Search( min, max, visit );
        }

        std::vector<COPPER_COLLISION> collisions;

        for( auto& [other, contact] : contacts )
        {
            if( contact.m_PartsA.empty() || ( contact.m_NetTie && isJoinedByNetTie( aCopper, other, contact ) ) )
                continue;

            collisions.push_back( { aCopper.m_Item, other, LSET( { aCopper.m_Layer } ), contact.m_Overlap,
                                    commonArea( contact ) } );
        }

        return collisions;
    }

    void testParts( std::unordered_map<BOARD_ITEM*, CONTACT>& aContacts, const LAYER_COPPER& aCopper,
                    const SHAPE* aPart, const COPPER_PART& aOther ) const
    {
        auto known = aContacts.find( aOther.m_Item );

        if( known != aContacts.end() && known->second.m_Ignore )
            return;

        // First the cheap test: evaluating the rules takes much longer
        if( known == aContacts.end() )
        {
            if( !aPart->Collide( aOther.m_Shape, m_maxClearance ) )
                return;

            known = aContacts.try_emplace( aOther.m_Item ).first;
            prepare( known->second, aCopper.m_Item, aOther.m_Item, aCopper.m_Layer );

            if( known->second.m_Ignore )
                return;
        }

        CONTACT&  contact = known->second;
        const int distance = distanceToTest( contact );
        int       actual = 0;

        if( !aPart->Collide( aOther.m_Shape, distance, &actual ) )
            return;

        contact.m_PartsA.insert( aPart );
        contact.m_PartsB.insert( aOther.m_Shape );

        if( actual == 0 )
        {
            contact.m_Overlap = true;
            contact.m_OverlapA.insert( aPart );
            contact.m_OverlapB.insert( aOther.m_Shape );
        }
    }

    /// Copper may touch a net tie where it enters the pad of its own net.
    bool isJoinedByNetTie( const LAYER_COPPER& aCopper, BOARD_ITEM* aOther, const CONTACT& aContact ) const
    {
        BOARD_ITEM*                  item = aCopper.m_Item;
        const PCB_LAYER_ID           layer = aCopper.m_Layer;
        const std::shared_ptr<SHAPE> otherShape = aOther->GetEffectiveShape( layer );
        const int                    distance = distanceToTest( aContact );

        // Which point of the overlap is reported depends on the order
        for( const auto& [first, second] : { std::pair( aCopper.m_Shape.get(), otherShape.get() ),
                                             std::pair( otherShape.get(), aCopper.m_Shape.get() ) } )
        {
            int      actual = 0;
            VECTOR2I pos;

            if( first->Collide( second, distance, &actual, &pos )
                && ( m_engine->IsNetTieExclusion( netCodeOf( item ), layer, pos, aOther )
                     || m_engine->IsNetTieExclusion( netCodeOf( aOther ), layer, pos, item ) ) )
            {
                return true;
            }
        }

        return false;
    }

    int distanceToTest( const CONTACT& aContact ) const
    {
        return std::max( aContact.m_Clearance - m_settings.GetDRCEpsilon(), 0 );
    }

    SHAPE_POLY_SET commonArea( const CONTACT& aContact ) const
    {
        const int maxError = m_settings.m_MaxError;

        auto polygonOf =
                [&]( const std::unordered_set<const SHAPE*>& aParts, int aInflate )
                {
                    SHAPE_POLY_SET polygon;

                    for( const SHAPE* part : aParts )
                    {
                        // The triangles of a fill have no conversion of their own
                        if( part->Type() == SH_POLY_SET_TRIANGLE )
                        {
                            const auto* triangle = static_cast<const SHAPE_LINE_CHAIN_BASE*>( part );

                            polygon.NewOutline();

                            for( size_t i = 0; i < triangle->GetPointCount(); ++i )
                                polygon.Append( triangle->GetPoint( static_cast<int>( i ) ) );
                        }
                        else
                        {
                            part->TransformToPolygon( polygon, maxError, ERROR_OUTSIDE );
                        }
                    }

                    polygon.ClearArcs();
                    polygon.Simplify();

                    if( aInflate > 0 )
                        polygon.Inflate( aInflate, CORNER_STRATEGY::ROUND_ALL_CORNERS, maxError, true );

                    return polygon;
                };

        SHAPE_POLY_SET area;

        if( aContact.m_Overlap )
        {
            area = polygonOf( aContact.m_OverlapA, 0 );
            area.BooleanIntersection( polygonOf( aContact.m_OverlapB, 0 ) );
        }

        // Copper that merely touches has no common area
        if( area.IsEmpty() )
        {
            const int half = std::max( aContact.m_Clearance / 2, maxError );

            area = polygonOf( aContact.m_PartsA, half );
            area.BooleanIntersection( polygonOf( aContact.m_PartsB, half ) );
        }

        return area;
    }

    BOARD&                                m_board;
    BOARD_DESIGN_SETTINGS&                m_settings;
    std::shared_ptr<DRC_ENGINE>           m_engine;
    LSET                                  m_copperLayers;
    int                                   m_maxClearance;
    std::unordered_set<const BOARD_ITEM*> m_references;
    COPPER_TREES                          m_items; ///< Everything but zones
    COPPER_TREES                          m_zones;
};


std::vector<COPPER_COLLISION> COPPER_COLLISIONS::Find( BOARD& aBoard, const std::vector<BOARD_ITEM*>& aItems )
{
    COLLISION_FINDER finder( aBoard );

    if( aItems.empty() || !finder.IsReady() )
        return {};

    return finder.Find( aItems );
}


std::vector<COPPER_COLLISION> COPPER_COLLISIONS::FindAll( BOARD& aBoard, const ZONE_FILTER& aUseFill )
{
    COLLISION_FINDER finder( aBoard );

    if( !finder.IsReady() )
        return {};

    return finder.FindAll( aUseFill );
}

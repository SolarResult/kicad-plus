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

#ifndef COLLISION_HATCH_H
#define COLLISION_HATCH_H

#include <functional>
#include <memory>
#include <set>
#include <unordered_map>
#include <vector>

#include <board.h>
#include <copper_collisions.h>
#include <eda_item.h>
#include <geometry/seg.h>
#include <kiid.h>

namespace KIGFX
{
class VIEW;
}

/**
 * The hatched area of one collision.  It only holds copies, so it never refers to the board.
 */
class COLLISION_HATCH_ITEM : public EDA_ITEM
{
public:
    COLLISION_HATCH_ITEM( COPPER_COLLISION&& aCollision );

    const SHAPE_POLY_SET&   GetArea() const { return m_area; }
    const std::vector<SEG>& GetLines() const { return m_lines; }
    const LSET&             GetCopperLayers() const { return m_layers; }
    bool                    IsOverlap() const { return m_overlap; }

    /// The colliding items, and the footprints they are in.
    const std::set<KIID>& GetOwners() const { return m_owners; }

    const BOX2I ViewBBox() const override;
    std::vector<int> ViewGetLayers() const override;
    double ViewGetLOD( int aLayer, const KIGFX::VIEW* aView ) const override;
    void ViewDraw( int aLayer, KIGFX::VIEW* aView ) const override;

    wxString GetClass() const override { return wxT( "COLLISION_HATCH_ITEM" ); }

#if defined( DEBUG )
    void Show( int, std::ostream& ) const override {}
#endif

private:
    SHAPE_POLY_SET   m_area;
    std::vector<SEG> m_lines;
    LSET             m_layers;
    bool             m_overlap;
    std::set<KIID>   m_owners;
};


/**
 * Hatches the places on the canvas where copper of different nets collides.
 *
 * It follows the changes of the board: what is gone loses its hatching at once, and what is new
 * or changed is checked against its surroundings.  The entire board is only checked on request.
 */
class COLLISION_HATCH : public BOARD_LISTENER
{
public:
    /**
     * @param aView is where the hatching is shown, or null in tests.
     * @param aEnabled tells if the user wants the hatching.
     * @param aRequestUpdate has to arrange that Update() is called when the board is in a consistent
     *                       state, which it is not while the board reports its changes.
     */
    COLLISION_HATCH( KIGFX::VIEW* aView, std::function<bool()> aEnabled,
                     std::function<void()> aRequestUpdate );
    ~COLLISION_HATCH() override;

    /// Forget everything and follow another board, or none at all.
    void SetBoard( BOARD* aBoard );

    /// Check the entire board at the next Update().
    void CheckAll();

    /// These zones have been filled just now.  This checks the entire board as well.
    void ZonesFilled( const std::vector<ZONE*>& aZones );

    /// Follow a change of the preferences.
    void SettingsChanged();

    /// Do the work that was put off.
    void Update();

    const std::unordered_map<const COLLISION_HATCH_ITEM*, std::unique_ptr<COLLISION_HATCH_ITEM>>&
    Items() const
    {
        return m_items;
    }

    void OnBoardItemAdded( BOARD& aBoard, BOARD_ITEM* aItem ) override;
    void OnBoardItemsAdded( BOARD& aBoard, std::vector<BOARD_ITEM*>& aItems ) override;
    void OnBoardItemRemoved( BOARD& aBoard, BOARD_ITEM* aItem ) override;
    void OnBoardItemsRemoved( BOARD& aBoard, std::vector<BOARD_ITEM*>& aItems ) override;
    void OnBoardItemChanged( BOARD& aBoard, BOARD_ITEM* aItem ) override;
    void OnBoardItemsChanged( BOARD& aBoard, std::vector<BOARD_ITEM*>& aItems ) override;
    void OnBoardNetSettingsChanged( BOARD& aBoard ) override;
    void OnBoardCompositeUpdate( BOARD& aBoard, std::vector<BOARD_ITEM*>& aAdded,
                                 std::vector<BOARD_ITEM*>& aRemoved,
                                 std::vector<BOARD_ITEM*>& aChanged ) override;

private:
    void itemChanged( const BOARD_ITEM* aItem );
    void itemRemoved( const BOARD_ITEM* aItem );
    void requestUpdate();

    /// Take away all hatching which has to do with an item.
    void drop( const KIID& aOwner );
    void clear();
    void add( std::vector<COPPER_COLLISION>&& aCollisions );

    /// The fill of these zones has to make way for \a aItems the next time.
    void markStaleFills( const std::vector<BOARD_ITEM*>& aItems );

    BOARD*                m_board;
    KIGFX::VIEW*          m_view;
    std::function<bool()> m_enabled;
    std::function<void()> m_requestUpdate;

    std::set<KIID> m_changed;      ///< Items to be checked
    std::set<KIID> m_staleFills;   ///< Zones with something new in or near their fill
    bool           m_checkAll;
    bool           m_wasEnabled;
    bool           m_missedChanges; ///< The board changed while disabled, so no fill can be trusted

    std::unordered_map<const COLLISION_HATCH_ITEM*, std::unique_ptr<COLLISION_HATCH_ITEM>> m_items;
    std::unordered_map<KIID, std::set<const COLLISION_HATCH_ITEM*>> m_byOwner;
};

#endif // COLLISION_HATCH_H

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


#include "change_tool.h"

#include <algorithm>
#include <functional>
#include <set>

#include <board.h>
#include <board_commit.h>
#include <class_draw_panel_gal.h>
#include <collectors.h>
#include <eda_group.h>
#include <footprint.h>
#include <kiplatform/ui.h>
#include <pcb_base_edit_frame.h>
#include <preview_items/selection_area.h>
#include <properties/property_mgr.h>
#include <status_popup.h>
#include <tool/tool_manager.h>
#include <tools/pcb_actions.h>
#include <tools/pcb_selection_tool.h>
#include <view/view.h>
#include <view/view_controls.h>


static const int FEEDBACK_MS = 2500;
static const int HITTEST_THRESHOLD_PIXELS = 5;


CHANGE_TOOL::CHANGE_TOOL() :
        PCB_TOOL_BASE( "pcbnew.ChangeTool" ),
        m_boardId( niluuid ),
        m_hoverItem( nullptr ),
        m_running( false )
{
}


CHANGE_TOOL::~CHANGE_TOOL()
{
    // The frame is on its way out, so there is no focus to give back
    if( m_dialog )
        m_dialog->Destroy();
}


void CHANGE_TOOL::Reset( RESET_REASON aReason )
{
    // The board may be gone, so do not touch the item
    m_hoverItem = nullptr;

    // The dialog refers to the nets and layers of the board.  Without it the main loop ends.
    if( aReason != REDRAW && aReason != GAL_SWITCH )
        closeDialog();
}


void CHANGE_TOOL::openDialog()
{
    if( m_boardId != board()->m_Uuid )
    {
        CHANGE_FORM::ForgetBoard( m_entries );
        m_boardId = board()->m_Uuid;
    }

    m_dialog = new DIALOG_CHANGE( frame(), m_entries, m_tabKey,
                                  [this]()
                                  {
                                      // Ends the main loop, which takes the dialog along
                                      m_toolMgr->DeactivateTool();
                                  } );
    m_dialog->PlaceInitially();
    m_dialog->Show( true );
}


void CHANGE_TOOL::closeDialog()
{
    if( !m_dialog )
        return;

    // Hiding stores the position
    m_dialog->Show( false );
    m_dialog->Destroy();
    m_dialog = nullptr;
}


BOARD_ITEM* CHANGE_TOOL::pickItem( const VECTOR2D& aPosition, BOARD_ITEM** aRefused ) const
{
    if( aRefused )
        *aRefused = nullptr;

    if( !m_dialog )
        return nullptr;

    PCB_SELECTION_TOOL*      selectionTool = m_toolMgr->GetTool<PCB_SELECTION_TOOL>();
    GENERAL_COLLECTORS_GUIDE guide = frame()->GetCollectorsGuide();
    GENERAL_COLLECTOR        collector;

    collector.m_Threshold = KiROUND( getView()->ToWorld( HITTEST_THRESHOLD_PIXELS ) );
    collector.Collect( board(), GENERAL_COLLECTOR::AllBoardItems, aPosition, guide );

    for( int ii = collector.GetCount() - 1; ii >= 0; --ii )
    {
        if( !selectionTool->Selectable( collector[ii] ) )
            collector.Remove( ii );
    }

    selectionTool->FilterCollectedItems( collector, false, nullptr );

    std::vector<BOARD_ITEM*> all;

    for( int ii = 0; ii < collector.GetCount(); ++ii )
        all.push_back( collector[ii] );

    // The same choice as a click with the selection tool makes
    if( collector.GetCount() > 1 )
        selectionTool->GuessSelectionCandidates( collector, aPosition );

    if( collector.GetCount() == 0 )
        return nullptr;

    const CHANGE_FORM&       form = m_dialog->Form();
    const CHANGE_TAB*        activeTab = m_dialog->ActiveTab();
    std::vector<BOARD_ITEM*> targets;

    auto addTarget =
            [&]( BOARD_ITEM* aItem )
            {
                BOARD_ITEM* target = form.Target( aItem );

                if( target && !alg::contains( targets, target ) )
                    targets.push_back( target );
            };

    for( int ii = 0; ii < collector.GetCount(); ++ii )
        addTarget( collector[ii] );

    // Of a pad and the track that ends on it only the track is left, but the tab in front tells
    // what the user is after
    for( BOARD_ITEM* item : all )
    {
        if( item->Type() != PCB_PAD_T && item->Type() != PCB_FIELD_T && item->Type() != PCB_TEXT_T )
            continue;

        if( BOARD_ITEM* target = form.Target( item ); target && form.TabFor( target->Type() ) == activeTab )
            addTarget( item );
    }

    if( targets.empty() )
    {
        // A text on top of a track is no reason to refuse the text.  But a via does have to be
        // refused if tracks are to be changed, instead of changing the track that ends there.
        for( BOARD_ITEM* item : all )
        {
            if( item->IsOnCopperLayer() != collector[0]->IsOnCopperLayer() && item->Type() != PCB_ZONE_T
                && item->Type() != PCB_FOOTPRINT_T && item->Type() != PCB_GROUP_T && form.Fits( item ) )
            {
                targets.push_back( item );
            }
        }
    }

    if( targets.empty() )
    {
        if( aRefused )
            *aRefused = collector[0];

        return nullptr;
    }

    auto prefer =
            [&]( const std::function<bool( BOARD_ITEM* )>& aFilter )
            {
                std::stable_partition( targets.begin(), targets.end(), aFilter );
            };

    if( !frame()->GetOverrideLocks() )
        prefer( []( BOARD_ITEM* aItem ) { return !aItem->IsLocked(); } );

    prefer( [&]( BOARD_ITEM* aItem ) { return form.TabFor( aItem->Type() ) == activeTab; } );

    return targets.front();
}


std::vector<BOARD_ITEM*> CHANGE_TOOL::pickItems( const KIGFX::PREVIEW::SELECTION_AREA& aArea,
                                                 int* aSkippedPads ) const
{
    std::vector<BOARD_ITEM*> items;

    *aSkippedPads = 0;

    PCB_SELECTION_TOOL*                       selectionTool = m_toolMgr->GetTool<PCB_SELECTION_TOOL>();
    const bool                                contained = aArea.GetMode() == SELECTION_MODE::INSIDE_RECTANGLE;
    BOX2I                                     box( aArea.GetOrigin(), aArea.GetEnd() - aArea.GetOrigin() );
    std::vector<KIGFX::VIEW::LAYER_ITEM_PAIR> candidates;
    std::set<BOARD_ITEM*>                     seen;
    GENERAL_COLLECTOR                         collector;

    box.Normalize();
    getView()->Query( box, candidates );

    for( const auto& [viewItem, layer] : candidates )
    {
        if( !viewItem->IsBOARD_ITEM() )
            continue;

        BOARD_ITEM* item = static_cast<BOARD_ITEM*>( viewItem );

        if( seen.insert( item ).second && selectionTool->Selectable( item ) && m_dialog->Form().Fits( item )
            && item->HitTest( box, contained ) )
        {
            collector.Append( item );
        }
    }

    selectionTool->FilterCollectedItems( collector, true, nullptr );

    bool onlyPads = true;

    for( int ii = 0; ii < collector.GetCount(); ++ii )
        onlyPads &= collector[ii]->Type() == PCB_PAD_T;

    // A box around vias or texts must not silently modify the land patterns next to them
    for( int ii = 0; ii < collector.GetCount(); ++ii )
    {
        if( collector[ii]->Type() == PCB_PAD_T && !onlyPads )
            ( *aSkippedPads )++;
        else
            items.push_back( collector[ii] );
    }

    return items;
}


std::vector<BOARD_ITEM*> CHANGE_TOOL::selectionWith( const BOARD_ITEM* aItem ) const
{
    const PCB_SELECTION&     selection = m_toolMgr->GetTool<PCB_SELECTION_TOOL>()->GetSelection();
    std::vector<BOARD_ITEM*> items;
    bool                     hit = false;

    // A click on a part of a selected footprint or group is a click on the selection as well
    for( const EDA_ITEM* item = aItem; item && !hit; )
    {
        hit = selection.Contains( const_cast<EDA_ITEM*>( item ) );

        if( EDA_GROUP* group = item->GetParentGroup() )
            item = group->AsEdaItem();
        else
            item = item->GetParent();
    }

    if( !hit )
        return items;

    for( EDA_ITEM* item : selection )
    {
        if( item->IsBOARD_ITEM() )
            items.push_back( static_cast<BOARD_ITEM*>( item ) );
    }

    return items;
}


void CHANGE_TOOL::onClick( const VECTOR2D& aPosition )
{
    // Net classes or predefined sizes may have been changed since the dialog was opened
    m_dialog->SyncWithBoard();

    BOARD_ITEM* refused = nullptr;
    BOARD_ITEM* item = pickItem( aPosition, &refused );

    if( !item && !refused )
    {
        m_toolMgr->RunAction( ACTIONS::selectionClear );
        return;
    }

    std::vector<BOARD_ITEM*> items = selectionWith( item ? item : refused );

    if( items.empty() )
    {
        m_toolMgr->RunAction( ACTIONS::selectionClear );

        if( !item )
        {
            showFeedback( m_dialog->Form().Refusal( refused ) );
            return;
        }

        items.push_back( item );
    }
    else
    {
        items = m_dialog->Form().Expand( items );
    }

    apply( items );
}


void CHANGE_TOOL::apply( const std::vector<BOARD_ITEM*>& aItems, int aSkippedPads )
{
    BOARD_COMMIT  commit( this );
    CHANGE_RESULT result;

    try
    {
        PROPERTY_COMMIT_HANDLER handler( &commit );
        result = m_dialog->Form().Apply( commit, aItems, frame()->GetOverrideLocks() );
    }
    catch( const std::exception& e )
    {
        commit.Revert();
        showFeedback( wxString::FromUTF8( e.what() ) );
        return;
    }

    if( !commit.Empty() )
        commit.Push( _( "Change" ) );
    else if( result.m_ProjectChanged )
        frame()->OnModify();    // Net classes are not part of the board

    wxArrayString parts;

    if( result.m_Changed > 0 )
        parts.Add( wxString::Format( _( "%d changed" ), result.m_Changed ) );
    else if( result.m_Unchanged > 0 )
        parts.Add( _( "Already has this value" ) );

    if( result.m_Locked > 0 )
        parts.Add( aItems.size() > 1 ? wxString::Format( _( "%d locked" ), result.m_Locked )
                                     : wxString( _( "This object is locked" ) ) );

    if( result.m_Invalid > 0 && aItems.size() > 1 )
        parts.Add( wxString::Format( _( "%d refused" ), result.m_Invalid ) );

    if( aSkippedPads > 0 )
        parts.Add( wxString::Format( _( "%d pads skipped (click them)" ), aSkippedPads ) );

    if( !result.m_Skipped.empty() )
    {
        wxString names;

        for( const wxString& name : result.m_Skipped )
            names += ( names.IsEmpty() ? wxString() : wxString( wxT( ", " ) ) ) + name;

        parts.Add( wxString::Format( _( "not possible here: %s" ), names ) );
    }

    if( !result.m_Message.IsEmpty() )
        parts.Add( result.m_Message );

    if( parts.IsEmpty() )
        parts.Add( _( "Nothing here has what is ticked" ) );

    wxString text;

    for( const wxString& part : parts )
        text += ( text.IsEmpty() ? wxString() : wxString( wxT( "; " ) ) ) + part;

    // What went well can be seen on the board
    if( result.m_Changed == 1 && parts.size() == 1 )
        m_dialog->ShowResult( text );
    else
        showFeedback( text );
}


void CHANGE_TOOL::setHover( BOARD_ITEM* aItem )
{
    if( m_hoverItem == aItem )
        return;

    PCB_SELECTION_TOOL* selectionTool = m_toolMgr->GetTool<PCB_SELECTION_TOOL>();

    if( m_hoverItem && m_hoverItem->IsBrightened() )
        selectionTool->UnbrightenItem( m_hoverItem );

    m_hoverItem = aItem;

    // Selected items are highlighted already
    if( m_hoverItem && !m_hoverItem->IsSelected() )
        selectionTool->BrightenItem( m_hoverItem );
}


void CHANGE_TOOL::showFeedback( const wxString& aText )
{
    if( m_dialog )
        m_dialog->ShowResult( aText );

    if( !m_popup )
        return;

    m_popup->SetText( aText );
    m_popup->Move( KIPLATFORM::UI::GetMousePosition() + wxPoint( 20, 20 ) );
    m_popup->PopupFor( FEEDBACK_MS );
}


int CHANGE_TOOL::Run( const TOOL_EVENT& aEvent )
{
    if( m_running || !board() )
        return 0;

    REENTRANCY_GUARD guard( &m_running );

    frame()->PushTool( aEvent );
    Activate();

    controls()->ShowCursor( true );

    m_popup = std::make_unique<STATUS_TEXT_POPUP>( frame() );
    canvas()->SetStatusPopup( m_popup->GetPanel() );

    KIGFX::PREVIEW::SELECTION_AREA area;
    bool                           dragging = false;

    view()->Add( &area );
    view()->SetVisible( &area, false );

    auto endDrag =
            [&]()
            {
                dragging = false;
                controls()->SetAutoPan( false );
                view()->SetVisible( &area, false );
                view()->Update( &area );
            };

    openDialog();

    while( TOOL_EVENT* evt = Wait() )
    {
        canvas()->SetCurrentCursor( dragging ? KICURSOR::SELECT_WINDOW : KICURSOR::BULLSEYE );

        // Anything else may delete the item, undo for example
        if( !evt->IsMotion() )
            setHover( nullptr );

        if( !m_dialog )
        {
            // The board has been replaced
            frame()->PopTool( aEvent );
            evt->SetPassEvent();
            break;
        }

        if( evt->IsCancelInteractive() )
        {
            if( dragging )
            {
                endDrag();
                continue;
            }

            frame()->PopTool( aEvent );
            break;
        }
        else if( evt->IsAction( &PCB_ACTIONS::changeTool ) )
        {
            // The button of the tool switches it off again.  Activations are passed on, so this
            // one has to be stopped or it would start the tool once more.
            evt->SetPassEvent( false );
            frame()->PopTool( aEvent );
            break;
        }
        else if( evt->IsActivate() )
        {
            frame()->PopTool( aEvent );
            break;
        }
        else if( evt->IsClick( BUT_RIGHT ) )
        {
            // The dialog may be behind another window
            m_dialog->Raise();
        }
        else if( evt->IsDrag( BUT_LEFT ) )
        {
            bool greedy = evt->Position().x < evt->DragOrigin().x;

            if( view()->IsMirroredX() )
                greedy = !greedy;

            dragging = true;
            area.SetOrigin( evt->DragOrigin() );
            area.SetEnd( evt->Position() );
            area.SetMode( greedy ? SELECTION_MODE::TOUCHING_RECTANGLE : SELECTION_MODE::INSIDE_RECTANGLE );
            view()->SetVisible( &area, true );
            view()->Update( &area );
            controls()->SetAutoPan( true );
        }
        else if( dragging && evt->IsMouseUp( BUT_LEFT ) )
        {
            endDrag();
            m_toolMgr->RunAction( ACTIONS::selectionClear );
            m_dialog->SyncWithBoard();

            int                      skippedPads = 0;
            std::vector<BOARD_ITEM*> items = pickItems( area, &skippedPads );

            apply( items, skippedPads );
        }
        else if( evt->IsClick( BUT_LEFT ) || evt->IsDblClick( BUT_LEFT ) )
        {
            onClick( evt->Position() );
        }
        else if( evt->IsMotion() )
        {
            setHover( pickItem( evt->Position() ) );
        }
        else
        {
            evt->SetPassEvent();
        }
    }

    setHover( nullptr );
    endDrag();
    view()->Remove( &area );
    closeDialog();

    canvas()->SetStatusPopup( nullptr );
    m_popup.reset();

    controls()->ForceCursorPosition( false );
    canvas()->SetCurrentCursor( KICURSOR::ARROW );

    return 0;
}


void CHANGE_TOOL::setTransitions()
{
    Go( &CHANGE_TOOL::Run, PCB_ACTIONS::changeTool.MakeEvent() );
}

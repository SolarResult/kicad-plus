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


#ifndef CHANGE_TOOL_H
#define CHANGE_TOOL_H

#include <memory>
#include <vector>

#include <wx/weakref.h>

#include <dialogs/dialog_change.h>
#include <kiid.h>
#include <tools/change_form.h>
#include <tools/pcb_tool_base.h>

class STATUS_TEXT_POPUP;

namespace KIGFX
{
namespace PREVIEW
{
    class SELECTION_AREA;
}
}


/**
 * Eagle-style "Change" tool: tick parameters and choose their values in a dialog that stays open,
 * then click items to apply them.
 */
class CHANGE_TOOL : public PCB_TOOL_BASE
{
public:
    CHANGE_TOOL();
    ~CHANGE_TOOL() override;

    void Reset( RESET_REASON aReason ) override;

    /// Tool main loop.
    int Run( const TOOL_EVENT& aEvent );

private:
    void setTransitions() override;

    void openDialog();
    void closeDialog();

    /**
     * Find what a click would change.
     * @param aRefused gets the item under the cursor if nothing of what is ticked fits it.
     */
    BOARD_ITEM* pickItem( const VECTOR2D& aPosition, BOARD_ITEM** aRefused = nullptr ) const;

    std::vector<BOARD_ITEM*> pickItems( const KIGFX::PREVIEW::SELECTION_AREA& aArea,
                                        int* aSkippedPads ) const;

    /// The whole selection if \a aItem is a part of it, otherwise nothing.
    std::vector<BOARD_ITEM*> selectionWith( const BOARD_ITEM* aItem ) const;

    void onClick( const VECTOR2D& aPosition );

    /// Apply what is ticked as a single undo step, and tell what happened.
    void apply( const std::vector<BOARD_ITEM*>& aItems, int aSkippedPads = 0 );

    void setHover( BOARD_ITEM* aItem );
    void showFeedback( const wxString& aText );

private:
    wxWeakRef<DIALOG_CHANGE>           m_dialog;    ///< Only while the tool is active
    std::unique_ptr<STATUS_TEXT_POPUP> m_popup;

    /// Remembered between activations.
    CHANGE_ENTRIES                     m_entries;
    wxString                           m_tabKey;
    KIID                               m_boardId;

    BOARD_ITEM*                        m_hoverItem;
    bool                               m_running;
};

#endif // CHANGE_TOOL_H

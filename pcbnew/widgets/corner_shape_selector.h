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

#ifndef CORNER_SHAPE_SELECTOR_H
#define CORNER_SHAPE_SELECTOR_H

#include <vector>
#include <wx/control.h>
#include <wx/weakref.h>

#include <tool/action_toolbar.h>

class TOOL_ACTION;
class TOOL_MANAGER;

/**
 * Toolbar button that shows the current one of a set of actions, and drops down a list of pictures
 * of all of them when it is clicked.
 */
class CORNER_SHAPE_SELECTOR : public wxControl
{
public:
    /**
     * @param aActions must outlive the control.
     */
    CORNER_SHAPE_SELECTOR( wxWindow* aParent, wxWindowID aId, TOOL_MANAGER* aToolManager,
                           const std::vector<const TOOL_ACTION*>& aActions );

    ~CORNER_SHAPE_SELECTOR() override;

    void SetSelection( int aIndex );
    int  GetSelection() const { return m_selection; }

protected:
    wxSize DoGetBestClientSize() const override;

private:
    void onPaint( wxPaintEvent& aEvent );
    void onLeftDown( wxMouseEvent& aEvent );
    void onHover( wxMouseEvent& aEvent );
    void onPaletteButton( wxCommandEvent& aEvent );

    TOOL_MANAGER*                          m_toolManager;
    const std::vector<const TOOL_ACTION*>& m_actions;
    wxWeakRef<ACTION_TOOLBAR_PALETTE>      m_palette; ///< Remains, hidden, if nothing was chosen
    int                                    m_selection;
    int                                    m_iconSize;
    bool                                   m_hover;
};

#endif // CORNER_SHAPE_SELECTOR_H

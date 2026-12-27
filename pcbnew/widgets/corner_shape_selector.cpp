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

#include <widgets/corner_shape_selector.h>

#include <algorithm>

#include <wx/dcclient.h>
#include <wx/settings.h>

#include <bitmaps.h>
#include <kiplatform/ui.h>
#include <pgm_base.h>
#include <settings/common_settings.h>
#include <tool/action_toolbar.h>
#include <tool/tool_action.h>
#include <tool/tool_event.h>
#include <tool/tool_manager.h>
#include <tool/tools_holder.h>
#include <widgets/bitmap_button.h>


static constexpr int PADDING = 4;     // around the picture
static constexpr int ARROW_WIDTH = 7;


CORNER_SHAPE_SELECTOR::CORNER_SHAPE_SELECTOR( wxWindow* aParent, wxWindowID aId, TOOL_MANAGER* aToolManager,
                                              const std::vector<const TOOL_ACTION*>& aActions ) :
        wxControl( aParent, aId, wxDefaultPosition, wxDefaultSize, wxBORDER_NONE ),
        m_toolManager( aToolManager ),
        m_actions( aActions ),
        m_palette( nullptr ),
        m_selection( -1 ),
        m_iconSize( Pgm().GetCommonSettings()->m_Appearance.toolbar_icon_size ),
        m_hover( false )
{
    Bind( wxEVT_PAINT, &CORNER_SHAPE_SELECTOR::onPaint, this );
    Bind( wxEVT_LEFT_DOWN, &CORNER_SHAPE_SELECTOR::onLeftDown, this );
    Bind( wxEVT_LEFT_DCLICK, &CORNER_SHAPE_SELECTOR::onLeftDown, this );
    Bind( wxEVT_ENTER_WINDOW, &CORNER_SHAPE_SELECTOR::onHover, this );
    Bind( wxEVT_LEAVE_WINDOW, &CORNER_SHAPE_SELECTOR::onHover, this );

    SetSelection( 0 );
    SetInitialSize( GetBestSize() );
}


CORNER_SHAPE_SELECTOR::~CORNER_SHAPE_SELECTOR()
{
    if( m_palette )
        m_palette->Destroy();
}


void CORNER_SHAPE_SELECTOR::SetSelection( int aIndex )
{
    if( aIndex == m_selection || aIndex < 0 || aIndex >= (int) m_actions.size() )
        return;

    m_selection = aIndex;
    SetToolTip( m_actions[m_selection]->GetButtonTooltip() );
    Refresh();
}


wxSize CORNER_SHAPE_SELECTOR::DoGetBestClientSize() const
{
    return FromDIP( wxSize( m_iconSize + 2 * PADDING + ARROW_WIDTH + PADDING, m_iconSize + 2 * PADDING ) );
}


void CORNER_SHAPE_SELECTOR::onPaint( wxPaintEvent& aEvent )
{
    wxPaintDC dc( this );
    wxRect    rect( wxPoint( 0, 0 ), GetClientSize() );

    // As BITMAP_BUTTON and the buttons of the toolbar
    if( m_hover )
    {
        wxColour highlight = wxSystemSettings::GetColour( wxSYS_COLOUR_HIGHLIGHT );

        dc.SetPen( wxPen( highlight ) );
        dc.SetBrush( wxBrush( highlight.ChangeLightness( KIPLATFORM::UI::IsDarkTheme() ? 40 : 170 ) ) );
        dc.DrawRectangle( rect );
    }

    wxBitmapBundle bundle = KiBitmapBundleDef( m_actions[m_selection]->GetIcon(), m_iconSize );
    wxBitmap       bitmap = bundle.GetBitmap( ToPhys( FromDIP( wxSize( m_iconSize, m_iconSize ) ) ) );
    wxSize         size = bitmap.GetLogicalSize();

    dc.DrawBitmap( bitmap, FromDIP( PADDING ), ( rect.height - size.y ) / 2, true );

    wxColour text = wxSystemSettings::GetColour( wxSYS_COLOUR_BTNTEXT );
    int      width = FromDIP( ARROW_WIDTH );
    int      left = rect.width - FromDIP( PADDING ) - width;
    int      top = ( rect.height - width / 2 ) / 2;
    wxPoint  arrow[] = { { left, top }, { left + width - 1, top }, { left + width / 2, top + width / 2 } };

    dc.SetPen( wxPen( text ) );
    dc.SetBrush( wxBrush( text ) );
    dc.DrawPolygon( 3, arrow );
}


void CORNER_SHAPE_SELECTOR::onHover( wxMouseEvent& aEvent )
{
    m_hover = aEvent.Entering();
    Refresh();
    aEvent.Skip();
}


void CORNER_SHAPE_SELECTOR::onLeftDown( wxMouseEvent& aEvent )
{
    // The list closes by itself when the user clicks elsewhere, but it still exists then
    if( m_palette )
        m_palette->Destroy();

    wxRect buttonSize( wxPoint( 0, 0 ), FromDIP( wxSize( m_iconSize + 2 * PADDING, m_iconSize + 2 * PADDING ) ) );

    m_palette = new ACTION_TOOLBAR_PALETTE( wxGetTopLevelParent( this ), true );
    m_palette->SetButtonSize( buttonSize );
    m_palette->Bind( wxEVT_BUTTON, &CORNER_SHAPE_SELECTOR::onPaletteButton, this );

    for( const TOOL_ACTION* action : m_actions )
        m_palette->AddAction( *action );

    if( BITMAP_BUTTON* current = dynamic_cast<BITMAP_BUTTON*>(
                wxWindow::FindWindowById( m_actions[m_selection]->GetUIId(), m_palette ) ) )
    {
        current->SetIsRadioButton();
        current->Check();
    }

    m_palette->GetFittedSize();
    m_palette->SetPosition( ClientToScreen( wxPoint( 0, GetSize().y ) ) );
    m_palette->Popup();
}


void CORNER_SHAPE_SELECTOR::onPaletteButton( wxCommandEvent& aEvent )
{
    if( !m_palette )
        return;

    auto it = std::find_if( m_actions.begin(), m_actions.end(),
                            [&]( const TOOL_ACTION* aAction )
                            {
                                return aAction->GetUIId() == aEvent.GetId();
                            } );

    // First close the list, so that the focus is back before the action runs
    m_palette->Hide();
    m_palette->Destroy();
    m_palette = nullptr;

    if( it == m_actions.end() )
        return;

    SetSelection( static_cast<int>( it - m_actions.begin() ) );

    TOOL_EVENT evt = ( *it )->MakeEvent();
    evt.SetHasPosition( false );
    m_toolManager->ProcessEvent( evt );
    m_toolManager->GetToolHolder()->RefreshCanvas();

    if( wxWindow* canvas = m_toolManager->GetToolHolder()->GetToolCanvas() )
        canvas->SetFocus();
}

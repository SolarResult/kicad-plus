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

#include <dialogs/panel_plus_options.h>

#include <wx/button.h>
#include <wx/checkbox.h>
#include <wx/choice.h>
#include <wx/sizer.h>
#include <wx/spinctrl.h>
#include <wx/statline.h>
#include <wx/stattext.h>

#include <pcbnew_settings.h>
#include <pgm_base.h>
#include <settings/settings_manager.h>
#include <widgets/new_setting_dot.h>


static wxArrayString choices( std::initializer_list<wxString> aList )
{
    wxArrayString result;

    for( const wxString& item : aList )
        result.Add( item );

    return result;
}


PANEL_PLUS_OPTIONS::PANEL_PLUS_OPTIONS( wxWindow* aParent ) :
        RESETTABLE_PANEL( aParent ),
        m_mainSizer( new wxBoxSizer( wxVERTICAL ) ),
        m_grid( nullptr )
{
    const wxArrayString shapes = choices( { _( "As in display options" ), _( "Hidden" ), _( "Small crosshair" ),
                                            _( "Full window crosshair" ), _( "45 degree crosshair" ) } );

    addGroup( _( "Crosshair" ) );
    addChoice( wxS( "plus.crosshair.motion" ), _( "Movement:" ),
               choices( { _( "Follows the mouse smoothly" ), _( "Jumps along the grid" ) } ),
               &PLUS_SETTINGS::m_CursorMotion );
    addChoice( wxS( "plus.crosshair.snap_modifier" ), _( "Temporarily on the grid with:" ),
               choices( { _( "No key" ), _( "Shift" ) } ), &PLUS_SETTINGS::m_CursorSnapModifier );
    addBool( wxS( "plus.crosshair.system_cursor" ), _( "Use the system mouse cursor as small crosshair (no lag)" ),
             &PLUS_SETTINGS::m_SystemCursor );
    addBool( wxS( "plus.crosshair.landing_dot" ), _( "Show a dot where a click will land" ),
             &PLUS_SETTINGS::m_LandingDot );
    addChoice( wxS( "plus.crosshair.shape_ripup" ), _( "Shape in Ripup:" ), shapes, &PLUS_SETTINGS::m_CursorRipup );
    addChoice( wxS( "plus.crosshair.shape_change" ), _( "Shape in Change:" ), shapes,
               &PLUS_SETTINGS::m_CursorChange );
    addChoice( wxS( "plus.crosshair.shape_show" ), _( "Shape in Show:" ), shapes, &PLUS_SETTINGS::m_CursorShow );
    addChoice( wxS( "plus.crosshair.shape_route" ), _( "Shape while routing:" ), shapes,
               &PLUS_SETTINGS::m_CursorRoute );
    addChoice( wxS( "plus.crosshair.shape_default" ), _( "Shape in other tools:" ), shapes,
               &PLUS_SETTINGS::m_CursorDefault );

    addGroup( _( "Routing" ) );
    addChoice( wxS( "plus.routing.right_click" ), _( "Right click while routing:" ),
               choices( { _( "Swaps the order of the corner" ), _( "Swaps the order, then the next corner type" ) } ),
               &PLUS_SETTINGS::m_RightClick );
    addChoice( wxS( "plus.routing.stub_mode" ), _( "Leftover stub after routing:" ),
               choices( { _( "Leave it alone" ), _( "Enter marks it, Delete removes it" ),
                          _( "Mark it automatically, Delete removes it" ) } ),
               &PLUS_SETTINGS::m_StubMode );
    addInt( wxS( "plus.routing.stub_distance_mm" ), _( "Look for stubs within:" ), _( "mm" ), 1, 200,
            &PLUS_SETTINGS::m_StubDistanceMM );

    addGroup( _( "Ripup and Show" ) );
    addInt( wxS( "plus.tools.ripup_hit_percent" ), _( "Clickable width of tracks in Ripup:" ), _( "%" ), 100, 500,
            &PLUS_SETTINGS::m_RipupHitPercent );
    addInt( wxS( "plus.tools.show_hit_percent" ), _( "Clickable width of tracks in Show:" ), _( "%" ), 100, 500,
            &PLUS_SETTINGS::m_ShowHitPercent );
    addBool( wxS( "plus.tools.show_hover" ), _( "Show: slightly highlight what is under the mouse" ),
             &PLUS_SETTINGS::m_ShowHover );

    addGroup( _( "Design rules" ) );
    addBool( wxS( "plus.drc.hatch_collisions" ), _( "Hatch the overlap of colliding copper" ),
             &PLUS_SETTINGS::m_HatchCollisions );

    wxButton* seen = new wxButton( this, wxID_ANY, _( "Clear All Dots" ) );
    seen->SetToolTip( _( "Stop marking the new settings on this page" ) );
    seen->Bind( wxEVT_BUTTON,
                [this]( wxCommandEvent& )
                {
                    NEW_SETTINGS::MarkAllChanged( wxS( "plus." ) );

                    for( const ROW& row : m_rows )
                        row.dot->Reload();
                } );
    m_mainSizer->Add( seen, 0, wxALL, FromDIP( 10 ) );

    SetSizer( m_mainSizer );
    Layout();
}


void PANEL_PLUS_OPTIONS::addGroup( const wxString& aTitle )
{
    m_mainSizer->Add( new wxStaticText( this, wxID_ANY, aTitle ), 0, wxLEFT | wxTOP, FromDIP( 10 ) );
    m_mainSizer->Add( new wxStaticLine( this ), 0, wxEXPAND | wxTOP | wxBOTTOM, FromDIP( 3 ) );

    m_grid = new wxFlexGridSizer( 0, 3, FromDIP( 5 ), FromDIP( 6 ) );
    m_mainSizer->Add( m_grid, 0, wxLEFT | wxRIGHT, FromDIP( 10 ) );
}


void PANEL_PLUS_OPTIONS::addBool( const wxString& aId, const wxString& aLabel, bool PLUS_SETTINGS::*aMember )
{
    // A row of its own: in the grid the label would make the column of the other labels wide
    wxBoxSizer*      row = new wxBoxSizer( wxHORIZONTAL );
    NEW_SETTING_DOT* dot = new NEW_SETTING_DOT( this, aId );
    wxCheckBox*      box = new wxCheckBox( this, wxID_ANY, aLabel );

    row->Add( dot, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, FromDIP( 6 ) );
    row->Add( box, 0, wxALIGN_CENTER_VERTICAL );
    m_mainSizer->Add( row, 0, wxLEFT | wxRIGHT | wxTOP, FromDIP( 10 ) );

    // What follows goes below this row
    m_grid = new wxFlexGridSizer( 0, 3, FromDIP( 5 ), FromDIP( 6 ) );
    m_mainSizer->Add( m_grid, 0, wxLEFT | wxRIGHT | wxTOP, FromDIP( 10 ) );

    m_rows.push_back( { dot,
                        [=]( const PLUS_SETTINGS& aCfg )
                        {
                            box->SetValue( aCfg.*aMember );
                        },
                        [=]( PLUS_SETTINGS& aCfg )
                        {
                            const bool old = aCfg.*aMember;
                            aCfg.*aMember = box->GetValue();
                            return aCfg.*aMember != old;
                        } } );
}


void PANEL_PLUS_OPTIONS::addInt( const wxString& aId, const wxString& aLabel, const wxString& aUnit, int aMin,
                                 int aMax, int PLUS_SETTINGS::*aMember )
{
    NEW_SETTING_DOT* dot = new NEW_SETTING_DOT( this, aId );
    wxBoxSizer*      value = new wxBoxSizer( wxHORIZONTAL );
    wxSpinCtrl*      spin = new wxSpinCtrl( this, wxID_ANY, wxEmptyString, wxDefaultPosition, wxDefaultSize,
                                            wxSP_ARROW_KEYS, aMin, aMax );

    value->Add( spin, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, FromDIP( 5 ) );
    value->Add( new wxStaticText( this, wxID_ANY, aUnit ), 0, wxALIGN_CENTER_VERTICAL );

    m_grid->Add( dot, 0, wxALIGN_CENTER_VERTICAL );
    m_grid->Add( new wxStaticText( this, wxID_ANY, aLabel ), 0, wxALIGN_CENTER_VERTICAL );
    m_grid->Add( value, 0, wxALIGN_CENTER_VERTICAL );

    m_rows.push_back( { dot,
                        [=]( const PLUS_SETTINGS& aCfg )
                        {
                            spin->SetValue( aCfg.*aMember );
                        },
                        [=]( PLUS_SETTINGS& aCfg )
                        {
                            const int old = aCfg.*aMember;
                            aCfg.*aMember = spin->GetValue();
                            return aCfg.*aMember != old;
                        } } );
}


template <typename T>
void PANEL_PLUS_OPTIONS::addChoice( const wxString& aId, const wxString& aLabel, const wxArrayString& aChoices,
                                    T PLUS_SETTINGS::*aMember )
{
    NEW_SETTING_DOT* dot = new NEW_SETTING_DOT( this, aId );
    wxChoice*        choice = new wxChoice( this, wxID_ANY, wxDefaultPosition, wxDefaultSize, aChoices );

    m_grid->Add( dot, 0, wxALIGN_CENTER_VERTICAL );
    m_grid->Add( new wxStaticText( this, wxID_ANY, aLabel ), 0, wxALIGN_CENTER_VERTICAL );
    m_grid->Add( choice, 0, wxALIGN_CENTER_VERTICAL | wxEXPAND );

    m_rows.push_back( { dot,
                        [=]( const PLUS_SETTINGS& aCfg )
                        {
                            choice->SetSelection( static_cast<int>( aCfg.*aMember ) );
                        },
                        [=]( PLUS_SETTINGS& aCfg )
                        {
                            const T old = aCfg.*aMember;
                            aCfg.*aMember = static_cast<T>( choice->GetSelection() );
                            return aCfg.*aMember != old;
                        } } );
}


void PANEL_PLUS_OPTIONS::load( const PLUS_SETTINGS& aSettings )
{
    for( const ROW& row : m_rows )
        row.load( aSettings );
}


bool PANEL_PLUS_OPTIONS::TransferDataToWindow()
{
    if( PCBNEW_SETTINGS* cfg = GetAppSettings<PCBNEW_SETTINGS>( "pcbnew" ) )
        load( cfg->m_Plus );

    return true;
}


bool PANEL_PLUS_OPTIONS::TransferDataFromWindow()
{
    if( PCBNEW_SETTINGS* cfg = GetAppSettings<PCBNEW_SETTINGS>( "pcbnew" ) )
    {
        for( const ROW& row : m_rows )
        {
            if( row.store( cfg->m_Plus ) )
                NEW_SETTINGS::MarkChanged( row.dot->GetSettingId() );
        }
    }

    return true;
}


void PANEL_PLUS_OPTIONS::ResetPanel()
{
    load( PLUS_SETTINGS() );
}

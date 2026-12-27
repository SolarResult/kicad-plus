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

#include <widgets/new_setting_dot.h>

#include <algorithm>
#include <map>
#include <memory>

#include <wx/dcclient.h>
#include <wx/graphics.h>
#include <wx/settings.h>

#include <pgm_base.h>
#include <settings/common_settings.h>


/// Every setting that has a dot, with the release that introduced it.
static const std::map<wxString, int> s_introduced = {
    { wxS( "plus.crosshair.motion" ), 1 },
    { wxS( "plus.crosshair.system_cursor" ), 1 },
    { wxS( "plus.crosshair.snap_modifier" ), 1 },
    { wxS( "plus.crosshair.landing_dot" ), 1 },
    { wxS( "plus.crosshair.shape_default" ), 1 },
    { wxS( "plus.crosshair.shape_route" ), 1 },
    { wxS( "plus.crosshair.shape_ripup" ), 1 },
    { wxS( "plus.crosshair.shape_change" ), 1 },
    { wxS( "plus.crosshair.shape_show" ), 1 },
    { wxS( "plus.routing.right_click" ), 1 },
    { wxS( "plus.routing.stub_mode" ), 1 },
    { wxS( "plus.routing.stub_distance_mm" ), 1 },
    { wxS( "plus.tools.ripup_hit_percent" ), 1 },
    { wxS( "plus.tools.show_hit_percent" ), 1 },
    { wxS( "plus.tools.show_hover" ), 1 },
    { wxS( "plus.drc.hatch_collisions" ), 1 },
    { wxS( "common.antialiasing_ultra" ), 1 },
};


bool NEW_SETTINGS::IsNew( const wxString& aId, int aRelease, const std::vector<wxString>& aChanged )
{
    auto it = s_introduced.find( aId );

    return it != s_introduced.end() && it->second == aRelease
           && std::find( aChanged.begin(), aChanged.end(), aId ) == aChanged.end();
}


static COMMON_SETTINGS* commonSettings()
{
    PGM_BASE* pgm = PgmOrNull();
    return pgm ? pgm->GetCommonSettings() : nullptr;
}


bool NEW_SETTINGS::IsNew( const wxString& aId )
{
    COMMON_SETTINGS* cfg = commonSettings();
    return cfg && IsNew( aId, CURRENT_RELEASE, cfg->m_ChangedNewSettings );
}


bool NEW_SETTINGS::AnyNew( const wxString& aPrefix )
{
    return std::any_of( s_introduced.begin(), s_introduced.end(),
                        [&]( const std::pair<const wxString, int>& aEntry )
                        {
                            return aEntry.first.StartsWith( aPrefix ) && IsNew( aEntry.first );
                        } );
}


void NEW_SETTINGS::MarkChanged( const wxString& aId )
{
    if( IsNew( aId ) )
        commonSettings()->m_ChangedNewSettings.push_back( aId );
}


void NEW_SETTINGS::MarkAllChanged( const wxString& aPrefix )
{
    for( const auto& [id, release] : s_introduced )
    {
        if( id.StartsWith( aPrefix ) )
            MarkChanged( id );
    }
}


wxString NEW_SETTINGS::PageTitle( const wxString& aTitle, const wxString& aPrefix )
{
    return AnyNew( aPrefix ) ? aTitle + wxString::FromUTF8( " \xE2\x97\x8F" ) : aTitle;
}


NEW_SETTING_DOT::NEW_SETTING_DOT( wxWindow* aParent, const wxString& aId ) :
        wxPanel( aParent ),
        m_id( aId ),
        m_new( false )
{
    SetMinSize( FromDIP( wxSize( 10, 10 ) ) );
    Bind( wxEVT_PAINT, &NEW_SETTING_DOT::onPaint, this );
    Reload();
}


void NEW_SETTING_DOT::Reload()
{
    m_new = NEW_SETTINGS::IsNew( m_id );
    SetToolTip( m_new ? _( "New in this version. The dot disappears once you change this setting." )
                      : wxString() );
    Refresh();
}


void NEW_SETTING_DOT::onPaint( wxPaintEvent& aEvent )
{
    wxPaintDC dc( this );

    if( !m_new )
        return;

    std::unique_ptr<wxGraphicsContext> gc( wxGraphicsContext::Create( dc ) );

    if( !gc )
        return;

    const wxSize size = GetClientSize();
    const double d = FromDIP( 8 );

    gc->SetPen( *wxTRANSPARENT_PEN );
    gc->SetBrush( wxBrush( wxSystemSettings::GetColour( wxSYS_COLOUR_HIGHLIGHT ) ) );
    gc->DrawEllipse( ( size.x - d ) / 2.0, ( size.y - d ) / 2.0, d, d );
}

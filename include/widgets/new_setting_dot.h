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

#ifndef NEW_SETTING_DOT_H
#define NEW_SETTING_DOT_H

#include <vector>
#include <wx/panel.h>
#include <kicommon.h>

/**
 * Settings which were added by KiCad Plus, with the release that introduced them.
 *
 * A setting is "new" while it was introduced by the current release and the user hasn't changed
 * it.  For a next release: raise CURRENT_RELEASE and add the new settings to the table in
 * new_setting_dot.cpp; the dots of older settings then disappear by themselves.
 */
namespace NEW_SETTINGS
{
constexpr int CURRENT_RELEASE = 1;

/// The pure rule, for the tests.
KICOMMON_API bool IsNew( const wxString& aId, int aRelease, const std::vector<wxString>& aChanged );

KICOMMON_API bool IsNew( const wxString& aId );

/// @return true if any setting whose id starts with \a aPrefix is new.
KICOMMON_API bool AnyNew( const wxString& aPrefix );

/// The user changed this setting (or has seen it): it is no longer new.
KICOMMON_API void MarkChanged( const wxString& aId );

KICOMMON_API void MarkAllChanged( const wxString& aPrefix );

/// \a aTitle, followed by a dot if there are new settings under \a aPrefix.
KICOMMON_API wxString PageTitle( const wxString& aTitle, const wxString& aPrefix );
} // namespace NEW_SETTINGS


/**
 * A small coloured dot to put in front of a setting; empty (but as wide) if it isn't new.
 */
class KICOMMON_API NEW_SETTING_DOT : public wxPanel
{
public:
    NEW_SETTING_DOT( wxWindow* aParent, const wxString& aId );

    /// Look again whether the setting is new.
    void Reload();

    const wxString& GetSettingId() const { return m_id; }

private:
    void onPaint( wxPaintEvent& aEvent );

    wxString m_id;
    bool     m_new;
};

#endif // NEW_SETTING_DOT_H

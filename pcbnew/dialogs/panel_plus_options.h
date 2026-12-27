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

#ifndef PANEL_PLUS_OPTIONS_H
#define PANEL_PLUS_OPTIONS_H

#include <functional>
#include <vector>

#include <widgets/resettable_panel.h>

class NEW_SETTING_DOT;
class wxFlexGridSizer;
class wxBoxSizer;
struct PLUS_SETTINGS;

/**
 * Preferences page with the settings of the KiCad Plus tools.  To add a setting: a member in
 * PLUS_SETTINGS, a parameter in PCBNEW_SETTINGS, an entry in the table of new_setting_dot.cpp and
 * one line in the constructor of this panel.
 */
class PANEL_PLUS_OPTIONS : public RESETTABLE_PANEL
{
public:
    PANEL_PLUS_OPTIONS( wxWindow* aParent );

    bool TransferDataToWindow() override;
    bool TransferDataFromWindow() override;
    void ResetPanel() override;

private:
    struct ROW
    {
        NEW_SETTING_DOT*                             dot;
        std::function<void( const PLUS_SETTINGS& )>  load;
        std::function<bool( PLUS_SETTINGS& )>        store; ///< @return true if the value changed
    };

    void addGroup( const wxString& aTitle );
    void addBool( const wxString& aId, const wxString& aLabel, bool PLUS_SETTINGS::*aMember );
    void addInt( const wxString& aId, const wxString& aLabel, const wxString& aUnit, int aMin, int aMax,
                 int PLUS_SETTINGS::*aMember );

    template <typename T>
    void addChoice( const wxString& aId, const wxString& aLabel, const wxArrayString& aChoices,
                    T PLUS_SETTINGS::*aMember );

    void load( const PLUS_SETTINGS& aSettings );

    wxBoxSizer*      m_mainSizer;
    wxFlexGridSizer* m_grid;
    std::vector<ROW> m_rows;
};

#endif // PANEL_PLUS_OPTIONS_H

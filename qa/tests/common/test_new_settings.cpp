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

#include <qa_utils/wx_utils/unit_test_utils.h>
#include <widgets/new_setting_dot.h>

BOOST_AUTO_TEST_SUITE( NewSettings )

BOOST_AUTO_TEST_CASE( DotUntilChanged )
{
    const wxString id = wxS( "plus.crosshair.motion" );

    BOOST_CHECK( NEW_SETTINGS::IsNew( id, 1, {} ) );
    BOOST_CHECK( NEW_SETTINGS::IsNew( id, 1, { wxS( "plus.tools.show_hover" ) } ) );
    BOOST_CHECK( !NEW_SETTINGS::IsNew( id, 1, { id } ) );
}

BOOST_AUTO_TEST_CASE( NextReleaseClearsOldDots )
{
    BOOST_CHECK( !NEW_SETTINGS::IsNew( wxS( "plus.crosshair.motion" ), 2, {} ) );
    BOOST_CHECK( !NEW_SETTINGS::IsNew( wxS( "unknown.setting" ), 1, {} ) );
}

BOOST_AUTO_TEST_SUITE_END()

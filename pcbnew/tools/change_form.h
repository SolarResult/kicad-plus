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
 * along with this program; if not, you may find one here:
 * http://www.gnu.org/licenses/old-licenses/gpl-2.0.html
 * or you may search the http://www.gnu.org website for the version 2 license,
 * or you may write to the Free Software Foundation, Inc.,
 * 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301, USA
 */

#ifndef CHANGE_FORM_H
#define CHANGE_FORM_H

#include <map>
#include <memory>
#include <optional>
#include <vector>

#include <tools/change_parameters.h>

class BOARD;
class BOARD_ITEM;
class COMMIT;
class UNITS_PROVIDER;


/// One line of the dialog: a tick box and a value.
struct CHANGE_ROW
{
    wxString                             m_Key;     ///< Unique, also between tabs
    wxString                             m_Label;   ///< Translated
    std::vector<const CHANGE_PARAMETER*> m_Params;  ///< One for every kind of item having it

    const CHANGE_PARAMETER& Param() const { return *m_Params.front(); }
};


struct CHANGE_SECTION
{
    wxString                m_Title;    ///< Translated; empty for the most used parameters
    std::vector<CHANGE_ROW> m_Rows;
};


struct CHANGE_TAB
{
    wxString                    m_Key;
    wxString                    m_Label;    ///< Translated
    std::vector<KICAD_T>        m_Types;
    std::vector<CHANGE_SECTION> m_Sections;

    const CHANGE_ROW* Find( const wxString& aKey ) const;
};


/// What the user has entered in a row.
struct CHANGE_ENTRY
{
    bool                        m_Ticked = false;
    std::optional<CHANGE_VALUE> m_Value;    ///< Nets are kept by name, as their codes may change
    wxString                    m_Text;     ///< As typed, if it isn't a valid value
    wxString                    m_Error;
};


/// The entries of all rows; separate from the form, so that they survive a change of the board.
using CHANGE_ENTRIES = std::map<wxString, CHANGE_ENTRY>;


/**
 * The contents of the Change dialog: tabs with rows, what is filled in there, and which of it
 * goes to which item.  Knows nothing about windows.
 */
class CHANGE_FORM
{
public:
    CHANGE_FORM( BOARD* aBoard, UNITS_PROVIDER* aUnits, CHANGE_ENTRIES& aEntries );

    const CHANGE_PARAMETERS&       Parameters() const { return m_parameters; }
    const std::vector<CHANGE_TAB>& Tabs() const { return m_tabs; }

    /// @return the tab for a type of item, or nullptr.
    const CHANGE_TAB* TabFor( KICAD_T aType ) const;
    const CHANGE_TAB* FindTab( const wxString& aKey ) const;

    const CHANGE_ENTRY& Entry( const CHANGE_ROW& aRow ) const;

    /// Fill in a value, which ticks the row as well.
    void SetValue( const CHANGE_ROW& aRow, const CHANGE_VALUE& aValue );

    /// As SetValue(), for typed text.  Text without a meaning is kept and refused by Assignments().
    void SetText( const CHANGE_ROW& aRow, const wxString& aText );

    void SetTicked( const CHANGE_ROW& aRow, bool aTicked );
    void UntickAll( const CHANGE_TAB& aTab );

    int TickedCount( const CHANGE_TAB& aTab ) const;

    /**
     * The ticked rows of a tab.
     * @param aError gets the reason if one of them has no usable value; the result is empty then.
     */
    std::vector<CHANGE_ASSIGNMENT> Assignments( const CHANGE_TAB& aTab, wxString* aError = nullptr ) const;

    /// @return true if something is ticked that \a aItem has.
    bool Fits( BOARD_ITEM* aItem ) const;

    /**
     * The item to change if \a aItem is clicked: itself, or else the footprint, table or group it
     * is a part of.
     * @return nullptr if nothing of what is ticked fits.
     */
    BOARD_ITEM* Target( BOARD_ITEM* aItem ) const;

    /// Why Target() finds nothing.
    wxString Refusal( const BOARD_ITEM* aItem ) const;

    /**
     * Replace groups by their members, and footprints and tables by their texts, if the ticked
     * parameters are for those.  Pads are never included, as that would silently modify the land
     * patterns.
     */
    std::vector<BOARD_ITEM*> Expand( const std::vector<BOARD_ITEM*>& aItems ) const;

    /// Give every item the ticked values of its own tab.
    CHANGE_RESULT Apply( COMMIT& aCommit, const std::vector<BOARD_ITEM*>& aItems,
                         bool aOverrideLocks = false ) const;

    /// Forget what is only valid on one board.
    static void ForgetBoard( CHANGE_ENTRIES& aEntries );

    /// Changes whenever the form has to be built again, because the board got other choices.
    static wxString Signature( const BOARD* aBoard, UNITS_PROVIDER* aUnits );

private:
    void buildTabs();

private:
    BOARD*                  m_board;
    CHANGE_PARAMETERS       m_parameters;
    CHANGE_ENTRIES&         m_entries;
    std::vector<CHANGE_TAB> m_tabs;

    /// Variants of shared parameters which are limited to the choices of one tab.
    std::vector<std::unique_ptr<CHANGE_PARAMETER>> m_limited;
};

#endif // CHANGE_FORM_H

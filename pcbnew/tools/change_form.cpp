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

#include "change_form.h"

#include <functional>
#include <set>

#include <board.h>
#include <board_design_settings.h>
#include <core/kicad_algo.h>
#include <eda_group.h>
#include <footprint.h>
#include <netclass.h>
#include <netinfo.h>
#include <pcb_field.h>
#include <pcb_group.h>
#include <pcb_table.h>
#include <pcb_tablecell.h>
#include <pcb_text.h>
#include <project/net_settings.h>
#include <properties/property_mgr.h>
#include <units_provider.h>


namespace
{

struct TAB_LAYOUT
{
    wxString              m_Key;
    wxString              m_Label;
    std::vector<wxString> m_Families;

    /// The parameters to start with: ids of shared ones, or property names of the families.
    std::vector<wxString> m_First;
};


std::vector<TAB_LAYOUT> tabLayouts()
{
    return {
        { wxT( "track" ), _( "Track" ), { wxT( "track" ) },
          { wxT( "width" ), wxT( "layer" ), wxT( "net" ), wxT( "netclass" ), wxT( "locked" ) } },

        { wxT( "via" ), _( "Via" ), { wxT( "via" ) },
          { wxT( "diameter" ), wxT( "drill" ), wxT( "/Via Type" ), wxT( "stop" ), wxT( "/Layer Top" ),
            wxT( "/Layer Bottom" ), wxT( "net" ), wxT( "netclass" ), wxT( "locked" ) } },

        { wxT( "pad" ), _( "Pad" ), { wxT( "pad" ) },
          { wxT( "shape" ), wxT( "diameter" ), wxT( "/Size X" ), wxT( "/Size Y" ), wxT( "drill" ),
            wxT( "/Pad Type" ), wxT( "/Pad Number" ), wxT( "angle" ), wxT( "clearance" ),
            wxT( "thermals" ), wxT( "net" ), wxT( "netclass" ) } },

        { wxT( "footprint" ), _( "Footprint" ), { wxT( "footprint" ) },
          { wxT( "/field:Value" ), wxT( "/reference" ), wxT( "layer" ), wxT( "angle" ), wxT( "locked" ),
            wxT( "/Do not Populate" ), wxT( "/Exclude From Bill of Materials" ),
            wxT( "/Exclude From Position Files" ) } },

        // Value and designator are parameters of the footprint, but their texts can be clicked too
        { wxT( "text" ), _( "Text" ), { wxT( "text" ), wxT( "field" ), wxT( "textbox" ) },
          { wxT( "text" ), wxT( "footprint/field:Value" ), wxT( "footprint/reference" ), wxT( "size" ),
            wxT( "thickness" ), wxT( "ratio" ), wxT( "font" ), wxT( "layer" ), wxT( "halign" ),
            wxT( "valign" ), wxT( "bold" ), wxT( "italic" ), wxT( "visible" ), wxT( "angle" ),
            wxT( "mirrored" ), wxT( "locked" ) } },

        { wxT( "zone" ), _( "Zone" ), { wxT( "zone" ) },
          { wxT( "layer" ), wxT( "net" ), wxT( "clearance" ), wxT( "width" ), wxT( "rank" ),
            wxT( "thermals" ), wxT( "pour" ), wxT( "orphans" ), wxT( "locked" ) } },

        { wxT( "shape" ), _( "Graphics" ), { wxT( "shape" ) },
          { wxT( "width" ), wxT( "layer" ), wxT( "style" ), wxT( "/Fill" ), wxT( "net" ),
            wxT( "locked" ) } },

        { wxT( "dimension" ), _( "Dimension" ), { wxT( "dimension" ) },
          { wxT( "width" ), wxT( "layer" ), wxT( "size" ), wxT( "thickness" ), wxT( "font" ),
            wxT( "/Units" ), wxT( "/Precision" ), wxT( "locked" ) } },

        { wxT( "other" ), _( "Other" ), {}, { wxT( "layer" ), wxT( "locked" ), wxT( "width" ) } }
    };
}


const CHANGE_ENTRY EMPTY_ENTRY;


bool isRowFor( const CHANGE_PARAMETER& aParam, const std::vector<KICAD_T>& aTypes )
{
    return std::any_of( aTypes.begin(), aTypes.end(),
                        [&]( KICAD_T aType )
                        {
                            return aParam.BindingFor( aType ) != nullptr;
                        } );
}

} // namespace


const CHANGE_ROW* CHANGE_TAB::Find( const wxString& aKey ) const
{
    for( const CHANGE_SECTION& section : m_Sections )
    {
        for( const CHANGE_ROW& row : section.m_Rows )
        {
            if( row.m_Key == aKey )
                return &row;
        }
    }

    return nullptr;
}


CHANGE_FORM::CHANGE_FORM( BOARD* aBoard, UNITS_PROVIDER* aUnits, CHANGE_ENTRIES& aEntries ) :
        m_board( aBoard ),
        m_parameters( aBoard, aUnits ),
        m_entries( aEntries )
{
    buildTabs();
}


void CHANGE_FORM::buildTabs()
{
    const std::vector<CHANGE_FAMILY> families = CHANGE_PARAMETERS::Families();
    std::vector<TAB_LAYOUT>          layouts = tabLayouts();
    std::set<wxString>               assigned;

    for( const TAB_LAYOUT& layout : layouts )
        assigned.insert( layout.m_Families.begin(), layout.m_Families.end() );

    for( const CHANGE_FAMILY& family : families )
    {
        if( !assigned.contains( family.m_Key ) )
            layouts.back().m_Families.push_back( family.m_Key );
    }

    for( const TAB_LAYOUT& layout : layouts )
    {
        const bool isOther = &layout == &layouts.back();

        CHANGE_TAB tab;
        tab.m_Key = layout.m_Key;
        tab.m_Label = layout.m_Label;

        for( const CHANGE_FAMILY& family : families )
        {
            if( alg::contains( layout.m_Families, family.m_Key ) )
                tab.m_Types.insert( tab.m_Types.end(), family.m_Types.begin(), family.m_Types.end() );
        }

        std::set<const CHANGE_PARAMETER*> placed;

        auto addRow =
                [&]( CHANGE_SECTION& aSection, const CHANGE_PARAMETER& aParam )
                {
                    if( !placed.insert( &aParam ).second )
                        return;

                    // The same property of several kinds of items is one row.  Not in the other
                    // tab, which has a section for each of them.
                    for( CHANGE_SECTION& section : tab.m_Sections )
                    {
                        for( CHANGE_ROW& row : section.m_Rows )
                        {
                            const CHANGE_PARAMETER& first = row.Param();

                            if( !isOther && !first.m_Family.IsEmpty() && !aParam.m_Family.IsEmpty()
                                && row.m_Params.back()->m_Family != aParam.m_Family
                                && row.m_Label == aParam.m_Label && first.m_Kind == aParam.m_Kind
                                && first.m_Optional == aParam.m_Optional && first.m_Choices == aParam.m_Choices )
                            {
                                row.m_Params.push_back( &aParam );
                                return;
                            }
                        }
                    }

                    CHANGE_ROW              row;
                    const CHANGE_PARAMETER* param = &aParam;

                    row.m_Key = tab.m_Key + wxT( ":" ) + aParam.m_Id;
                    row.m_Label = aParam.m_Label;

                    // Call shared parameters what KiCad calls them for this kind of item
                    if( !isOther && ( aParam.m_Id == wxT( "width" ) || aParam.m_Id == wxT( "style" ) ) )
                    {
                        for( KICAD_T type : tab.m_Types )
                        {
                            if( const CHANGE_BINDING* binding = aParam.BindingFor( type ) )
                                row.m_Label = wxGetTranslation( binding->m_Properties.front() );
                        }
                    }

                    if( aParam.m_Id == wxT( "layer" ) && ( tab.m_Key == wxT( "track" ) || tab.m_Key == wxT( "footprint" ) ) )
                    {
                        auto limited = std::make_unique<CHANGE_PARAMETER>( aParam );
                        limited->m_CopperOnly = true;

                        if( tab.m_Key == wxT( "footprint" ) )
                        {
                            limited->m_OutsideOnly = true;
                            row.m_Label = _( "Side (Layer)" );
                        }

                        param = limited.get();
                        m_limited.push_back( std::move( limited ) );
                    }

                    row.m_Params.push_back( param );
                    aSection.m_Rows.push_back( std::move( row ) );
                };

        tab.m_Sections.emplace_back();

        for( const wxString& name : layout.m_First )
        {
            if( !name.StartsWith( wxT( "/" ) ) )
            {
                const CHANGE_PARAMETER* param = m_parameters.Find( name );

                wxCHECK2_MSG( param, continue, wxT( "No parameter " ) + name );
                addRow( tab.m_Sections.front(), *param );
                continue;
            }

            for( const wxString& family : layout.m_Families )
            {
                if( const CHANGE_PARAMETER* param = m_parameters.Find( family + name ) )
                    addRow( tab.m_Sections.front(), *param );
            }
        }

        // The other parameters, grouped as in the properties panel
        auto addGrouped =
                [&]( const CHANGE_PARAMETER& aParam, const wxString& aGroup )
                {
                    if( placed.contains( &aParam ) )
                        return;

                    auto it = std::find_if( tab.m_Sections.begin(), tab.m_Sections.end(),
                                            [&]( const CHANGE_SECTION& aSection )
                                            {
                                                return aSection.m_Title == aGroup;
                                            } );

                    size_t index = it - tab.m_Sections.begin();

                    if( it == tab.m_Sections.end() )
                        tab.m_Sections.push_back( { aGroup, {} } );

                    // Merging looks through all sections, so do not work on a copy
                    addRow( tab.m_Sections[index], aParam );
                };

        const wxString more = isOther ? wxString() : _( "More" );

        for( const CHANGE_PARAMETER& param : m_parameters.Shared() )
        {
            if( isRowFor( param, tab.m_Types ) )
                addGrouped( param, param.m_Group.IsEmpty() ? more : param.m_Group );
        }

        for( const CHANGE_FAMILY& family : families )
        {
            if( !alg::contains( layout.m_Families, family.m_Key ) )
                continue;

            for( const CHANGE_PARAMETER& param : m_parameters.Specific() )
            {
                if( param.m_Family != family.m_Key )
                    continue;

                if( isOther )
                    addGrouped( param, family.m_Label );
                else
                    addGrouped( param, param.m_Group.IsEmpty() ? more : param.m_Group );
            }
        }

        std::erase_if( tab.m_Sections,
                       []( const CHANGE_SECTION& aSection )
                       {
                           return aSection.m_Rows.empty();
                       } );

        m_tabs.push_back( std::move( tab ) );
    }
}


const CHANGE_TAB* CHANGE_FORM::TabFor( KICAD_T aType ) const
{
    for( const CHANGE_TAB& tab : m_tabs )
    {
        if( alg::contains( tab.m_Types, aType ) )
            return &tab;
    }

    return nullptr;
}


const CHANGE_TAB* CHANGE_FORM::FindTab( const wxString& aKey ) const
{
    for( const CHANGE_TAB& tab : m_tabs )
    {
        if( tab.m_Key == aKey )
            return &tab;
    }

    return nullptr;
}


const CHANGE_ENTRY& CHANGE_FORM::Entry( const CHANGE_ROW& aRow ) const
{
    auto it = m_entries.find( aRow.m_Key );
    return it == m_entries.end() ? EMPTY_ENTRY : it->second;
}


void CHANGE_FORM::SetValue( const CHANGE_ROW& aRow, const CHANGE_VALUE& aValue )
{
    CHANGE_ENTRY entry;
    entry.m_Ticked = true;
    entry.m_Value = aValue;

    if( aRow.Param().m_Kind == CHANGE_KIND::NET )
    {
        if( const long long* code = std::get_if<long long>( &aValue ) )
        {
            NETINFO_ITEM* net = m_board->FindNet( static_cast<int>( *code ) );
            entry.m_Value = net ? net->GetNetname() : wxString();
        }
    }

    m_entries[aRow.m_Key] = std::move( entry );
}


void CHANGE_FORM::SetText( const CHANGE_ROW& aRow, const wxString& aText )
{
    wxString error;

    // The list of a combo box has texts which are not numbers, such as "none"
    for( const auto& [label, value] : aRow.Param().m_Kind == CHANGE_KIND::STRING
                                              ? std::vector<std::pair<wxString, CHANGE_VALUE>>()
                                              : m_parameters.Values( aRow.Param() ) )
    {
        if( label == aText )
        {
            SetValue( aRow, value );
            return;
        }
    }

    if( std::optional<CHANGE_VALUE> value = m_parameters.Parse( aRow.Param(), aText, &error ) )
    {
        SetValue( aRow, *value );
        return;
    }

    CHANGE_ENTRY entry;
    entry.m_Ticked = true;
    entry.m_Text = aText;
    entry.m_Error = error;
    m_entries[aRow.m_Key] = std::move( entry );
}


void CHANGE_FORM::SetTicked( const CHANGE_ROW& aRow, bool aTicked )
{
    m_entries[aRow.m_Key].m_Ticked = aTicked;
}


void CHANGE_FORM::UntickAll( const CHANGE_TAB& aTab )
{
    for( const CHANGE_SECTION& section : aTab.m_Sections )
    {
        for( const CHANGE_ROW& row : section.m_Rows )
        {
            if( auto it = m_entries.find( row.m_Key ); it != m_entries.end() )
                it->second.m_Ticked = false;
        }
    }
}


int CHANGE_FORM::TickedCount( const CHANGE_TAB& aTab ) const
{
    int count = 0;

    for( const CHANGE_SECTION& section : aTab.m_Sections )
    {
        for( const CHANGE_ROW& row : section.m_Rows )
            count += Entry( row ).m_Ticked;
    }

    return count;
}


std::vector<CHANGE_ASSIGNMENT> CHANGE_FORM::Assignments( const CHANGE_TAB& aTab, wxString* aError ) const
{
    std::vector<CHANGE_ASSIGNMENT> result;

    auto fail =
            [&]( const CHANGE_ROW& aRow, const wxString& aReason ) -> std::vector<CHANGE_ASSIGNMENT>
            {
                if( aError )
                    *aError = wxString::Format( wxT( "%s: %s" ), aRow.m_Label, aReason );

                return {};
            };

    for( const CHANGE_SECTION& section : aTab.m_Sections )
    {
        for( const CHANGE_ROW& row : section.m_Rows )
        {
            const CHANGE_ENTRY& entry = Entry( row );

            if( !entry.m_Ticked )
                continue;

            if( !entry.m_Value )
                return fail( row, entry.m_Error.IsEmpty() ? _( "choose a value first" ) : entry.m_Error );

            CHANGE_VALUE value = *entry.m_Value;

            if( row.Param().m_Kind == CHANGE_KIND::NET )
            {
                const wxString* name = std::get_if<wxString>( &value );
                NETINFO_ITEM*   net = name && !name->IsEmpty() ? m_board->FindNet( *name ) : nullptr;

                if( name && !name->IsEmpty() && !net )
                    return fail( row, _( "this net does not exist any more" ) );

                value = static_cast<long long>( net ? net->GetNetCode() : NETINFO_LIST::UNCONNECTED );
            }

            result.push_back( { row.m_Label, row.m_Params, value } );
        }
    }

    return result;
}


bool CHANGE_FORM::Fits( BOARD_ITEM* aItem ) const
{
    const CHANGE_TAB* tab = TabFor( aItem->Type() );

    if( !tab )
        return false;

    for( const CHANGE_SECTION& section : tab->m_Sections )
    {
        for( const CHANGE_ROW& row : section.m_Rows )
        {
            if( Entry( row ).m_Ticked
                && std::any_of( row.m_Params.begin(), row.m_Params.end(),
                                [&]( const CHANGE_PARAMETER* aParam )
                                {
                                    return m_parameters.Applies( *aParam, aItem );
                                } ) )
            {
                return true;
            }
        }
    }

    return false;
}


BOARD_ITEM* CHANGE_FORM::Target( BOARD_ITEM* aItem ) const
{
    std::vector<BOARD_ITEM*> candidates = { aItem };

    if( aItem->Type() == PCB_TABLECELL_T )
        candidates.push_back( static_cast<BOARD_ITEM*>( aItem->GetParent() ) );

    if( FOOTPRINT* footprint = aItem->GetParentFootprint() )
        candidates.push_back( footprint );

    for( EDA_ITEM* item = candidates.back(); item && item->GetParentGroup(); )
    {
        item = item->GetParentGroup()->AsEdaItem();
        candidates.push_back( static_cast<BOARD_ITEM*>( item ) );
    }

    for( BOARD_ITEM* candidate : candidates )
    {
        if( candidate && Fits( candidate ) )
            return candidate;
    }

    return nullptr;
}


wxString CHANGE_FORM::Refusal( const BOARD_ITEM* aItem ) const
{
    const CHANGE_TAB* tab = TabFor( aItem->Type() );

    if( !tab )
        return _( "This object cannot be changed here" );

    // An unusable value is no reason to call it unticked
    if( TickedCount( *tab ) == 0 )
        return wxString::Format( _( "Nothing is ticked on the tab %s" ), tab->m_Label );

    return wxString::Format( _( "This object has none of what is ticked on the tab %s" ), tab->m_Label );
}


std::vector<BOARD_ITEM*> CHANGE_FORM::Expand( const std::vector<BOARD_ITEM*>& aItems ) const
{
    std::vector<BOARD_ITEM*>           result;
    std::set<BOARD_ITEM*>              seen;
    std::function<void( BOARD_ITEM* )> add;

    auto append =
            [&]( BOARD_ITEM* aItem )
            {
                if( seen.insert( aItem ).second )
                    result.push_back( aItem );
            };

    // Texts of footprints get their looks this way, but not all the same contents
    const CHANGE_TAB* textTab = TabFor( PCB_TEXT_T );
    bool              setsContents = false;

    for( const wxChar* key : { wxT( "text:text" ), wxT( "text:footprint/field:Value" ),
                                 wxT( "text:footprint/reference" ) } )
    {
        if( const CHANGE_ROW* row = textTab->Find( key ) )
            setsContents |= Entry( *row ).m_Ticked;
    }

    add = [&]( BOARD_ITEM* aItem )
    {
        if( Fits( aItem ) )
        {
            append( aItem );
            return;
        }

        std::vector<BOARD_ITEM*> parts;

        if( aItem->Type() == PCB_GROUP_T )
        {
            for( BOARD_ITEM* member : static_cast<PCB_GROUP*>( aItem )->GetBoardItems() )
                add( member );

            return;
        }
        else if( aItem->Type() == PCB_FOOTPRINT_T && !setsContents )
        {
            FOOTPRINT* footprint = static_cast<FOOTPRINT*>( aItem );

            for( PCB_FIELD* field : footprint->GetFields() )
            {
                if( field->IsVisible() )
                    parts.push_back( field );
            }

            for( BOARD_ITEM* item : footprint->GraphicalItems() )
            {
                if( item->Type() == PCB_TEXT_T )
                    parts.push_back( item );
            }
        }
        else if( PCB_TABLE* table = dynamic_cast<PCB_TABLE*>( aItem ) )
        {
            for( PCB_TABLECELL* cell : table->GetCells() )
                parts.push_back( cell );
        }

        bool expanded = false;

        for( BOARD_ITEM* part : parts )
        {
            if( Fits( part ) )
            {
                append( part );
                expanded = true;
            }
        }

        // Keep it, so that it gets reported as not applicable
        if( !expanded )
            append( aItem );
    };

    for( BOARD_ITEM* item : aItems )
        add( item );

    return result;
}


CHANGE_RESULT CHANGE_FORM::Apply( COMMIT& aCommit, const std::vector<BOARD_ITEM*>& aItems,
                                  bool aOverrideLocks ) const
{
    CHANGE_RESULT                                         result;
    std::vector<std::pair<const CHANGE_TAB*, std::vector<BOARD_ITEM*>>> groups;

    for( BOARD_ITEM* item : aItems )
    {
        const CHANGE_TAB* tab = TabFor( item->Type() );

        if( !tab || TickedCount( *tab ) == 0 )
        {
            result.m_NotApplicable++;
            continue;
        }

        auto it = std::find_if( groups.begin(), groups.end(),
                                [&]( const auto& aGroup )
                                {
                                    return aGroup.first == tab;
                                } );

        if( it == groups.end() )
            it = groups.insert( groups.end(), { tab, {} } );

        it->second.push_back( item );
    }

    std::vector<std::vector<CHANGE_ASSIGNMENT>> assignments;

    // A mistake on one tab must not leave the others half done
    for( const auto& [tab, items] : groups )
    {
        wxString error;

        assignments.push_back( Assignments( *tab, &error ) );

        if( !error.IsEmpty() )
        {
            result.m_Invalid = static_cast<int>( aItems.size() );
            result.m_NotApplicable = 0;
            result.m_Message = error;
            return result;
        }
    }

    for( size_t ii = 0; ii < groups.size(); ++ii )
        result.Add( m_parameters.Apply( aCommit, assignments[ii], groups[ii].second, aOverrideLocks ) );

    return result;
}


void CHANGE_FORM::ForgetBoard( CHANGE_ENTRIES& aEntries )
{
    // Nets, net classes and layer numbers mean something else on another board, or nothing
    std::erase_if( aEntries,
                   []( const auto& aEntry )
                   {
                       const wxString id = aEntry.first.AfterFirst( ':' );

                       return id == wxT( "net" ) || id == wxT( "netclass" ) || id.Contains( wxT( "ayer" ) );
                   } );

    // The other values stay at hand, but a click must not do anything unexpected
    for( auto& [key, entry] : aEntries )
        entry.m_Ticked = false;
}


wxString CHANGE_FORM::Signature( const BOARD* aBoard, UNITS_PROVIDER* aUnits )
{
    const BOARD_DESIGN_SETTINGS& bds = aBoard->GetDesignSettings();
    wxString                     signature;

    signature << static_cast<int>( aUnits->GetUserUnits() ) << wxT( "|" );

    for( PCB_LAYER_ID layer : aBoard->GetEnabledLayers().Seq() )
        signature << static_cast<int>( layer ) << aBoard->GetLayerName( layer ) << wxT( "|" );

    for( int width : bds.m_TrackWidthList )
        signature << width << wxT( "|" );

    for( const VIA_DIMENSION& via : bds.m_ViasDimensionsList )
        signature << via.m_Diameter << wxT( "/" ) << via.m_Drill << wxT( "|" );

    auto addClass =
            [&]( const wxString& aName, const NETCLASS& aClass )
            {
                signature << aName << wxT( " " ) << aClass.GetTrackWidth() << wxT( " " )
                          << aClass.GetViaDiameter() << wxT( " " ) << aClass.GetViaDrill() << wxT( "|" );
            };

    if( bds.m_NetSettings )
    {
        if( bds.m_NetSettings->GetDefaultNetclass() )
            addClass( wxString(), *bds.m_NetSettings->GetDefaultNetclass() );

        for( const auto& [name, netclass] : bds.m_NetSettings->GetNetclasses() )
            addClass( name, *netclass );
    }

    std::set<wxString> fields;

    for( const FOOTPRINT* footprint : aBoard->Footprints() )
    {
        for( const PCB_FIELD* field : footprint->GetFields() )
            fields.insert( field->GetUntranslatedName() );
    }

    for( const wxString& field : fields )
        signature << field << wxT( "|" );

    return signature;
}

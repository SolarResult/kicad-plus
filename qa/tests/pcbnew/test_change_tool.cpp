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


#include <qa_utils/wx_utils/unit_test_utils.h>
#include <pcbnew_utils/board_test_utils.h>

#include <board.h>
#include <board_commit.h>
#include <board_design_settings.h>
#include <footprint.h>
#include <netinfo.h>
#include <pad.h>
#include <pcb_dimension.h>
#include <pcb_field.h>
#include <pcb_group.h>
#include <pcb_shape.h>
#include <pcb_table.h>
#include <pcb_tablecell.h>
#include <pcb_text.h>
#include <pcb_textbox.h>
#include <pcb_track.h>
#include <pcb_view.h>
#include <project/net_settings.h>
#include <properties/property.h>
#include <properties/property_mgr.h>
#include <settings/settings_manager.h>
#include <tool/tool_manager.h>
#include <tools/change_form.h>
#include <tools/change_parameters.h>
#include <tools/pcb_selection_tool.h>
#include <units_provider.h>
#include <zone.h>


static long long mm( double aValue )
{
    return pcbIUScale.mmToIU( aValue );
}


struct CHANGE_FIXTURE
{
    CHANGE_FIXTURE() :
            m_units( pcbIUScale, EDA_UNITS::MM )
    {
        m_manager.SetEnvironment( &m_board, nullptr, nullptr, nullptr, nullptr );
        m_tool = new KI_TEST::DUMMY_TOOL();
        m_manager.RegisterTool( m_tool );

        m_board.SetCopperLayerCount( 4 );
        m_board.Add( new NETINFO_ITEM( &m_board, wxT( "GND" ), 1 ) );
        m_board.Add( new NETINFO_ITEM( &m_board, wxT( "VCC" ), 2 ) );

        m_track = new PCB_TRACK( &m_board );
        m_track->SetEnd( VECTOR2I( mm( 10 ), 0 ) );
        m_track->SetWidth( mm( 0.2 ) );
        m_track->SetLayer( F_Cu );
        m_board.Add( m_track );
        m_track->SetNetCode( 1 );

        m_via = new PCB_VIA( &m_board );
        m_via->SetPosition( VECTOR2I( mm( 10 ), 0 ) );
        m_via->SetWidth( PADSTACK::ALL_LAYERS, mm( 0.8 ) );
        m_via->SetDrill( mm( 0.4 ) );
        m_board.Add( m_via );
        m_via->SetNetCode( 1 );

        m_footprint = new FOOTPRINT( &m_board );
        m_footprint->SetReference( wxT( "R1" ) );
        m_footprint->SetValue( wxT( "10k" ) );

        m_pad = new PAD( m_footprint );
        m_pad->SetAttribute( PAD_ATTRIB::PTH );
        m_pad->SetSize( PADSTACK::ALL_LAYERS, VECTOR2I( mm( 1.6 ), mm( 1.6 ) ) );
        m_pad->SetDrillSize( VECTOR2I( mm( 0.8 ), mm( 0.8 ) ) );
        m_footprint->Add( m_pad );

        m_footprintText = new PCB_TEXT( m_footprint );
        m_footprintText->SetText( wxT( "inside" ) );
        m_footprintText->SetLayer( F_SilkS );
        m_footprint->Add( m_footprintText );
        m_board.Add( m_footprint );
        m_pad->SetNetCode( 1 );

        m_zone = new ZONE( &m_board );
        m_zone->SetLayer( F_Cu );
        m_zone->AppendCorner( VECTOR2I( 0, mm( 20 ) ), -1 );
        m_zone->AppendCorner( VECTOR2I( mm( 10 ), mm( 20 ) ), -1 );
        m_zone->AppendCorner( VECTOR2I( mm( 10 ), mm( 30 ) ), -1 );
        m_board.Add( m_zone );
        m_zone->SetNetCode( 1 );

        m_text = new PCB_TEXT( &m_board );
        m_text->SetText( wxT( "outside" ) );
        m_text->SetLayer( F_SilkS );
        m_board.Add( m_text );

        m_shape = new PCB_SHAPE( &m_board, SHAPE_T::SEGMENT );
        m_shape->SetEnd( VECTOR2I( mm( 5 ), 0 ) );
        m_shape->SetLayer( F_SilkS );
        m_board.Add( m_shape );

        m_dimension = new PCB_DIM_ALIGNED( &m_board );
        m_dimension->SetEnd( VECTOR2I( mm( 5 ), 0 ) );
        m_dimension->SetLayer( Dwgs_User );
        m_board.Add( m_dimension );

        m_board.BuildConnectivity();
        m_params = std::make_unique<CHANGE_PARAMETERS>( &m_board, &m_units );
    }

    const CHANGE_PARAMETER& Param( const wxString& aId ) const
    {
        const CHANGE_PARAMETER* param = m_params->Find( aId );
        BOOST_REQUIRE_MESSAGE( param, "No parameter " << aId );
        return *param;
    }

    CHANGE_RESULT Apply( const wxString& aId, const CHANGE_VALUE& aValue,
                         const std::vector<BOARD_ITEM*>& aItems, bool aOverrideLocks = false )
    {
        BOARD_COMMIT            commit( m_tool );
        PROPERTY_COMMIT_HANDLER handler( &commit );
        CHANGE_RESULT result = m_params->Apply( commit, Param( aId ), aValue, aItems, aOverrideLocks );

        BOOST_CHECK_EQUAL( commit.Empty(), result.m_Changed == 0 );

        if( !commit.Empty() )
            commit.Push( wxT( "Change" ) );

        return result;
    }

    KIGFX::PCB_VIEW                    m_view;      // Has to outlive the board
    UNITS_PROVIDER                     m_units;
    BOARD                              m_board;
    TOOL_MANAGER                       m_manager;
    KI_TEST::DUMMY_TOOL*               m_tool;
    std::unique_ptr<CHANGE_PARAMETERS> m_params;

    PCB_TRACK*       m_track;
    PCB_VIA*         m_via;
    FOOTPRINT*       m_footprint;
    PAD*             m_pad;
    PCB_TEXT*        m_footprintText;
    ZONE*            m_zone;
    PCB_TEXT*        m_text;
    PCB_SHAPE*       m_shape;
    PCB_DIM_ALIGNED* m_dimension;
};


/// @return true if a parameter which applies to the item sets the property.
static bool isOffered( const CHANGE_PARAMETERS& aParams, BOARD_ITEM* aItem, const wxString& aProperty )
{
    for( const std::vector<CHANGE_PARAMETER>* list : { &aParams.Shared(), &aParams.Specific() } )
    {
        for( const CHANGE_PARAMETER& param : *list )
        {
            const CHANGE_BINDING* binding = param.BindingFor( aItem->Type() );

            if( binding && binding->m_Complete && alg::contains( binding->m_Properties, aProperty )
                && aParams.Applies( param, aItem ) )
            {
                return true;
            }
        }
    }

    return false;
}


static bool isUsable( PROPERTY_BASE* aProperty, BOARD_ITEM* aItem )
{
    PROPERTY_MANAGER& propMgr = PROPERTY_MANAGER::Instance();
    TYPE_ID           type = TYPE_HASH( *aItem );

    return propMgr.IsAvailableFor( type, aProperty, aItem )
           && propMgr.IsWriteableFor( type, aProperty, aItem );
}


BOOST_FIXTURE_TEST_SUITE( ChangeTool, CHANGE_FIXTURE )


BOOST_AUTO_TEST_CASE( EveryWritablePropertyIsOffered )
{
    // Properties which are registered, but read only or never available for the type
    const std::set<wxString> notUsable = {
        wxT( "dimension/Hyperlink" ),
        wxT( "dimension/Knockout" ),
        wxT( "dimension/Vertical Justification" ),
        wxT( "dimension/Visible" ),
        wxT( "footprint/Component Class" ),
        wxT( "footprint/Keywords" ),
        wxT( "footprint/Library Description" ),
        wxT( "footprint/Library Link" ),
        wxT( "generator/Tuning Mode" ),
        wxT( "shape/Allow Teardrops To Span Two Tracks" ),
        wxT( "shape/Best Length Ratio" ),
        wxT( "shape/Best Width Ratio" ),
        wxT( "shape/Curved Teardrops" ),
        wxT( "shape/Enable Teardrops" ),
        wxT( "shape/Max Length" ),
        wxT( "shape/Max Width" ),
        wxT( "shape/Max Width Ratio" ),
        wxT( "shape/Prefer Zone Connections" ),
        wxT( "shape/Shape" ),
        wxT( "tablecell/Allow Teardrops To Span Two Tracks" ),
        wxT( "tablecell/Angle" ),
        wxT( "tablecell/Best Length Ratio" ),
        wxT( "tablecell/Best Width Ratio" ),
        wxT( "tablecell/Curved Teardrops" ),
        wxT( "tablecell/Enable Teardrops" ),
        wxT( "tablecell/Fill" ),
        wxT( "tablecell/Fill Color" ),
        wxT( "tablecell/Max Length" ),
        wxT( "tablecell/Max Width" ),
        wxT( "tablecell/Max Width Ratio" ),
        wxT( "tablecell/Prefer Zone Connections" ),
        wxT( "tablecell/Radius" ),
        wxT( "tablecell/Visible" ),
        wxT( "text/Visible" ),
        wxT( "textbox/Allow Teardrops To Span Two Tracks" ),
        wxT( "textbox/Angle" ),
        wxT( "textbox/Best Length Ratio" ),
        wxT( "textbox/Best Width Ratio" ),
        wxT( "textbox/Curved Teardrops" ),
        wxT( "textbox/Enable Teardrops" ),
        wxT( "textbox/Fill" ),
        wxT( "textbox/Fill Color" ),
        wxT( "textbox/Max Length" ),
        wxT( "textbox/Max Width" ),
        wxT( "textbox/Max Width Ratio" ),
        wxT( "textbox/Prefer Zone Connections" ),
        wxT( "textbox/Radius" ),
        wxT( "textbox/Visible" ),
        wxT( "track/Allow Teardrops To Span Two Tracks" ),
        wxT( "track/Best Length Ratio" ),
        wxT( "track/Best Width Ratio" ),
        wxT( "track/Curved Teardrops" ),
        wxT( "track/Enable Teardrops" ),
        wxT( "track/Max Length" ),
        wxT( "track/Max Width" ),
        wxT( "track/Max Width Ratio" ),
        wxT( "track/Prefer Zone Connections" ),
        wxT( "via/Prefer Zone Connections" ),
        wxT( "zone/Allow Teardrops To Span Two Tracks" ),
        wxT( "zone/Best Length Ratio" ),
        wxT( "zone/Best Width Ratio" ),
        wxT( "zone/Curved Teardrops" ),
        wxT( "zone/Enable Teardrops" ),
        wxT( "zone/Max Length" ),
        wxT( "zone/Max Width" ),
        wxT( "zone/Max Width Ratio" ),
        wxT( "zone/Prefer Zone Connections" ),
        wxT( "tablecell/Arc End Angle" ),
        wxT( "tablecell/Arc Start Angle" ),
        wxT( "tablecell/Ellipse Rotation" ),
        wxT( "tablecell/End Length" ),
        wxT( "tablecell/End Shape" ),
        wxT( "tablecell/End Stroke Width" ),
        wxT( "tablecell/End Width" ),
        wxT( "tablecell/Major Radius" ),
        wxT( "tablecell/Minor Radius" ),
        wxT( "tablecell/Start Length" ),
        wxT( "tablecell/Start Shape" ),
        wxT( "tablecell/Start Stroke Width" ),
        wxT( "tablecell/Start Width" ),
        wxT( "textbox/Arc End Angle" ),
        wxT( "textbox/Arc Start Angle" ),
        wxT( "textbox/Ellipse Rotation" ),
        wxT( "textbox/End Length" ),
        wxT( "textbox/End Shape" ),
        wxT( "textbox/End Stroke Width" ),
        wxT( "textbox/End Width" ),
        wxT( "textbox/Major Radius" ),
        wxT( "textbox/Minor Radius" ),
        wxT( "textbox/Start Length" ),
        wxT( "textbox/Start Shape" ),
        wxT( "textbox/Start Stroke Width" ),
        wxT( "textbox/Start Width" ),
    };

    PROPERTY_MANAGER&  propMgr = PROPERTY_MANAGER::Instance();
    std::set<wxString> foundNotUsable;
    int                offered = 0;

    for( const CHANGE_FAMILY& family : CHANGE_PARAMETERS::Families() )
    {
        std::vector<std::shared_ptr<BOARD_ITEM>> items =
                CHANGE_PARAMETERS::Prototypes( family.m_Key, &m_board );
        std::map<wxString, bool> usable;

        BOOST_REQUIRE( !items.empty() );

        for( const std::shared_ptr<BOARD_ITEM>& item : items )
        {
            BOOST_CHECK( alg::contains( family.m_Types, item->Type() ) );

            for( PROPERTY_BASE* property : propMgr.GetProperties( TYPE_HASH( *item ) ) )
            {
                if( !CHANGE_PARAMETERS::ExclusionReason( property, item->Type() ).IsEmpty() )
                    continue;

                usable.try_emplace( property->Name(), false );

                if( isUsable( property, item.get() ) )
                {
                    usable[property->Name()] = true;
                    offered++;

                    BOOST_CHECK_MESSAGE( isOffered( *m_params, item.get(), property->Name() ),
                                         "Not offered: " << family.m_Key << "/" << property->Name() );
                }
            }
        }

        for( const auto& [name, isUsed] : usable )
        {
            if( !isUsed )
                foundNotUsable.insert( family.m_Key + wxT( "/" ) + name );
        }
    }

    BOOST_CHECK_GT( offered, 200 );

    for( const wxString& name : foundNotUsable )
        BOOST_CHECK_MESSAGE( notUsable.contains( name ), "Unexpectedly not usable: " << name );

    for( const wxString& name : notUsable )
        BOOST_CHECK_MESSAGE( foundNotUsable.contains( name ), "Has become usable: " << name );
}


BOOST_AUTO_TEST_CASE( ExclusionsAreTheDocumentedOnes )
{
    const std::set<wxString> documented = {
        wxT( "Position X" ), wxT( "Position Y" ), wxT( "Start X" ), wxT( "Start Y" ),
        wxT( "End X" ), wxT( "End Y" ), wxT( "Center X" ), wxT( "Center Y" ),
        wxT( "Reference" ), wxT( "Number Box" ), wxT( "Thermal Spoke Template" ),
        wxT( "Hole Span" )
    };

    for( const CHANGE_FAMILY& family : CHANGE_PARAMETERS::Families() )
    {
        for( const auto& item : CHANGE_PARAMETERS::Prototypes( family.m_Key, &m_board ) )
        {
            for( PROPERTY_BASE* property :
                 PROPERTY_MANAGER::Instance().GetProperties( TYPE_HASH( *item ) ) )
            {
                // Hidden properties are not shown in the properties panel either
                if( property->IsHiddenFromPropertiesManager() || property->IsHiddenFromDesignEditors()
                    || property->Group() == wxT( "Fields" )
                    || ( item->Type() == PCB_GENERATOR_T && property->Name() == wxT( "Net" ) )
                    || CHANGE_PARAMETERS::ExclusionReason( property, item->Type() ).IsEmpty() )
                {
                    continue;
                }

                BOOST_CHECK_MESSAGE( documented.contains( property->Name() ),
                                     "Undocumented exclusion: " << property->Name() );
            }
        }
    }
}


// Independent of the prototypes: whatever can be edited on a real board has to be offered
BOOST_AUTO_TEST_CASE( EveryPropertyOfRealBoardIsOffered )
{
    SETTINGS_MANAGER       settings;
    std::unique_ptr<BOARD> board;

    KI_TEST::LoadBoard( settings, "api_kitchen_sink", board );
    BOOST_REQUIRE( board );

    CHANGE_PARAMETERS     params( board.get(), &m_units );
    std::set<std::string> missing;
    std::set<KICAD_T>     types;

    board->RunOnChildren(
            [&]( BOARD_ITEM* aItem )
            {
                if( aItem->Type() == PCB_MARKER_T || aItem->Type() == PCB_NETINFO_T )
                    return;

                types.insert( aItem->Type() );

                for( PROPERTY_BASE* property :
                     PROPERTY_MANAGER::Instance().GetProperties( TYPE_HASH( *aItem ) ) )
                {
                    if( !CHANGE_PARAMETERS::ExclusionReason( property, aItem->Type() ).IsEmpty()
                        || !isUsable( property, aItem )
                        || isOffered( params, aItem, property->Name() ) )
                    {
                        continue;
                    }

                    // Reference designators are excluded as a property of the footprint as well
                    if( aItem->Type() == PCB_FIELD_T && static_cast<PCB_FIELD*>( aItem )->IsReference()
                        && property->Name() == wxT( "Text" ) )
                    {
                        continue;
                    }

                    missing.insert( ( aItem->GetClass() + wxT( "/" ) + property->Name() ).ToStdString() );
                }
            },
            RECURSE_MODE::RECURSE );

    for( const std::string& name : missing )
        BOOST_ERROR( "Not offered: " + name );

    BOOST_CHECK_GT( types.size(), 6u );
}


// Every value in the menu must either be applied, and be there afterwards, or be refused
BOOST_AUTO_TEST_CASE( EveryMenuValueCanBeApplied )
{
    // Applying one value may make another property unavailable, so use fresh items all the time
    for( const std::vector<CHANGE_PARAMETER>* list : { &m_params->Shared(), &m_params->Specific() } )
    {
        for( const CHANGE_PARAMETER& param : *list )
        {
            if( param.m_Special == CHANGE_PARAMETER::SPECIAL::NETCLASS
                || param.m_Kind == CHANGE_KIND::FONT )
            {
                continue;
            }

            std::vector<std::pair<wxString, CHANGE_VALUE>> values = m_params->Values( param );
            bool                                           applicable = false;
            bool                                           accepted = false;

            if( param.m_Kind == CHANGE_KIND::STRING )
                values.emplace_back( wxT( "ABC" ), wxString( wxT( "ABC" ) ) );
            else if( param.m_Kind == CHANGE_KIND::AREA )
                values.emplace_back( wxT( "area" ), 4LL * mm( 1 ) * mm( 1 ) );
            else if( param.m_Kind == CHANGE_KIND::TIME )
                values.emplace_back( wxT( "time" ), 1000LL );

            BOOST_CHECK_MESSAGE( !values.empty(), "No values for " << param.m_Id );

            for( const auto& [label, value] : values )
            {
                BOOST_CHECK_MESSAGE( !label.IsEmpty(), "Empty label for " << param.m_Id );

                for( const CHANGE_FAMILY& family : CHANGE_PARAMETERS::Families() )
                {
                    for( const auto& item : CHANGE_PARAMETERS::Prototypes( family.m_Key, &m_board ) )
                    {
                        if( !m_params->Applies( param, item.get() ) )
                            continue;

                        applicable = true;

                        BOOST_TEST_CONTEXT( param.m_Id << " = " << label << " on " << family.m_Key )
                        {
                            BOARD_COMMIT            commit( m_tool );
                            PROPERTY_COMMIT_HANDLER handler( &commit );
                            CHANGE_RESULT           result;

                            BOOST_REQUIRE_NO_THROW( result = m_params->Apply( commit, param, value,
                                                                             { item.get() } ) );
                            BOOST_CHECK_EQUAL( result.m_Changed + result.m_Unchanged + result.m_Invalid, 1 );
                            BOOST_CHECK_EQUAL( result.m_Invalid, !m_params->Accepts( param, value, item.get() )
                                                                         && !result.m_Changed );

                            if( result.m_Invalid )
                            {
                                BOOST_CHECK( !result.m_Message.IsEmpty() );
                                continue;
                            }

                            accepted = true;

                            // The value must have arrived, unless the change made it meaningless
                            // or KiCad limits it to the size of the pad
                            if( result.m_Changed && m_params->Applies( param, item.get() )
                                && param.m_Id != wxT( "pad/Corner Radius Size" )
                                // The samples have neither tracks nor a picture to scale
                                && !param.m_Id.StartsWith( wxT( "generator/Soldermask" ) )
                                && !param.m_Id.StartsWith( wxT( "image/" ) )
                                // KiCad raises these to the smallest size that is possible
                                && !param.m_Id.EndsWith( wxT( "/Row Height" ) )
                                && !( value == CHANGE_VALUE( 0LL )
                                      && ( param.m_Id.EndsWith( wxT( "/Font Size" ) )
                                           || param.m_Id == wxT( "drillmap/Symbol Size" ) ) ) )
                            {
                                result = m_params->Apply( commit, param, value, { item.get() } );
                                BOOST_CHECK_EQUAL( result.m_Unchanged, 1 );
                            }
                        }
                    }
                }
            }

            BOOST_CHECK_MESSAGE( applicable || param.m_Special == CHANGE_PARAMETER::SPECIAL::FIELD,
                                 "Applies to nothing: " << param.m_Id );
            BOOST_CHECK_MESSAGE( accepted || !applicable, "All values refused: " << param.m_Id );
        }
    }
}


BOOST_AUTO_TEST_CASE( WidthAppliesToEveryEquivalent )
{
    CHANGE_RESULT result = Apply( wxT( "width" ), mm( 0.5 ),
                                  { m_track, m_shape, m_zone, m_dimension, m_via, m_text } );

    BOOST_CHECK_EQUAL( result.m_Changed, 4 );
    BOOST_CHECK_EQUAL( result.m_NotApplicable, 2 );
    BOOST_CHECK_EQUAL( m_track->GetWidth(), mm( 0.5 ) );
    BOOST_CHECK_EQUAL( m_shape->GetWidth(), mm( 0.5 ) );
    BOOST_CHECK_EQUAL( m_zone->GetMinThickness(), mm( 0.5 ) );
    BOOST_CHECK_EQUAL( m_dimension->GetLineThickness(), mm( 0.5 ) );
    BOOST_CHECK_EQUAL( m_via->GetWidth( F_Cu ), mm( 0.8 ) );
}


BOOST_AUTO_TEST_CASE( DrillAndDiameter )
{
    BOOST_CHECK_EQUAL( Apply( wxT( "drill" ), mm( 0.3 ), { m_via, m_pad, m_track } ).m_Changed, 2 );
    BOOST_CHECK_EQUAL( m_via->GetDrillValue(), mm( 0.3 ) );
    BOOST_CHECK_EQUAL( m_pad->GetDrillSize().x, mm( 0.3 ) );
    BOOST_CHECK_EQUAL( m_pad->GetDrillSize().y, mm( 0.3 ) );

    BOOST_CHECK_EQUAL( Apply( wxT( "diameter" ), mm( 1.2 ), { m_via, m_pad } ).m_Changed, 2 );
    BOOST_CHECK_EQUAL( m_via->GetWidth( F_Cu ), mm( 1.2 ) );
    BOOST_CHECK_EQUAL( m_pad->GetSize( PADSTACK::ALL_LAYERS ).x, mm( 1.2 ) );
    BOOST_CHECK_EQUAL( m_pad->GetSize( PADSTACK::ALL_LAYERS ).y, mm( 1.2 ) );

    // Slots and oblong pads have no single drill or diameter
    m_pad->SetSize( PADSTACK::ALL_LAYERS, VECTOR2I( mm( 1 ), mm( 2 ) ) );
    m_pad->SetDrillShape( PAD_DRILL_SHAPE::OBLONG );
    BOOST_CHECK_EQUAL( Apply( wxT( "drill" ), mm( 0.4 ), { m_pad } ).m_NotApplicable, 1 );
    BOOST_CHECK_EQUAL( Apply( wxT( "diameter" ), mm( 1.4 ), { m_pad } ).m_NotApplicable, 1 );
}


BOOST_AUTO_TEST_CASE( InvalidValuesAreRefused )
{
    for( const CHANGE_VALUE& value : { CHANGE_VALUE( 0LL ), CHANGE_VALUE( -5LL ), CHANGE_VALUE( true ),
                                       CHANGE_VALUE( wxString( wxT( "x" ) ) ), CHANGE_VALUE() } )
    {
        CHANGE_RESULT result = Apply( wxT( "width" ), value, { m_track } );
        BOOST_CHECK_EQUAL( result.m_Invalid, 1 );
        BOOST_CHECK( !result.m_Message.IsEmpty() );
    }

    BOOST_CHECK_EQUAL( m_track->GetWidth(), mm( 0.2 ) );

    // Tracks only exist on copper, footprints only on the outside
    BOOST_CHECK_EQUAL( Apply( wxT( "layer" ), (long long) F_SilkS, { m_track } ).m_Invalid, 1 );
    BOOST_CHECK_EQUAL( Apply( wxT( "layer" ), (long long) F_SilkS, { m_footprint } ).m_Invalid, 1 );
    BOOST_CHECK_EQUAL( m_track->GetLayer(), F_Cu );
}


BOOST_AUTO_TEST_CASE( LayerAndNet )
{
    CHANGE_RESULT result = Apply( wxT( "layer" ), (long long) B_Cu, { m_track, m_zone, m_text, m_footprint } );

    BOOST_CHECK_EQUAL( result.m_Changed, 4 );
    BOOST_CHECK_EQUAL( m_track->GetLayer(), B_Cu );
    BOOST_CHECK( m_zone->GetLayerSet() == LSET( { B_Cu } ) );
    BOOST_CHECK_EQUAL( m_text->GetLayer(), B_Cu );
    BOOST_CHECK( m_footprint->IsFlipped() );
    BOOST_CHECK_EQUAL( m_footprintText->GetLayer(), B_SilkS );

    BOOST_CHECK_EQUAL( Apply( wxT( "net" ), 2LL, { m_track, m_via, m_zone, m_text } ).m_Changed, 3 );
    BOOST_CHECK_EQUAL( m_track->GetNetCode(), 2 );
    BOOST_CHECK_EQUAL( m_via->GetNetCode(), 2 );
    BOOST_CHECK_EQUAL( m_zone->GetNetCode(), 2 );

    // Zones without copper do not have a net
    Apply( wxT( "layer" ), (long long) F_SilkS, { m_zone } );
    BOOST_CHECK_EQUAL( m_zone->GetNetCode(), 0 );
}


BOOST_AUTO_TEST_CASE( TextParameters )
{
    PCB_FIELD*               reference = &m_footprint->Reference();
    std::vector<BOARD_ITEM*> texts = { m_text, m_footprintText, reference, m_dimension };

    BOOST_CHECK_EQUAL( Apply( wxT( "size" ), mm( 2 ), texts ).m_Changed, 4 );
    BOOST_CHECK( m_text->GetTextSize() == VECTOR2I( mm( 2 ), mm( 2 ) ) );
    BOOST_CHECK( m_footprintText->GetTextSize() == VECTOR2I( mm( 2 ), mm( 2 ) ) );
    BOOST_CHECK( reference->GetTextSize() == VECTOR2I( mm( 2 ), mm( 2 ) ) );
    BOOST_CHECK( m_dimension->GetTextSize() == VECTOR2I( mm( 2 ), mm( 2 ) ) );

    BOOST_CHECK_EQUAL( Apply( wxT( "ratio" ), 15LL, texts ).m_Changed, 4 );
    BOOST_CHECK_EQUAL( m_text->GetTextThickness(), mm( 0.3 ) );
    BOOST_CHECK_EQUAL( Apply( wxT( "ratio" ), 0LL, { m_text } ).m_Invalid, 1 );

    BOOST_CHECK_EQUAL( Apply( wxT( "italic" ), true, texts ).m_Changed, 4 );
    BOOST_CHECK( m_footprintText->IsItalic() );

    // Reference designators must stay unique
    BOOST_CHECK_EQUAL( Apply( wxT( "text" ), wxString( wxT( "new" ) ), { m_text, reference } ).m_Changed, 1 );
    BOOST_CHECK_EQUAL( m_text->GetText(), wxString( wxT( "new" ) ) );
    BOOST_CHECK_EQUAL( m_footprint->GetReference(), wxString( wxT( "R1" ) ) );
}


BOOST_AUTO_TEST_CASE( OptionalOverrideCanBeRemoved )
{
    BOOST_CHECK_EQUAL( Apply( wxT( "clearance" ), mm( 0.3 ), { m_pad, m_footprint, m_zone } ).m_Changed, 3 );
    BOOST_CHECK( m_pad->GetLocalClearance() == std::optional<int>( mm( 0.3 ) ) );

    BOOST_CHECK_EQUAL( Apply( wxT( "clearance" ), std::monostate(), { m_pad, m_footprint } ).m_Changed, 2 );
    BOOST_CHECK( !m_pad->GetLocalClearance().has_value() );
    BOOST_CHECK( !m_footprint->GetLocalClearance().has_value() );
}


BOOST_AUTO_TEST_CASE( FootprintFields )
{
    const wxString id = wxT( "footprint/field:Value" );

    BOOST_CHECK_EQUAL( Apply( id, wxString( wxT( "22k" ) ), { m_footprint, m_track } ).m_Changed, 1 );
    BOOST_CHECK_EQUAL( m_footprint->GetValue(), wxString( wxT( "22k" ) ) );

    // With an active variant only the variant changes
    m_board.AddVariant( wxT( "V1" ) );
    m_board.SetCurrentVariant( wxT( "V1" ) );

    BOOST_CHECK_EQUAL( Apply( id, wxString( wxT( "47k" ) ), { m_footprint } ).m_Changed, 1 );
    BOOST_CHECK_EQUAL( Apply( wxT( "footprint/Do not Populate" ), true, { m_footprint } ).m_Changed, 1 );
    BOOST_CHECK_EQUAL( m_footprint->GetValue(), wxString( wxT( "22k" ) ) );
    BOOST_CHECK_EQUAL( m_footprint->GetFieldValueForVariant( wxT( "V1" ), wxT( "Value" ) ),
                       wxString( wxT( "47k" ) ) );
    BOOST_CHECK( !m_footprint->IsDNP() );
    BOOST_CHECK( m_footprint->GetDNPForVariant( wxT( "V1" ) ) );
    BOOST_CHECK_EQUAL( Apply( id, wxString( wxT( "47k" ) ), { m_footprint } ).m_Unchanged, 1 );
}


BOOST_AUTO_TEST_CASE( LockedItemsAreSkipped )
{
    m_track->SetLocked( true );
    m_footprint->SetLocked( true );

    CHANGE_RESULT result = Apply( wxT( "width" ), mm( 0.5 ), { m_track, m_shape } );
    BOOST_CHECK_EQUAL( result.m_Locked, 1 );
    BOOST_CHECK_EQUAL( result.m_Changed, 1 );
    BOOST_CHECK_EQUAL( m_track->GetWidth(), mm( 0.2 ) );

    // The lock of a footprint includes its pads and texts
    BOOST_CHECK_EQUAL( Apply( wxT( "drill" ), mm( 0.5 ), { m_pad } ).m_Locked, 1 );
    BOOST_CHECK_EQUAL( Apply( wxT( "size" ), mm( 3 ), { m_footprintText } ).m_Locked, 1 );

    BOOST_CHECK_EQUAL( Apply( wxT( "width" ), mm( 0.5 ), { m_track }, true ).m_Changed, 1 );

    // Unlocking has to work of course
    BOOST_CHECK_EQUAL( Apply( wxT( "locked" ), false, { m_track, m_footprint } ).m_Changed, 2 );
    BOOST_CHECK( !m_track->IsLocked() );
}


BOOST_AUTO_TEST_CASE( CommitContents )
{
    m_manager.SetEnvironment( &m_board, &m_view, nullptr, nullptr, nullptr );
    m_manager.RegisterTool( new PCB_SELECTION_TOOL );

    BOARD_COMMIT            commit( &m_manager, true, false );
    PROPERTY_COMMIT_HANDLER handler( &commit );

    // Nothing to undo if nothing changes
    m_params->Apply( commit, Param( wxT( "width" ) ), mm( 0.2 ), { m_track } );
    m_params->Apply( commit, Param( wxT( "width" ) ), mm( 0.2 ), { m_via } );
    BOOST_CHECK( commit.Empty() );

    m_params->Apply( commit, Param( wxT( "width" ) ), mm( 0.7 ), { m_track } );
    m_params->Apply( commit, Param( wxT( "size" ) ), mm( 3 ), { m_footprintText, m_text } );
    BOOST_CHECK( commit.GetStatus( m_track ) == CHT_MODIFY );
    BOOST_CHECK( commit.GetStatus( m_text ) == CHT_MODIFY );
    BOOST_CHECK( commit.GetStatus( m_footprint ) == CHT_MODIFY );
    BOOST_CHECK( commit.GetStatus( m_via ) != CHT_MODIFY );

    const VECTOR2I changed = m_text->GetTextSize();
    commit.Revert();

    BOOST_CHECK( changed == VECTOR2I( mm( 3 ), mm( 3 ) ) );
    BOOST_CHECK_EQUAL( m_track->GetWidth(), mm( 0.2 ) );
    BOOST_CHECK( m_text->GetTextSize() != changed );

    // Reverting a footprint replaces its children
    m_footprintText = static_cast<PCB_TEXT*>( m_footprint->GraphicalItems().front() );
    BOOST_CHECK( m_footprintText->GetTextSize() != changed );
}


BOOST_AUTO_TEST_CASE( ExpandContainers )
{
    PCB_GROUP* group = new PCB_GROUP( &m_board );
    group->AddItem( m_track );
    group->AddItem( m_shape );
    m_board.Add( group );

    const CHANGE_PARAMETER&  width = Param( wxT( "width" ) );
    std::vector<BOARD_ITEM*> items = m_params->Expand( width, mm( 1 ), { group, m_track } );
    BOOST_CHECK_EQUAL( items.size(), 2u );

    // Texts are part of the footprint, pads have to be clicked
    items = m_params->Expand( Param( wxT( "size" ) ), mm( 1 ), { m_footprint } );
    BOOST_CHECK( alg::contains( items, static_cast<BOARD_ITEM*>( m_footprintText ) ) );

    items = m_params->Expand( Param( wxT( "drill" ) ), mm( 1 ), { m_footprint } );
    BOOST_CHECK( !alg::contains( items, static_cast<BOARD_ITEM*>( m_pad ) ) );

    // Moving a footprint to the back takes its texts along; the silkscreen is for texts only
    const CHANGE_PARAMETER& layer = Param( wxT( "layer" ) );
    items = m_params->Expand( layer, (long long) B_Cu, { m_footprint, m_footprintText } );
    BOOST_REQUIRE_EQUAL( items.size(), 1u );
    BOOST_CHECK( items[0] == m_footprint );

    items = m_params->Expand( layer, (long long) B_SilkS, { m_footprint, m_footprintText } );
    BOOST_CHECK( alg::contains( items, static_cast<BOARD_ITEM*>( m_footprintText ) ) );
    BOOST_CHECK( !alg::contains( items, static_cast<BOARD_ITEM*>( m_footprint ) ) );
}


BOOST_AUTO_TEST_CASE( TableCells )
{
    PCB_TABLE* table = new PCB_TABLE( &m_board, mm( 0.1 ) );
    table->SetColCount( 1 );
    PCB_TABLECELL* cell = new PCB_TABLECELL( table );
    table->AddCell( cell );
    m_board.Add( table );

    BOARD_COMMIT commit( m_tool );
    m_params->Apply( commit, Param( wxT( "text" ) ), wxString( wxT( "cell" ) ), { cell } );
    BOOST_CHECK_EQUAL( cell->GetText(), wxString( wxT( "cell" ) ) );
    BOOST_CHECK( commit.GetStatus( table ) == CHT_MODIFY );
    commit.Push( wxT( "Change" ) );

    table->SetLocked( true );
    BOOST_CHECK_EQUAL( Apply( wxT( "bold" ), true, { cell } ).m_Locked, 1 );
}


BOOST_AUTO_TEST_CASE( UnitConversion )
{
    const CHANGE_PARAMETER& width = Param( wxT( "width" ) );
    wxString                error;

    BOOST_CHECK( m_params->Parse( width, wxT( "0.25" ) ) == CHANGE_VALUE( mm( 0.25 ) ) );
    BOOST_CHECK( m_params->Parse( width, wxT( "10mil" ) ) == CHANGE_VALUE( mm( 0.254 ) ) );
    BOOST_CHECK( m_params->Parse( width, wxT( " 1 mm " ) ) == CHANGE_VALUE( mm( 1 ) ) );
    BOOST_CHECK( !m_params->Parse( width, wxT( "abc" ), &error ) );
    BOOST_CHECK( !error.IsEmpty() );
    BOOST_CHECK( !m_params->Parse( width, wxT( "" ) ) );
    BOOST_CHECK( !m_params->Parse( width, wxT( "99999999" ) ) );

    m_units.SetUserUnits( EDA_UNITS::MILS );
    BOOST_CHECK( m_params->Parse( width, wxT( "10" ) ) == CHANGE_VALUE( mm( 0.254 ) ) );
    BOOST_CHECK_EQUAL( m_params->Format( width, mm( 0.254 ) ), wxString( wxT( "10 mils" ) ) );
    m_units.SetUserUnits( EDA_UNITS::MM );

    // Nothing entered removes an override
    BOOST_CHECK( m_params->Parse( Param( wxT( "clearance" ) ), wxT( "" ) )
                 == CHANGE_VALUE( std::monostate() ) );

    BOOST_CHECK( m_params->Parse( Param( wxT( "angle" ) ), wxT( "45" ) ) == CHANGE_VALUE( 45.0 ) );
    BOOST_CHECK( m_params->Parse( Param( wxT( "ratio" ) ), wxT( "12%" ) ) == CHANGE_VALUE( 12LL ) );
    BOOST_CHECK( m_params->Parse( Param( wxT( "rank" ) ), wxT( "3" ) ) == CHANGE_VALUE( 3LL ) );
    BOOST_CHECK( !m_params->Parse( Param( wxT( "rank" ) ), wxT( "3.5" ) ) );

    // Some angles are stored in tenths of a degree
    Apply( wxT( "angle" ), 45.0, { m_footprint, m_text } );
    BOOST_CHECK_CLOSE( m_footprint->GetOrientation().AsDegrees(), 45.0, 1e-6 );
    BOOST_CHECK_CLOSE( m_text->GetTextAngle().AsDegrees(), 45.0, 1e-6 );
}


BOOST_AUTO_TEST_CASE( NetClasses )
{
    std::shared_ptr<NET_SETTINGS> settings = m_board.GetDesignSettings().m_NetSettings;

    for( const wxString& name : { wxString( wxT( "Power" ) ), wxString( wxT( "Fast" ) ) } )
    {
        std::shared_ptr<NETCLASS> netclass = std::make_shared<NETCLASS>( name );
        settings->SetNetclass( name, netclass );
    }

    settings->SetNetclassPatternAssignment( wxT( "V*" ), wxT( "Fast" ) );

    auto countFor =
            [&]( const wxString& aPattern )
            {
                int count = 0;

                for( const auto& [matcher, netclass] : settings->GetNetclassPatternAssignments() )
                    count += matcher->GetPattern() == aPattern;

                return count;
            };

    BOOST_CHECK_EQUAL( m_params->Values( Param( wxT( "netclass" ) ) ).size(), 3u );

    // Net classes are not in the commit, so do not use the helper
    auto apply =
            [&]( const wxString& aName, const std::vector<BOARD_ITEM*>& aItems )
            {
                BOARD_COMMIT  commit( m_tool );
                CHANGE_RESULT result = m_params->Apply( commit, Param( wxT( "netclass" ) ), aName, aItems );
                BOOST_CHECK( commit.Empty() );
                return result;
            };

    // Two items on the same net are one assignment
    BOOST_CHECK_EQUAL( apply( wxT( "Power" ), { m_track, m_via, m_text } ).m_Changed, 1 );
    BOOST_CHECK( settings->GetEffectiveNetClass( wxT( "GND" ) )->ContainsNetclassWithName( wxT( "Power" ) ) );
    BOOST_CHECK_EQUAL( apply( wxT( "Power" ), { m_pad } ).m_Unchanged, 1 );

    apply( wxT( "Fast" ), { m_zone } );
    BOOST_CHECK_EQUAL( countFor( wxT( "GND" ) ), 1 );
    BOOST_CHECK( !settings->GetEffectiveNetClass( wxT( "GND" ) )->ContainsNetclassWithName( wxT( "Power" ) ) );

    apply( NETCLASS::Default, { m_zone } );
    BOOST_CHECK_EQUAL( countFor( wxT( "GND" ) ), 0 );
    BOOST_CHECK_EQUAL( countFor( wxT( "V*" ) ), 1 );

    BOOST_CHECK_EQUAL( apply( wxT( "Nonexistent" ), { m_track } ).m_Invalid, 1 );
}


BOOST_AUTO_TEST_SUITE_END()


struct CHANGE_FORM_FIXTURE : public CHANGE_FIXTURE
{
    CHANGE_FORM_FIXTURE() :
            m_form( &m_board, &m_units, m_entries )
    {
    }

    const CHANGE_ROW& Row( const wxString& aKey ) const
    {
        for( const CHANGE_TAB& tab : m_form.Tabs() )
        {
            if( const CHANGE_ROW* row = tab.Find( aKey ) )
                return *row;
        }

        BOOST_REQUIRE_MESSAGE( false, "No row " << aKey );
        return m_form.Tabs().front().m_Sections.front().m_Rows.front();
    }

    void Set( const wxString& aKey, const CHANGE_VALUE& aValue ) { m_form.SetValue( Row( aKey ), aValue ); }

    CHANGE_RESULT Click( const std::vector<BOARD_ITEM*>& aItems, bool aOverrideLocks = false )
    {
        BOARD_COMMIT            commit( m_tool );
        PROPERTY_COMMIT_HANDLER handler( &commit );
        CHANGE_RESULT           result = m_form.Apply( commit, aItems, aOverrideLocks );

        BOOST_CHECK_EQUAL( commit.Empty(), result.m_Changed == 0 );

        if( !commit.Empty() )
            commit.Push( wxT( "Change" ) );

        return result;
    }

    CHANGE_ENTRIES m_entries;
    CHANGE_FORM    m_form;
};


BOOST_FIXTURE_TEST_SUITE( ChangeForm, CHANGE_FORM_FIXTURE )


// Whatever the parameters can do for an item must be on the tab a click on that item uses
BOOST_AUTO_TEST_CASE( EveryParameterIsOnTheTabOfItsItems )
{
    const CHANGE_PARAMETERS& params = m_form.Parameters();
    int                      checked = 0;

    for( const CHANGE_FAMILY& family : CHANGE_PARAMETERS::Families() )
    {
        for( const auto& item : CHANGE_PARAMETERS::Prototypes( family.m_Key, &m_board ) )
        {
            const CHANGE_TAB* tab = m_form.TabFor( item->Type() );

            BOOST_REQUIRE_MESSAGE( tab, "No tab for " << family.m_Key );

            for( const std::vector<CHANGE_PARAMETER>* list : { &params.Shared(), &params.Specific() } )
            {
                for( const CHANGE_PARAMETER& param : *list )
                {
                    if( !params.Applies( param, item.get() ) )
                        continue;

                    bool found = false;

                    for( const CHANGE_SECTION& section : tab->m_Sections )
                    {
                        for( const CHANGE_ROW& row : section.m_Rows )
                        {
                            for( const CHANGE_PARAMETER* candidate : row.m_Params )
                                found |= candidate->m_Id == param.m_Id;
                        }
                    }

                    checked++;
                    BOOST_CHECK_MESSAGE( found, param.m_Id << " is missing on tab " << tab->m_Key );
                }
            }
        }
    }

    BOOST_CHECK_GT( checked, 300 );

    std::set<wxString> keys;

    for( const CHANGE_TAB& tab : m_form.Tabs() )
    {
        for( const CHANGE_SECTION& section : tab.m_Sections )
        {
            for( const CHANGE_ROW& row : section.m_Rows )
            {
                BOOST_CHECK_MESSAGE( keys.insert( row.m_Key ).second, "Twice: " << row.m_Key );
                BOOST_CHECK( !row.m_Label.IsEmpty() );
                BOOST_TEST_MESSAGE( tab.m_Label << " | " << section.m_Title << " | " << row.m_Label << " | "
                                                << row.m_Key << " x" << row.m_Params.size() );
            }
        }
    }
}


BOOST_AUTO_TEST_CASE( CommonParametersComeFirst )
{
    for( const wxString& key :
         { wxString( wxT( "track:width" ) ), wxString( wxT( "track:layer" ) ), wxString( wxT( "via:diameter" ) ),
           wxString( wxT( "via:drill" ) ), wxString( wxT( "via:via/Via Type" ) ), wxString( wxT( "via:stop" ) ),
           wxString( wxT( "footprint:footprint/field:Value" ) ), wxString( wxT( "footprint:footprint/reference" ) ),
           wxString( wxT( "footprint:layer" ) ), wxString( wxT( "footprint:angle" ) ),
           wxString( wxT( "footprint:locked" ) ), wxString( wxT( "text:size" ) ), wxString( wxT( "text:thickness" ) ),
           wxString( wxT( "text:font" ) ), wxString( wxT( "text:layer" ) ), wxString( wxT( "text:halign" ) ),
           wxString( wxT( "text:footprint/field:Value" ) ), wxString( wxT( "text:footprint/reference" ) ) } )
    {
        const CHANGE_TAB* tab = m_form.FindTab( key.BeforeFirst( ':' ) );
        bool              found = false;

        BOOST_REQUIRE( tab );

        for( const CHANGE_ROW& row : tab->m_Sections.front().m_Rows )
            found |= row.m_Key == key;

        BOOST_CHECK_MESSAGE( found && tab->m_Sections.front().m_Title.IsEmpty(), "Not in front: " << key );
    }

    // Nothing but the two sides for a footprint, nothing but copper for a track
    BOOST_CHECK_EQUAL( m_form.Parameters().Values( Row( wxT( "footprint:layer" ) ).Param() ).size(), 2u );
    BOOST_CHECK_EQUAL( m_form.Parameters().Values( Row( wxT( "track:layer" ) ).Param() ).size(), 4u );
    BOOST_CHECK_GT( m_form.Parameters().Values( Row( wxT( "text:layer" ) ).Param() ).size(), 10u );
}


BOOST_AUTO_TEST_CASE( TicksAndText )
{
    const CHANGE_TAB& track = *m_form.FindTab( wxT( "track" ) );
    const CHANGE_ROW& width = Row( wxT( "track:width" ) );
    wxString          error;

    BOOST_CHECK_EQUAL( m_form.TickedCount( track ), 0 );
    BOOST_CHECK( !m_form.Fits( m_track ) );

    // Choosing a value ticks, unticking keeps the value
    m_form.SetText( width, wxT( "0.5" ) );
    BOOST_CHECK_EQUAL( m_form.TickedCount( track ), 1 );
    BOOST_CHECK( m_form.Entry( width ).m_Value == std::optional<CHANGE_VALUE>( mm( 0.5 ) ) );
    BOOST_CHECK( m_form.Fits( m_track ) );
    m_form.UntickAll( track );
    BOOST_CHECK( m_form.Assignments( track ).empty() );
    m_form.SetTicked( width, true );
    BOOST_CHECK_EQUAL( m_form.Assignments( track ).size(), 1u );

    // Nonsense is refused with the name of the field, and changes nothing at all
    Set( wxT( "track:layer" ), (long long) B_Cu );
    m_form.SetText( width, wxT( "abc" ) );
    BOOST_CHECK( m_form.Assignments( track, &error ).empty() );
    BOOST_CHECK( error.StartsWith( wxT( "Width" ) ) );
    BOOST_CHECK_EQUAL( Click( { m_track } ).m_Invalid, 1 );
    BOOST_CHECK_EQUAL( m_track->GetLayer(), F_Cu );

    // A tick without a value
    m_form.UntickAll( track );
    m_form.SetTicked( Row( wxT( "track:net" ) ), true );
    BOOST_CHECK_EQUAL( Click( { m_track } ).m_Invalid, 1 );
}


BOOST_AUTO_TEST_CASE( SeveralValuesAtOnce )
{
    Set( wxT( "track:width" ), mm( 0.5 ) );
    Set( wxT( "track:layer" ), (long long) B_Cu );
    Set( wxT( "track:net" ), 2LL );

    BOOST_CHECK_EQUAL( Click( { m_track } ).m_Changed, 1 );
    BOOST_CHECK_EQUAL( m_track->GetWidth(), mm( 0.5 ) );
    BOOST_CHECK_EQUAL( m_track->GetLayer(), B_Cu );
    BOOST_CHECK_EQUAL( m_track->GetNetCode(), 2 );
    BOOST_CHECK_EQUAL( Click( { m_track } ).m_Unchanged, 1 );

    // The tab of the via has no ticks
    BOOST_CHECK( m_form.Target( m_via ) == nullptr );
    BOOST_CHECK( m_form.Refusal( m_via ).Contains( wxT( "Via" ) ) );
    BOOST_CHECK_EQUAL( Click( { m_via } ).m_NotApplicable, 1 );
    BOOST_CHECK_EQUAL( m_via->GetNetCode(), 1 );
}


BOOST_AUTO_TEST_CASE( ViaSizesAreJudgedTogether )
{
    auto set =
            [&]( double aDiameter, double aDrill )
            {
                Set( wxT( "via:diameter" ), mm( aDiameter ) );
                Set( wxT( "via:drill" ), mm( aDrill ) );
            };

    // From 0.8/0.4: both ways, where one of both values is impossible with the other old one
    set( 0.35, 0.2 );
    BOOST_CHECK_EQUAL( Click( { m_via } ).m_Changed, 1 );
    set( 1.2, 0.9 );
    BOOST_CHECK_EQUAL( Click( { m_via } ).m_Changed, 1 );
    BOOST_CHECK_EQUAL( m_via->GetWidth( F_Cu ), mm( 1.2 ) );
    BOOST_CHECK_EQUAL( m_via->GetDrillValue(), mm( 0.9 ) );

    // All or nothing, also for the values which are fine by themselves
    set( 0.5, 0.6 );
    Set( wxT( "via:net" ), 2LL );
    CHANGE_RESULT result = Click( { m_via } );
    BOOST_CHECK_EQUAL( result.m_Invalid, 1 );
    BOOST_CHECK( !result.m_Message.IsEmpty() );
    BOOST_CHECK_EQUAL( m_via->GetWidth( F_Cu ), mm( 1.2 ) );
    BOOST_CHECK_EQUAL( m_via->GetDrillValue(), mm( 0.9 ) );
    BOOST_CHECK_EQUAL( m_via->GetNetCode(), 1 );
}


BOOST_AUTO_TEST_CASE( HoleHasToFitThePad )
{
    Set( wxT( "pad:drill" ), mm( 2 ) );
    BOOST_CHECK_EQUAL( Click( { m_pad } ).m_Invalid, 1 );
    BOOST_CHECK_EQUAL( m_pad->GetDrillSize().x, mm( 0.8 ) );

    Set( wxT( "pad:diameter" ), mm( 3 ) );
    BOOST_CHECK_EQUAL( Click( { m_pad } ).m_Changed, 1 );
    BOOST_CHECK_EQUAL( m_pad->GetDrillSize().y, mm( 2 ) );
}


BOOST_AUTO_TEST_CASE( ValuesThatMakeOthersPossible )
{
    // A rectangular pad has no corner radius until it is rounded
    Set( wxT( "pad:shape" ), static_cast<long long>( PAD_SHAPE::ROUNDRECT ) );
    Set( wxT( "pad:pad/Corner Radius Ratio" ), 0.1 );
    m_pad->SetShape( PADSTACK::ALL_LAYERS, PAD_SHAPE::RECTANGLE );

    CHANGE_RESULT result = Click( { m_pad } );
    BOOST_CHECK_EQUAL( result.m_Changed, 1 );
    BOOST_CHECK( result.m_Skipped.empty() );
    BOOST_CHECK_CLOSE( m_pad->GetRoundRectRadiusRatio( PADSTACK::ALL_LAYERS ), 0.1, 1e-6 );

    // Unlock and change in one go, and the other way around
    m_track->SetLocked( true );
    Set( wxT( "track:width" ), mm( 0.6 ) );
    BOOST_CHECK_EQUAL( Click( { m_track } ).m_Locked, 1 );
    BOOST_CHECK_EQUAL( m_track->GetWidth(), mm( 0.2 ) );
    Set( wxT( "track:locked" ), false );
    BOOST_CHECK_EQUAL( Click( { m_track } ).m_Changed, 1 );
    BOOST_CHECK_EQUAL( m_track->GetWidth(), mm( 0.6 ) );
    BOOST_CHECK( !m_track->IsLocked() );

    Set( wxT( "track:locked" ), true );
    Set( wxT( "track:width" ), mm( 0.7 ) );
    BOOST_CHECK_EQUAL( Click( { m_track } ).m_Changed, 1 );
    BOOST_CHECK_EQUAL( m_track->GetWidth(), mm( 0.7 ) );
    BOOST_CHECK( m_track->IsLocked() );
}


BOOST_AUTO_TEST_CASE( MissingParametersAreSkipped )
{
    // A plain text has no visibility
    Set( wxT( "text:size" ), mm( 2 ) );
    Set( wxT( "text:visible" ), false );

    CHANGE_RESULT result = Click( { m_text } );
    BOOST_CHECK_EQUAL( result.m_Changed, 1 );
    BOOST_CHECK_EQUAL( result.m_Skipped.size(), 1u );
    BOOST_CHECK_EQUAL( m_text->GetTextHeight(), mm( 2 ) );

    result = Click( { &m_footprint->Reference() } );
    BOOST_CHECK( result.m_Skipped.empty() );
    BOOST_CHECK( !m_footprint->Reference().IsVisible() );
}


BOOST_AUTO_TEST_CASE( ReferenceDesignators )
{
    FOOTPRINT* other = new FOOTPRINT( &m_board );
    other->SetReference( wxT( "R2" ) );
    m_board.Add( other );

    Set( wxT( "footprint:footprint/reference" ), wxString( wxT( "R2" ) ) );
    BOOST_CHECK_EQUAL( Click( { m_footprint } ).m_Invalid, 1 );
    BOOST_CHECK_EQUAL( Click( { other } ).m_Unchanged, 1 );

    Set( wxT( "footprint:footprint/reference" ), wxString() );
    BOOST_CHECK_EQUAL( Click( { m_footprint } ).m_Invalid, 1 );

    Set( wxT( "footprint:footprint/reference" ), wxString( wxT( "R7" ) ) );
    BOOST_CHECK_EQUAL( Click( { m_footprint, other } ).m_Invalid, 2 );
    BOOST_CHECK_EQUAL( m_footprint->GetReference(), wxString( wxT( "R1" ) ) );

    // It is not part of a variant
    m_board.AddVariant( wxT( "V1" ) );
    m_board.SetCurrentVariant( wxT( "V1" ) );
    BOOST_CHECK_EQUAL( Click( { m_footprint } ).m_Changed, 1 );
    BOOST_CHECK_EQUAL( m_footprint->GetReference(), wxString( wxT( "R7" ) ) );
    m_board.SetCurrentVariant( wxEmptyString );

    // The same by clicking on the texts
    Set( wxT( "text:footprint/reference" ), wxString( wxT( "R2" ) ) );
    BOOST_CHECK_EQUAL( Click( { &m_footprint->Reference() } ).m_Invalid, 1 );
    Set( wxT( "text:footprint/reference" ), wxString( wxT( "R8" ) ) );
    BOOST_CHECK_EQUAL( Click( { &m_footprint->Reference() } ).m_Changed, 1 );
    BOOST_CHECK_EQUAL( m_footprint->GetReference(), wxString( wxT( "R8" ) ) );

    m_form.UntickAll( *m_form.FindTab( wxT( "text" ) ) );
    Set( wxT( "text:footprint/field:Value" ), wxString( wxT( "4k7" ) ) );
    BOOST_CHECK_EQUAL( Click( { &m_footprint->Reference() } ).m_NotApplicable, 1 );
    BOOST_CHECK_EQUAL( Click( { &m_footprint->Value() } ).m_Changed, 1 );
    BOOST_CHECK_EQUAL( m_footprint->GetValue(), wxString( wxT( "4k7" ) ) );
}


BOOST_AUTO_TEST_CASE( ClicksOnParts )
{
    Set( wxT( "footprint:footprint/field:Value" ), wxString( wxT( "22k" ) ) );

    // A pad stands for its footprint, as long as nothing is to be changed about pads
    BOOST_CHECK( m_form.Target( m_pad ) == m_footprint );
    BOOST_CHECK( m_form.Target( m_track ) == nullptr );
    Set( wxT( "pad:drill" ), mm( 0.5 ) );
    BOOST_CHECK( m_form.Target( m_pad ) == m_pad );

    // Selected footprints stand for their texts, but not for the contents of those
    m_form.UntickAll( *m_form.FindTab( wxT( "footprint" ) ) );
    Set( wxT( "text:size" ), mm( 2 ) );
    std::vector<BOARD_ITEM*> items = m_form.Expand( { m_footprint } );
    BOOST_CHECK( alg::contains( items, static_cast<BOARD_ITEM*>( m_footprintText ) ) );
    BOOST_CHECK( !alg::contains( items, static_cast<BOARD_ITEM*>( m_pad ) ) );
    Set( wxT( "text:text" ), wxString( wxT( "x" ) ) );
    items = m_form.Expand( { m_footprint } );
    BOOST_REQUIRE_EQUAL( items.size(), 1u );
    BOOST_CHECK( items[0] == m_footprint );

    // Members of a group
    PCB_GROUP* group = new PCB_GROUP( &m_board );
    group->AddItem( m_track );
    group->AddItem( m_shape );
    m_board.Add( group );
    Set( wxT( "track:width" ), mm( 1 ) );
    Set( wxT( "shape:width" ), mm( 2 ) );

    BOOST_CHECK_EQUAL( Click( m_form.Expand( { group } ) ).m_Changed, 2 );
    BOOST_CHECK_EQUAL( m_track->GetWidth(), mm( 1 ) );
    BOOST_CHECK_EQUAL( m_shape->GetWidth(), mm( 2 ) );
}


BOOST_AUTO_TEST_CASE( MixedSelectionIsOneCommit )
{
    m_manager.SetEnvironment( &m_board, &m_view, nullptr, nullptr, nullptr );
    m_manager.RegisterTool( new PCB_SELECTION_TOOL );

    Set( wxT( "track:width" ), mm( 1 ) );
    Set( wxT( "via:diameter" ), mm( 0.3 ) );    // Smaller than its hole
    Set( wxT( "text:size" ), mm( 3 ) );

    BOARD_COMMIT            commit( &m_manager, true, false );
    PROPERTY_COMMIT_HANDLER handler( &commit );
    CHANGE_RESULT           result = m_form.Apply( commit, { m_track, m_via, m_text, m_zone } );

    BOOST_CHECK_EQUAL( result.m_Changed, 2 );
    BOOST_CHECK_EQUAL( result.m_Invalid, 1 );
    BOOST_CHECK_EQUAL( result.m_NotApplicable, 1 );
    BOOST_CHECK( commit.GetStatus( m_track ) == CHT_MODIFY );
    BOOST_CHECK( commit.GetStatus( m_text ) == CHT_MODIFY );
    BOOST_CHECK( commit.GetStatus( m_via ) != CHT_MODIFY );

    commit.Revert();
    BOOST_CHECK_EQUAL( m_track->GetWidth(), mm( 0.2 ) );
}


BOOST_AUTO_TEST_CASE( NetClassTogetherWithTheNet )
{
    std::shared_ptr<NET_SETTINGS> settings = m_board.GetDesignSettings().m_NetSettings;
    std::shared_ptr<NETCLASS>     power = std::make_shared<NETCLASS>( wxT( "Power" ) );

    settings->SetNetclass( wxT( "Power" ), power );

    Set( wxT( "track:net" ), 2LL );
    Set( wxT( "track:netclass" ), wxString( wxT( "Power" ) ) );

    CHANGE_RESULT result = Click( { m_track } );
    BOOST_CHECK_EQUAL( result.m_Changed, 1 );
    BOOST_CHECK( result.m_ProjectChanged );
    BOOST_CHECK( settings->GetEffectiveNetClass( wxT( "VCC" ) )->ContainsNetclassWithName( wxT( "Power" ) ) );
    BOOST_CHECK( !settings->GetEffectiveNetClass( wxT( "GND" ) )->ContainsNetclassWithName( wxT( "Power" ) ) );
    BOOST_CHECK_EQUAL( Click( { m_track } ).m_Unchanged, 1 );
}


BOOST_AUTO_TEST_CASE( PredefinedSizes )
{
    BOARD_DESIGN_SETTINGS&    bds = m_board.GetDesignSettings();
    std::shared_ptr<NETCLASS> power = std::make_shared<NETCLASS>( wxT( "Power" ), false );
    wxString                  before = CHANGE_FORM::Signature( &m_board, &m_units );

    bds.m_NetSettings->GetDefaultNetclass()->SetTrackWidth( mm( 0.2 ) );
    bds.m_NetSettings->GetDefaultNetclass()->SetViaDiameter( mm( 0.6 ) );
    bds.m_NetSettings->GetDefaultNetclass()->SetViaDrill( mm( 0.3 ) );
    power->SetTrackWidth( mm( 1 ) );
    power->SetViaDiameter( mm( 1 ) );
    bds.m_NetSettings->SetNetclass( wxT( "Power" ), power );
    bds.m_TrackWidthList = { 0, static_cast<int>( mm( 0.5 ) ), static_cast<int>( mm( 0.2 ) ) };
    bds.m_ViasDimensionsList = { VIA_DIMENSION( 0, 0 ), VIA_DIMENSION( mm( 0.8 ), mm( 0.4 ) ) };

    std::vector<CHANGE_PREDEFINED_SIZE> widths = m_params->PredefinedTrackWidths();
    BOOST_REQUIRE_EQUAL( widths.size(), 3u );
    BOOST_CHECK_EQUAL( widths[0].m_Size, mm( 0.2 ) );
    BOOST_CHECK_EQUAL( widths[0].m_Source, wxString( wxT( "Default" ) ) );
    BOOST_CHECK_EQUAL( widths[1].m_Size, mm( 0.5 ) );
    BOOST_CHECK( widths[1].m_Source.IsEmpty() );
    BOOST_CHECK_EQUAL( widths[2].m_Source, wxString( wxT( "Power" ) ) );

    // The hole of the class comes from the default class
    std::vector<CHANGE_PREDEFINED_SIZE> vias = m_params->PredefinedViaSizes();
    BOOST_REQUIRE_EQUAL( vias.size(), 3u );
    BOOST_CHECK_EQUAL( vias[1].m_Drill, mm( 0.4 ) );
    BOOST_CHECK_EQUAL( vias[2].m_Size, mm( 1 ) );
    BOOST_CHECK_EQUAL( vias[2].m_Drill, mm( 0.3 ) );

    // The dialog notices
    BOOST_CHECK( CHANGE_FORM::Signature( &m_board, &m_units ) != before );
}


BOOST_AUTO_TEST_CASE( AnotherBoard )
{
    Set( wxT( "track:net" ), 1LL );
    Set( wxT( "track:layer" ), (long long) B_Cu );
    Set( wxT( "track:width" ), mm( 1 ) );

    // Nets are looked up by name, as their codes may change
    BOOST_CHECK( m_form.Entry( Row( wxT( "track:net" ) ) ).m_Value
                 == std::optional<CHANGE_VALUE>( wxString( wxT( "GND" ) ) ) );

    CHANGE_FORM::ForgetBoard( m_entries );
    BOOST_CHECK_EQUAL( m_form.TickedCount( *m_form.FindTab( wxT( "track" ) ) ), 0 );
    BOOST_CHECK( !m_form.Entry( Row( wxT( "track:net" ) ) ).m_Value );
    BOOST_CHECK( !m_form.Entry( Row( wxT( "track:layer" ) ) ).m_Value );
    BOOST_CHECK( m_form.Entry( Row( wxT( "track:width" ) ) ).m_Value );
}


// Trying values on a copy must work for every kind of item, and leave no traces
BOOST_AUTO_TEST_CASE( EveryRowOnEveryPrototype )
{
    int changed = 0;

    for( const CHANGE_FAMILY& family : CHANGE_PARAMETERS::Families() )
    {
        for( const auto& item : CHANGE_PARAMETERS::Prototypes( family.m_Key, &m_board ) )
        {
            const CHANGE_TAB* tab = m_form.TabFor( item->Type() );

            for( const CHANGE_SECTION& section : tab->m_Sections )
            {
                for( const CHANGE_ROW& row : section.m_Rows )
                {
                    const CHANGE_PARAMETER& param = row.Param();

                    if( param.m_Kind == CHANGE_KIND::NETCLASS || param.m_Kind == CHANGE_KIND::FONT )
                        continue;

                    auto values = m_form.Parameters().Values( param );

                    if( values.empty() )
                        continue;

                    m_form.UntickAll( *tab );
                    m_form.SetValue( row, values.back().second );

                    BOOST_TEST_CONTEXT( row.m_Key << " = " << values.back().first )
                    {
                        BOARD_COMMIT            commit( m_tool );
                        PROPERTY_COMMIT_HANDLER handler( &commit );
                        CHANGE_RESULT           result;

                        BOOST_REQUIRE_NO_THROW( result = m_form.Apply( commit, { item.get() } ) );
                        BOOST_CHECK_EQUAL( result.m_Changed + result.m_Unchanged + result.m_Invalid
                                                   + result.m_NotApplicable, 1 );
                        BOOST_CHECK_EQUAL( result.m_Changed == 0, commit.Empty() );
                        changed += result.m_Changed;
                    }
                }
            }
        }
    }

    BOOST_CHECK_GT( changed, 200 );
}


BOOST_AUTO_TEST_SUITE_END()

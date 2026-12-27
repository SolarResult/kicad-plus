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


#include "change_parameters.h"

#include <algorithm>
#include <climits>
#include <cmath>
#include <functional>
#include <set>
#include <tuple>

#include <base_units.h>
#include <board.h>
#include <board_design_settings.h>
#include <commit.h>
#include <eda_group.h>
#include <eda_text.h>
#include <eda_units.h>
#include <footprint.h>
#include <math/util.h>
#include <netclass.h>
#include <netinfo.h>
#include <pad.h>
#include <pcb_barcode.h>
#include <pcb_3d_body.h>
#include <pcb_dimension.h>
#include <pcb_drill_chart.h>
#include <pcb_drill_map.h>
#include <pcb_stackup_table.h>
#include <pcb_field.h>
#include <pcb_generator.h>
#include <pcb_group.h>
#include <pcb_point.h>
#include <pcb_reference_image.h>
#include <pcb_shape.h>
#include <pcb_table.h>
#include <pcb_tablecell.h>
#include <pcb_target.h>
#include <pcb_text.h>
#include <pcb_textbox.h>
#include <pcb_track.h>
#include <project/net_settings.h>
#include <properties/property.h>
#include <properties/property_mgr.h>
#include <string_utils.h>
#include <tool/edit_points.h>
#include <tools/generator_tool.h>
#include <units_provider.h>
#include <zone.h>

// Not self-contained
#include <generators/pcb_tuning_pattern.h>


using SPECIAL = CHANGE_PARAMETER::SPECIAL;


namespace
{

const std::vector<KICAD_T> TRACK_TYPES = { PCB_TRACE_T, PCB_ARC_T };

const std::vector<KICAD_T> DIMENSION_TYPES = { PCB_DIM_ALIGNED_T, PCB_DIM_ORTHOGONAL_T,
                                               PCB_DIM_RADIAL_T, PCB_DIM_CENTER_T,
                                               PCB_DIM_LEADER_T };

const std::vector<KICAD_T> TEXT_TYPES = { PCB_TEXT_T, PCB_FIELD_T, PCB_TEXTBOX_T, PCB_TABLECELL_T,
                                          PCB_DIM_ALIGNED_T, PCB_DIM_ORTHOGONAL_T, PCB_DIM_RADIAL_T,
                                          PCB_DIM_CENTER_T, PCB_DIM_LEADER_T };


/// Dimension settings which are in the dialog, but which the property system does not know.
struct DIMENSION_SETTING
{
    wxString                                        m_Name;
    std::vector<KICAD_T>                            m_Types;
    std::function<int( const PCB_DIMENSION_BASE* )> m_Get;
    std::function<void( PCB_DIMENSION_BASE*, int )> m_Set;
};


const std::vector<DIMENSION_SETTING>& dimensionSettings()
{
    static const std::vector<DIMENSION_SETTING> settings = {
        { _HKI( "Line Thickness" ), DIMENSION_TYPES,
          []( const PCB_DIMENSION_BASE* aDim ) { return aDim->GetLineThickness(); },
          []( PCB_DIMENSION_BASE* aDim, int aValue ) { aDim->SetLineThickness( aValue ); } },
        { _HKI( "Arrow Length" ),
          { PCB_DIM_ALIGNED_T, PCB_DIM_ORTHOGONAL_T, PCB_DIM_RADIAL_T, PCB_DIM_LEADER_T },
          []( const PCB_DIMENSION_BASE* aDim ) { return aDim->GetArrowLength(); },
          []( PCB_DIMENSION_BASE* aDim, int aValue ) { aDim->SetArrowLength( aValue ); } },
        { _HKI( "Extension Line Offset" ), { PCB_DIM_ALIGNED_T, PCB_DIM_ORTHOGONAL_T },
          []( const PCB_DIMENSION_BASE* aDim ) { return aDim->GetExtensionOffset(); },
          []( PCB_DIMENSION_BASE* aDim, int aValue ) { aDim->SetExtensionOffset( aValue ); } }
    };

    return settings;
}


const DIMENSION_SETTING* findDimensionSetting( KICAD_T aType, const wxString& aName )
{
    for( const DIMENSION_SETTING& setting : dimensionSettings() )
    {
        if( setting.m_Name == aName && alg::contains( setting.m_Types, aType ) )
            return &setting;
    }

    return nullptr;
}


bool isOptional( const PROPERTY_BASE* aProperty )
{
    return aProperty->TypeHash() == TYPE_HASH( std::optional<int> )
           || aProperty->TypeHash() == TYPE_HASH( std::optional<double> );
}


CHANGE_KIND kindOf( const PROPERTY_BASE* aProperty )
{
    const size_t type = aProperty->TypeHash();

    if( type == TYPE_HASH( bool ) )
        return CHANGE_KIND::BOOLEAN;

    if( type == TYPE_HASH( KIGFX::COLOR4D ) )
        return CHANGE_KIND::COLOR;

    if( type == TYPE_HASH( PCB_LAYER_ID ) )
        return CHANGE_KIND::LAYER;

    if( type == TYPE_HASH( EDA_ANGLE ) )
        return CHANGE_KIND::ANGLE;

    if( type == TYPE_HASH( wxString ) )
    {
        if( aProperty->Name() == wxT( "Font" ) )
            return CHANGE_KIND::FONT;

        return aProperty->HasChoices() ? CHANGE_KIND::STRING_ENUM : CHANGE_KIND::STRING;
    }

    switch( aProperty->Display() )
    {
    case PT_NET:        return CHANGE_KIND::NET;
    case PT_SIZE:
    case PT_COORD:      return CHANGE_KIND::DISTANCE;
    case PT_AREA:       return CHANGE_KIND::AREA;
    case PT_TIME:       return CHANGE_KIND::TIME;
    case PT_DEGREE:
    case PT_DECIDEGREE: return CHANGE_KIND::ANGLE;
    case PT_RATIO:      return CHANGE_KIND::RATIO;
    default:            break;
    }

    if( type == TYPE_HASH( double ) || type == TYPE_HASH( std::optional<double> ) )
    {
        // PCB_BARCODE does not declare its orientation as an angle
        return aProperty->Name() == wxT( "Orientation" ) ? CHANGE_KIND::ANGLE : CHANGE_KIND::DOUBLE;
    }

    if( type == TYPE_HASH( int ) || type == TYPE_HASH( unsigned ) || type == TYPE_HASH( long long )
        || type == TYPE_HASH( std::optional<int> ) )
    {
        return CHANGE_KIND::INTEGER;
    }

    return CHANGE_KIND::ENUM;
}


std::optional<double> asNumber( const CHANGE_VALUE& aValue )
{
    if( const long long* integer = std::get_if<long long>( &aValue ) )
        return static_cast<double>( *integer );

    if( const double* number = std::get_if<double>( &aValue ) )
        return *number;

    return std::nullopt;
}


std::optional<int> asInt( const PROPERTY_BASE* aProperty, const CHANGE_VALUE& aValue )
{
    std::optional<double> number = asNumber( aValue );

    if( !number )
        return std::nullopt;

    // Angles are stored in decidegrees by some integer properties
    if( aProperty->Display() == PT_DECIDEGREE )
        *number *= 10.0;

    if( !std::isfinite( *number ) || *number > INT_MAX || *number < INT_MIN )
        return std::nullopt;

    return static_cast<int>( std::lround( *number ) );
}


/// Convert a value to exactly the type the setter of the property wants.
std::optional<wxAny> toAny( const PROPERTY_BASE* aProperty, const CHANGE_VALUE& aValue )
{
    const size_t type = aProperty->TypeHash();
    const bool   noValue = std::holds_alternative<std::monostate>( aValue );

    if( type == TYPE_HASH( std::optional<int> ) )
    {
        std::optional<int> value;

        if( !noValue && !( value = asInt( aProperty, aValue ) ) )
            return std::nullopt;

        return wxAny( value );
    }

    if( type == TYPE_HASH( std::optional<double> ) )
    {
        std::optional<double> value;

        if( !noValue && !( value = asNumber( aValue ) ) )
            return std::nullopt;

        return wxAny( value );
    }

    if( noValue )
        return std::nullopt;

    if( type == TYPE_HASH( bool ) )
    {
        if( const bool* value = std::get_if<bool>( &aValue ) )
            return wxAny( *value );

        return std::nullopt;
    }

    if( type == TYPE_HASH( wxString ) )
    {
        if( const wxString* value = std::get_if<wxString>( &aValue ) )
            return wxAny( *value );

        return std::nullopt;
    }

    if( type == TYPE_HASH( KIGFX::COLOR4D ) )
    {
        if( const KIGFX::COLOR4D* value = std::get_if<KIGFX::COLOR4D>( &aValue ) )
            return wxAny( *value );

        return std::nullopt;
    }

    std::optional<double> number = asNumber( aValue );

    if( !number || !std::isfinite( *number ) )
        return std::nullopt;

    if( type == TYPE_HASH( double ) )
        return wxAny( *number );

    if( type == TYPE_HASH( EDA_ANGLE ) )
        return wxAny( EDA_ANGLE( *number, DEGREES_T ) );

    if( type == TYPE_HASH( long long ) )
        return wxAny( static_cast<long long>( std::llround( *number ) ) );

    std::optional<int> integer = asInt( aProperty, aValue );

    if( !integer )
        return std::nullopt;

    if( type == TYPE_HASH( unsigned ) )
    {
        if( *integer < 0 )
            return std::nullopt;

        return wxAny( static_cast<unsigned>( *integer ) );
    }

    // Integers proper, and enums: PROPERTY_ENUM accepts their integer value
    return wxAny( *integer );
}


template <typename T>
bool sameAs( const wxAny& aFirst, const wxAny& aSecond )
{
    T first;
    T second;

    return aFirst.GetAs( &first ) && aSecond.GetAs( &second ) && first == second;
}


bool sameValue( const PROPERTY_BASE* aProperty, const wxAny& aFirst, const wxAny& aSecond )
{
    const size_t type = aProperty->TypeHash();

    if( type == TYPE_HASH( bool ) )
        return sameAs<bool>( aFirst, aSecond );
    else if( type == TYPE_HASH( wxString ) )
        return sameAs<wxString>( aFirst, aSecond );
    else if( type == TYPE_HASH( double ) )
        return sameAs<double>( aFirst, aSecond );
    else if( type == TYPE_HASH( long long ) )
        return sameAs<long long>( aFirst, aSecond );
    else if( type == TYPE_HASH( unsigned ) )
        return sameAs<unsigned>( aFirst, aSecond );
    else if( type == TYPE_HASH( EDA_ANGLE ) )
        return sameAs<EDA_ANGLE>( aFirst, aSecond );
    else if( type == TYPE_HASH( KIGFX::COLOR4D ) )
        return sameAs<KIGFX::COLOR4D>( aFirst, aSecond );
    else if( type == TYPE_HASH( std::optional<int> ) )
        return sameAs<std::optional<int>>( aFirst, aSecond );
    else if( type == TYPE_HASH( std::optional<double> ) )
        return sameAs<std::optional<double>>( aFirst, aSecond );
    else
        return sameAs<int>( aFirst, aSecond );
}


/// Property lookup by name alone; the first match for a type may not be the one in use.
PROPERTY_BASE* findProperty( BOARD_ITEM* aItem, const wxString& aName, bool aCheckState = true )
{
    PROPERTY_MANAGER& propMgr = PROPERTY_MANAGER::Instance();
    const TYPE_ID     type = TYPE_HASH( *aItem );

    for( PROPERTY_BASE* property : propMgr.GetProperties( type ) )
    {
        if( property->Name() != aName )
            continue;

        if( !aCheckState
            || ( propMgr.IsAvailableFor( type, property, aItem )
                 && propMgr.IsWriteableFor( type, property, aItem ) ) )
        {
            return property;
        }
    }

    return nullptr;
}


/// The footprint attributes which can be overridden by the current design variant.
bool isVariantAttribute( const wxString& aName )
{
    return aName == wxT( "Do not Populate" ) || aName == wxT( "Exclude From Bill of Materials" )
           || aName == wxT( "Exclude From Position Files" );
}


wxString currentVariant( const BOARD_ITEM* aItem )
{
    return aItem->GetBoard() ? aItem->GetBoard()->GetCurrentVariant() : wxString();
}


/// Lengths for which zero is not a usable value.
bool mustBePositive( const wxString& aName )
{
    static const std::set<wxString> names = {
        wxT( "Width" ),       wxT( "Height" ),      wxT( "Diameter" ),    wxT( "Hole" ),
        wxT( "Size X" ),      wxT( "Size Y" ),      wxT( "Hole Size X" ), wxT( "Hole Size Y" ),
        wxT( "Size" ),        wxT( "Text Size" ),   wxT( "Radius" ),      wxT( "Column Width" ),
        wxT( "Row Height" ),  wxT( "Scale" ),       wxT( "Thickness" )
    };

    return names.contains( aName );
}


bool mayBeNegative( const wxString& aName )
{
    return aName.Contains( wxT( "Margin Override" ) ) || aName.Contains( wxT( "Margin Ratio" ) )
           || aName.Contains( wxT( "Offset" ) ) || aName.Contains( wxT( "Skew" ) )
           || aName == wxT( "Crossbar Height" );
}


bool isCopperOnly( KICAD_T aType )
{
    return aType == PCB_TRACE_T || aType == PCB_ARC_T || aType == PCB_VIA_T || aType == PCB_PAD_T
           || aType == PCB_GENERATOR_T;
}

} // namespace


/// One elementary modification of one item.
struct CHANGE_PARAMETERS::OPERATION
{
    PROPERTY_BASE*           m_Property = nullptr;
    const DIMENSION_SETTING* m_Setting = nullptr;
    wxString                 m_Field;
    bool                     m_IsReference = false;
    CHANGE_VALUE             m_Value;

    wxString Name() const
    {
        if( m_Property )
            return m_Property->Name();

        return m_Setting ? m_Setting->m_Name : m_Field;
    }

    bool IsUnchanged( BOARD_ITEM* aItem ) const;
    bool Execute( BOARD_ITEM* aItem ) const;
};


bool CHANGE_PARAMETERS::OPERATION::IsUnchanged( BOARD_ITEM* aItem ) const
{
    if( m_Setting )
    {
        std::optional<double> value = asNumber( m_Value );
        return value && m_Setting->m_Get( static_cast<PCB_DIMENSION_BASE*>( aItem ) ) == *value;
    }

    const wxString variant = currentVariant( aItem );

    if( !m_Property && aItem->Type() == PCB_FIELD_T )
    {
        const PCB_FIELD* field = static_cast<PCB_FIELD*>( aItem );
        const wxString*  text = std::get_if<wxString>( &m_Value );
        const FOOTPRINT* parent = aItem->GetParentFootprint();

        if( parent && !field->IsReference() )
            return text && parent->GetFieldValueForVariant( variant, m_Field ) == *text;

        return text && field->GetText() == *text;
    }

    if( aItem->Type() == PCB_FOOTPRINT_T )
    {
        FOOTPRINT* footprint = static_cast<FOOTPRINT*>( aItem );

        if( !m_Property )
        {
            const wxString* text = std::get_if<wxString>( &m_Value );

            if( m_IsReference )
                return text && footprint->GetReference() == *text;

            return text && footprint->GetFieldValueForVariant( variant, m_Field ) == *text;
        }

        if( !variant.IsEmpty() && isVariantAttribute( m_Property->Name() ) )
        {
            const bool* value = std::get_if<bool>( &m_Value );
            bool        current;

            if( m_Property->Name() == wxT( "Do not Populate" ) )
                current = footprint->GetDNPForVariant( variant );
            else if( m_Property->Name() == wxT( "Exclude From Bill of Materials" ) )
                current = footprint->GetExcludedFromBOMForVariant( variant );
            else
                current = footprint->GetExcludedFromPosFilesForVariant( variant );

            return value && current == *value;
        }
    }

    std::optional<wxAny> value = toAny( m_Property, m_Value );

    // A zone may be on more layers than the one its layer property reports
    if( aItem->Type() == PCB_ZONE_T && m_Property->TypeHash() == TYPE_HASH( PCB_LAYER_ID )
        && aItem->GetLayerSet().count() != 1 )
    {
        return false;
    }

    // Items normalize their orientation in different ways
    if( value && m_Property->Name() == wxT( "Orientation" ) && m_Property->TypeHash() == TYPE_HASH( double ) )
    {
        double current = 0.0;

        aItem->Get( m_Property ).GetAs( &current );

        return ( EDA_ANGLE( current, DEGREES_T ) - EDA_ANGLE( *asNumber( m_Value ), DEGREES_T ) )
                       .Normalize180()
                       .IsZero();
    }

    return value && sameValue( m_Property, aItem->Get( m_Property ), *value );
}


bool CHANGE_PARAMETERS::OPERATION::Execute( BOARD_ITEM* aItem ) const
{
    if( m_Setting )
    {
        PCB_DIMENSION_BASE*   dimension = static_cast<PCB_DIMENSION_BASE*>( aItem );
        std::optional<double> value = asNumber( m_Value );

        if( !value )
            return false;

        m_Setting->m_Set( dimension, KiROUND( *value ) );
        dimension->Update();
        return true;
    }

    if( !m_Property && aItem->Type() == PCB_FIELD_T )
    {
        PCB_FIELD*      field = static_cast<PCB_FIELD*>( aItem );
        FOOTPRINT*      parent = aItem->GetParentFootprint();
        const wxString  variantName = currentVariant( aItem );
        const wxString* text = std::get_if<wxString>( &m_Value );

        if( !text )
            return false;

        if( variantName.IsEmpty() || m_IsReference || !parent )
            field->SetText( *text );
        else if( FOOTPRINT_VARIANT* variant = parent->AddVariant( variantName ) )
            variant->SetFieldValue( m_Field, *text );

        return true;
    }

    // Attributes and fields go to the current design variant, as in the properties panel
    if( aItem->Type() == PCB_FOOTPRINT_T )
    {
        FOOTPRINT*     footprint = static_cast<FOOTPRINT*>( aItem );
        const wxString variantName = currentVariant( aItem );

        if( !m_Property )
        {
            const wxString* text = std::get_if<wxString>( &m_Value );
            PCB_FIELD*      field = footprint->GetField( m_Field );

            if( !text || !field )
                return false;

            // The designator is the same in all variants
            if( variantName.IsEmpty() || m_IsReference )
                field->SetText( *text );
            else if( FOOTPRINT_VARIANT* variant = footprint->AddVariant( variantName ) )
                variant->SetFieldValue( m_Field, *text );

            return true;
        }

        if( !variantName.IsEmpty() && isVariantAttribute( m_Property->Name() ) )
        {
            const bool*        value = std::get_if<bool>( &m_Value );
            FOOTPRINT_VARIANT* variant = footprint->GetVariant( variantName );

            if( !variant )
                variant = footprint->AddVariant( variantName );

            if( !value || !variant )
                return false;

            if( m_Property->Name() == wxT( "Do not Populate" ) )
                variant->SetDNP( *value );
            else if( m_Property->Name() == wxT( "Exclude From Bill of Materials" ) )
                variant->SetExcludedFromBOM( *value );
            else
                variant->SetExcludedFromPosFiles( *value );

            return true;
        }
    }

    std::optional<wxAny> value = toAny( m_Property, m_Value );

    if( !value || !aItem->Set( m_Property, *value ) )
        return false;

    // Only copper zones have a net
    if( aItem->Type() == PCB_ZONE_T && m_Property->TypeHash() == TYPE_HASH( PCB_LAYER_ID )
        && !IsCopperLayer( aItem->GetLayer() ) )
    {
        static_cast<ZONE*>( aItem )->SetNetCode( NETINFO_LIST::UNCONNECTED );
    }

    return true;
}


const CHANGE_BINDING* CHANGE_PARAMETER::BindingFor( KICAD_T aType ) const
{
    for( const CHANGE_BINDING& binding : m_Bindings )
    {
        if( alg::contains( binding.m_Types, aType ) )
            return &binding;
    }

    return nullptr;
}


CHANGE_PARAMETERS::CHANGE_PARAMETERS( BOARD* aBoard, UNITS_PROVIDER* aUnits ) :
        m_board( aBoard ),
        m_units( aUnits )
{
    for( const CHANGE_FAMILY& family : Families() )
        m_prototypes[family.m_Key] = Prototypes( family.m_Key, m_board );

    buildShared();
    buildSpecific();

    // Some items refer to their board while being destroyed, so do not hang on to them
    m_prototypes.clear();
}


CHANGE_PARAMETERS::~CHANGE_PARAMETERS()
{
}


std::vector<CHANGE_FAMILY> CHANGE_PARAMETERS::Families()
{
    return {
        { wxT( "track" ),     _( "Track" ),           TRACK_TYPES,               true },
        { wxT( "via" ),       _( "Via" ),             { PCB_VIA_T },             true },
        { wxT( "pad" ),       _( "Pad" ),             { PCB_PAD_T },             true },
        { wxT( "zone" ),      _( "Zone" ),            { PCB_ZONE_T },            true },
        { wxT( "footprint" ), _( "Footprint" ),       { PCB_FOOTPRINT_T },       true },
        { wxT( "text" ),      _( "Text" ),            { PCB_TEXT_T },            true },
        { wxT( "field" ),     _( "Field" ),           { PCB_FIELD_T },           true },
        { wxT( "textbox" ),   _( "Text Box" ),        { PCB_TEXTBOX_T },         true },
        { wxT( "shape" ),     _( "Graphic Shape" ),   { PCB_SHAPE_T },           true },
        { wxT( "dimension" ), _( "Dimension" ),       DIMENSION_TYPES,           true },
        { wxT( "table" ),     _( "Table" ),           { PCB_TABLE_T },           false },
        { wxT( "tablecell" ), _( "Table Cell" ),      { PCB_TABLECELL_T },       false },
        { wxT( "barcode" ),   _( "Barcode" ),         { PCB_BARCODE_T },         false },
        { wxT( "generator" ), _( "Tuning Pattern" ),  { PCB_GENERATOR_T },       false },
        { wxT( "image" ),     _( "Reference Image" ), { PCB_REFERENCE_IMAGE_T }, false },
        { wxT( "target" ),    _( "Target" ),          { PCB_TARGET_T },          false },
        { wxT( "point" ),     _( "Point" ),           { PCB_POINT_T },           false },
        { wxT( "group" ),     _( "Group" ),           { PCB_GROUP_T },           false },
        { wxT( "drillchart" ), _( "Drill Chart" ),    { PCB_DRILL_CHART_T },     false },
        { wxT( "drillmap" ),  _( "Drill Map" ),       { PCB_DRILL_MAP_T },       false },
        { wxT( "stackup" ),   _( "Stackup Table" ),   { PCB_STACKUP_TABLE_T },   false },
        { wxT( "body" ),      _( "3D Body" ),         { PCB_3D_BODY_T },         false }
    };
}


std::vector<std::shared_ptr<BOARD_ITEM>> CHANGE_PARAMETERS::Prototypes( const wxString& aFamily,
                                                                        BOARD* aBoard )
{
    std::vector<std::shared_ptr<BOARD_ITEM>> items;

    // Children keep the footprint (or table) they belong to alive
    auto addChild =
            [&]<typename PARENT, typename CHILD>( std::shared_ptr<PARENT> aParent, CHILD* aChild )
            {
                items.emplace_back( aChild,
                                    [aParent]( BOARD_ITEM* aItem )
                                    {
                                        delete aItem;
                                    } );
            };

    auto footprint = std::make_shared<FOOTPRINT>( aBoard );

    if( aFamily == wxT( "track" ) )
    {
        items.push_back( std::make_shared<PCB_TRACK>( aBoard ) );
        items.push_back( std::make_shared<PCB_ARC>( aBoard ) );
    }
    else if( aFamily == wxT( "via" ) )
    {
        for( PAD_DRILL_POST_MACHINING_MODE mode : { PAD_DRILL_POST_MACHINING_MODE::COUNTERBORE,
                                                    PAD_DRILL_POST_MACHINING_MODE::COUNTERSINK } )
        {
            auto via = std::make_shared<PCB_VIA>( aBoard );
            via->SetDrill( pcbIUScale.mmToIU( 0.4 ) );
            via->SetBackdrillMode( BACKDRILL_MODE::BACKDRILL_BOTH );
            via->SetFrontPostMachiningMode( mode );
            via->SetBackPostMachiningMode( mode );
            items.push_back( via );
        }

        // The layers of a through via are fixed
        auto blindVia = std::make_shared<PCB_VIA>( aBoard );
        blindVia->SetViaType( VIATYPE::BLIND );
        blindVia->SetWidth( PADSTACK::ALL_LAYERS, pcbIUScale.mmToIU( 0.8 ) );
        blindVia->SetDrill( pcbIUScale.mmToIU( 0.4 ) );
        items.push_back( blindVia );
    }
    else if( aFamily == wxT( "pad" ) )
    {
        for( PAD_DRILL_POST_MACHINING_MODE mode : { PAD_DRILL_POST_MACHINING_MODE::COUNTERBORE,
                                                    PAD_DRILL_POST_MACHINING_MODE::COUNTERSINK } )
        {
            PAD* pad = new PAD( footprint.get() );
            pad->SetAttribute( PAD_ATTRIB::PTH );
            pad->SetFrontShape( PAD_SHAPE::ROUNDRECT );
            pad->SetDrillShape( PAD_DRILL_SHAPE::CIRCLE );
            pad->SetDrillSize( VECTOR2I( pcbIUScale.mmToIU( 0.8 ), pcbIUScale.mmToIU( 0.8 ) ) );
            pad->SetBackdrillMode( BACKDRILL_MODE::BACKDRILL_BOTH );
            pad->SetFrontPostMachiningMode( mode );
            pad->SetBackPostMachiningMode( mode );
            addChild( footprint, pad );
        }

        PAD* slot = new PAD( footprint.get() );
        slot->SetAttribute( PAD_ATTRIB::PTH );
        slot->SetDrillShape( PAD_DRILL_SHAPE::OBLONG );
        addChild( footprint, slot );
    }
    else if( aFamily == wxT( "zone" ) )
    {
        auto zone = std::make_shared<ZONE>( aBoard );
        zone->SetLayer( F_Cu );
        zone->SetFillMode( ZONE_FILL_MODE::HATCH_PATTERN );
        zone->SetIslandRemovalMode( ISLAND_REMOVAL_MODE::AREA );
        items.push_back( zone );

        auto ruleArea = std::make_shared<ZONE>( aBoard );
        ruleArea->SetLayer( F_Cu );
        ruleArea->SetIsRuleArea( true );
        ruleArea->SetPlacementAreaEnabled( true );
        items.push_back( ruleArea );

        // Dots have an element size, hatching has a line width
        for( THIEVING_PATTERN pattern : { THIEVING_PATTERN::DOTS, THIEVING_PATTERN::HATCH } )
        {
            auto thieving = std::make_shared<ZONE>( aBoard );
            thieving->SetLayer( F_Cu );
            thieving->SetFillMode( ZONE_FILL_MODE::COPPER_THIEVING );
            thieving->SetThievingPattern( pattern );
            items.push_back( thieving );
        }
    }
    else if( aFamily == wxT( "footprint" ) )
    {
        items.push_back( footprint );
    }
    else if( aFamily == wxT( "text" ) )
    {
        items.push_back( std::make_shared<PCB_TEXT>( static_cast<BOARD_ITEM*>( aBoard ) ) );
        addChild( footprint, new PCB_TEXT( footprint.get() ) );
    }
    else if( aFamily == wxT( "field" ) )
    {
        addChild( footprint, new PCB_FIELD( footprint.get(), FIELD_T::USER, wxT( "Field" ) ) );
    }
    else if( aFamily == wxT( "textbox" ) )
    {
        items.push_back( std::make_shared<PCB_TEXTBOX>( aBoard ) );
    }
    else if( aFamily == wxT( "shape" ) )
    {
        for( SHAPE_T type : { SHAPE_T::SEGMENT, SHAPE_T::RECTANGLE, SHAPE_T::ARC, SHAPE_T::CIRCLE,
                              SHAPE_T::POLY, SHAPE_T::BEZIER, SHAPE_T::ELLIPSE, SHAPE_T::ELLIPSE_ARC } )
        {
            auto shape = std::make_shared<PCB_SHAPE>( aBoard, type );
            shape->SetLayer( F_Cu );

            if( type == SHAPE_T::ARC )
            {
                shape->SetArcGeometry( VECTOR2I( pcbIUScale.mmToIU( 1 ), 0 ),
                                       VECTOR2I( 0, pcbIUScale.mmToIU( 1 ) ),
                                       VECTOR2I( -pcbIUScale.mmToIU( 1 ), 0 ) );
            }
            else if( type == SHAPE_T::ELLIPSE || type == SHAPE_T::ELLIPSE_ARC )
            {
                shape->SetEllipseMajorRadius( pcbIUScale.mmToIU( 2 ) );
                shape->SetEllipseMinorRadius( pcbIUScale.mmToIU( 1 ) );

                if( type == SHAPE_T::ELLIPSE_ARC )
                {
                    shape->SetEllipseStartAngle( ANGLE_0 );
                    shape->SetEllipseEndAngle( ANGLE_90 );
                }
            }

            items.push_back( shape );
        }
    }
    else if( aFamily == wxT( "dimension" ) )
    {
        items.push_back( std::make_shared<PCB_DIM_ALIGNED>( aBoard ) );
        items.push_back( std::make_shared<PCB_DIM_ORTHOGONAL>( aBoard ) );
        items.push_back( std::make_shared<PCB_DIM_RADIAL>( aBoard ) );
        items.push_back( std::make_shared<PCB_DIM_CENTER>( aBoard ) );
        items.push_back( std::make_shared<PCB_DIM_LEADER>( aBoard ) );

        for( const std::shared_ptr<BOARD_ITEM>& item : items )
            static_cast<PCB_DIMENSION_BASE*>( item.get() )->SetKeepTextAligned( false );

        // The value can only be written when it is not the measured one
        auto overridden = std::make_shared<PCB_DIM_ALIGNED>( aBoard );
        overridden->SetOverrideTextEnabled( true );
        items.push_back( overridden );
    }
    else if( aFamily == wxT( "table" ) )
    {
        items.push_back( std::make_shared<PCB_TABLE>( aBoard, 0 ) );
    }
    else if( aFamily == wxT( "tablecell" ) )
    {
        auto table = std::make_shared<PCB_TABLE>( aBoard, 0 );
        table->SetColCount( 1 );
        table->AddCell( new PCB_TABLECELL( table.get() ) );

        // The table owns its cells
        items.emplace_back( table, table->GetCells().front() );

        // Cells of generated tables have a font size instead of a width and a height
        auto chart = std::make_shared<PCB_DRILL_CHART>( aBoard );
        chart->ClearCells();
        chart->SetColCount( 1 );
        chart->AddCell( new PCB_TABLECELL( chart.get() ) );
        items.emplace_back( chart, chart->GetCells().front() );
    }
    else if( aFamily == wxT( "barcode" ) )
    {
        auto barcode = std::make_shared<PCB_BARCODE>( aBoard );
        barcode->SetKind( BARCODE_T::QR_CODE );
        barcode->SetIsKnockout( true );
        items.push_back( barcode );
    }
    else if( aFamily == wxT( "generator" ) )
    {
        for( LENGTH_TUNING_MODE mode : { LENGTH_TUNING_MODE::SINGLE,
                                         LENGTH_TUNING_MODE::DIFF_PAIR_SKEW } )
        {
            for( bool timeDomain : { false, true } )
            {
                auto pattern = std::make_shared<PCB_TUNING_PATTERN>( aBoard, F_Cu, mode );
                pattern->GetSettings().m_isTimeDomain = timeDomain;
                items.push_back( pattern );
            }
        }
    }
    else if( aFamily == wxT( "image" ) )
    {
        items.push_back( std::make_shared<PCB_REFERENCE_IMAGE>( aBoard ) );
    }
    else if( aFamily == wxT( "target" ) )
    {
        items.push_back( std::make_shared<PCB_TARGET>( aBoard ) );
    }
    else if( aFamily == wxT( "point" ) )
    {
        items.push_back( std::make_shared<PCB_POINT>( aBoard ) );
    }
    else if( aFamily == wxT( "group" ) )
    {
        items.push_back( std::make_shared<PCB_GROUP>( aBoard ) );
    }
    else if( aFamily == wxT( "drillchart" ) )
    {
        // Fonts and row heights are kept by the cells
        auto table = std::make_shared<PCB_DRILL_CHART>( aBoard );
        table->ClearCells();
        table->SetColCount( 1 );
        table->AddCell( new PCB_TABLECELL( table.get() ) );
        items.push_back( table );
    }
    else if( aFamily == wxT( "drillmap" ) )
    {
        items.push_back( std::make_shared<PCB_DRILL_MAP>( aBoard ) );
    }
    else if( aFamily == wxT( "stackup" ) )
    {
        // Fonts and row heights are kept by the cells
        auto table = std::make_shared<PCB_STACKUP_TABLE>( aBoard );
        table->ClearCells();
        table->SetColCount( 1 );
        table->AddCell( new PCB_TABLECELL( table.get() ) );
        items.push_back( table );
    }
    else if( aFamily == wxT( "body" ) )
    {
        addChild( footprint, new PCB_3D_BODY( footprint.get() ) );
    }

    return items;
}


wxString CHANGE_PARAMETERS::ExclusionReason( const PROPERTY_BASE* aProperty, KICAD_T aType )
{
    // Not translated: this is documentation, checked by the unit tests
    static const std::set<wxString> coordinates = {
        wxT( "Position X" ), wxT( "Position Y" ), wxT( "Start X" ), wxT( "Start Y" ),
        wxT( "End X" ), wxT( "End Y" ), wxT( "Center X" ), wxT( "Center Y" )
    };

    const wxString& name = aProperty->Name();

    if( aProperty->IsHiddenFromPropertiesManager() || aProperty->IsHiddenFromDesignEditors() )
        return wxT( "hidden from the user in the board editor" );

    if( coordinates.contains( name ) )
        return wxT( "absolute coordinate: would stack all items on one spot" );

    if( aProperty->OwnerHash() == TYPE_HASH( FOOTPRINT ) )
    {
        if( name == wxT( "Reference" ) )
            return wxT( "offered as a parameter of its own, which keeps designators unique" );

        // Created on the fly by the properties panel, with a selection dependent availability
        if( aProperty->Group() == wxT( "Fields" ) )
            return wxT( "offered as a footprint field parameter" );
    }

    if( aType == PCB_CONSTRAINT_T )
        return wxT( "constraints cannot be picked, they have their own editor" );

    if( aType == PCB_DRILL_MAP_T && name == wxT( "Hole Span" ) )
        return wxT( "a position in a list that depends on the vias of the board" );

    if( aType == PCB_GENERATOR_T && name == wxT( "Net" ) )
        return wxT( "tuning patterns take the net of the tracks they are made of" );

    if( name == wxT( "Number Box" ) || name == wxT( "Thermal Spoke Template" ) )
        return wxT( "only exists while editing a pad in the footprint editor" );

    return wxEmptyString;
}


const PROPERTY_BASE* CHANGE_PARAMETERS::prototypeProperty( KICAD_T aType, const wxString& aName ) const
{
    for( const auto& [key, prototypes] : m_prototypes )
    {
        for( const std::shared_ptr<BOARD_ITEM>& item : prototypes )
        {
            if( item->Type() != aType )
                continue;

            if( const PROPERTY_BASE* property = findProperty( item.get(), aName ) )
                return property;
        }
    }

    return nullptr;
}


static void addChoices( CHANGE_PARAMETER& aParam, const PROPERTY_BASE* aProperty, BOARD_ITEM* aItem )
{
    if( aParam.m_Kind == CHANGE_KIND::STRING_ENUM )
    {
        wxPGChoices choices = aProperty->GetChoices( aItem );

        for( unsigned ii = 0; ii < choices.GetCount(); ++ii )
            aParam.m_Choices.emplace_back( choices.GetLabel( ii ), choices.GetLabel( ii ) );
    }
    else if( aParam.m_Kind == CHANGE_KIND::ENUM )
    {
        const wxPGChoices& choices = aProperty->Choices();

        for( unsigned ii = 0; ii < choices.GetCount(); ++ii )
        {
            // Hole shape has a value for "none of the others", which cannot be drilled.  A custom
            // pad shape needs primitives, which only the pad editor can supply.
            if( ( aProperty->TypeHash() == TYPE_HASH( PAD_DRILL_SHAPE )
                  && choices.GetValue( ii ) == static_cast<int>( PAD_DRILL_SHAPE::UNDEFINED ) )
                || ( aProperty->TypeHash() == TYPE_HASH( PAD_SHAPE )
                     && choices.GetValue( ii ) == static_cast<int>( PAD_SHAPE::CUSTOM ) ) )
            {
                continue;
            }

            aParam.m_Choices.emplace_back( wxGetTranslation( choices.GetLabel( ii ) ),
                                           static_cast<long long>( choices.GetValue( ii ) ) );
        }
    }
    else if( aProperty->Name() == wxT( "Smoothing Effort" ) )
    {
        aParam.m_Choices = { { _( "0 (none)" ), 0LL }, { wxT( "1" ), 1LL }, { wxT( "2" ), 2LL },
                             { wxT( "3" ), 3LL } };
    }
    else if( aProperty->OwnerHash() == TYPE_HASH( PCB_TARGET ) && aProperty->Name() == wxT( "Shape" ) )
    {
        aParam.m_Choices = { { _( "Plus" ), 0LL }, { _( "Cross" ), 1LL } };
    }
}


void CHANGE_PARAMETERS::buildShared()
{
    auto add =
            [&]( const wxString& aId, const wxString& aLabel, CHANGE_KIND aKind,
                 std::vector<CHANGE_BINDING> aBindings, SPECIAL aSpecial = SPECIAL::NONE,
                 const wxString& aGroup = wxEmptyString )
            {
                CHANGE_PARAMETER param;
                param.m_Id = aId;
                param.m_Label = aLabel;
                param.m_Kind = aKind;
                param.m_Special = aSpecial;
                param.m_Group = aGroup;
                param.m_Bindings = std::move( aBindings );

                if( aKind == CHANGE_KIND::ENUM )
                {
                    const CHANGE_BINDING& first = param.m_Bindings.front();
                    const PROPERTY_BASE*  property = prototypeProperty( first.m_Types.front(),
                                                                        first.m_Properties.front() );
                    wxCHECK_RET( property, wxT( "No such property: " ) + aId );
                    addChoices( param, property, nullptr );
                }

                m_shared.push_back( std::move( param ) );
            };

    auto name =
            []( const wxString& aName ) -> std::vector<wxString>
            {
                return { aName };
            };

    // Eagle's name in brackets where KiCad uses another word
    add( wxT( "width" ), _( "Width" ), CHANGE_KIND::DISTANCE,
         { { TRACK_TYPES, name( wxT( "Width" ) ) },
           { { PCB_SHAPE_T }, name( wxT( "Line Width" ) ) },
           { { PCB_TEXTBOX_T, PCB_TABLE_T, PCB_DRILL_CHART_T, PCB_STACKUP_TABLE_T }, name( wxT( "Border Width" ) ) },
           { { PCB_ZONE_T }, name( wxT( "Minimum Width" ) ) },
           { { PCB_GENERATOR_T, PCB_TARGET_T }, name( wxT( "Width" ) ) },
           { DIMENSION_TYPES, name( wxT( "Line Thickness" ) ) } } );

    add( wxT( "layer" ), _( "Layer" ), CHANGE_KIND::LAYER,
         { { { PCB_TRACE_T, PCB_ARC_T, PCB_SHAPE_T, PCB_TEXT_T, PCB_FIELD_T, PCB_TEXTBOX_T, PCB_TABLE_T,
               PCB_DRILL_CHART_T, PCB_DRILL_MAP_T, PCB_STACKUP_TABLE_T, PCB_3D_BODY_T,
               PCB_ZONE_T, PCB_FOOTPRINT_T, PCB_BARCODE_T, PCB_TARGET_T, PCB_POINT_T,
               PCB_GENERATOR_T, PCB_DIM_ALIGNED_T, PCB_DIM_ORTHOGONAL_T, PCB_DIM_RADIAL_T,
               PCB_DIM_CENTER_T, PCB_DIM_LEADER_T }, name( wxT( "Layer" ) ) },
           { { PCB_REFERENCE_IMAGE_T }, name( wxT( "Associated Layer" ) ) } } );

    add( wxT( "drill" ), _( "Drill" ), CHANGE_KIND::DISTANCE,
         { { { PCB_VIA_T }, name( wxT( "Hole" ) ) },
           { { PCB_PAD_T }, name( wxT( "Hole Size X" ) ), false } }, SPECIAL::DRILL );

    add( wxT( "diameter" ), _( "Diameter" ), CHANGE_KIND::DISTANCE,
         { { { PCB_VIA_T }, name( wxT( "Diameter" ) ) },
           { { PCB_PAD_T }, name( wxT( "Size X" ) ), false } }, SPECIAL::DIAMETER );

    add( wxT( "shape" ), _( "Pad Shape" ), CHANGE_KIND::ENUM,
         { { { PCB_PAD_T }, name( wxT( "Pad Shape" ) ) } } );

    add( wxT( "clearance" ), _( "Clearance (Isolate)" ), CHANGE_KIND::DISTANCE,
         { { { PCB_ZONE_T }, name( wxT( "Clearance" ) ) },
           { { PCB_PAD_T, PCB_FOOTPRINT_T }, name( wxT( "Clearance Override" ) ) } } );
    m_shared.back().m_Optional = true;

    add( wxT( "size" ), _( "Size" ), CHANGE_KIND::DISTANCE,
         { { TEXT_TYPES, { wxT( "Height" ), wxT( "Width" ) }, false },
           { { PCB_BARCODE_T }, name( wxT( "Text Size" ) ) },
           { { PCB_POINT_T, PCB_TARGET_T }, name( wxT( "Size" ) ) } } );

    add( wxT( "ratio" ), _( "Text Thickness Ratio" ), CHANGE_KIND::INTEGER,
         { { TEXT_TYPES, name( wxT( "Thickness" ) ), false } }, SPECIAL::TEXT_RATIO );

    add( wxT( "font" ), _( "Font" ), CHANGE_KIND::FONT,
         { { TEXT_TYPES, name( wxT( "Font" ) ) } } );

    add( wxT( "text" ), _( "Text" ), CHANGE_KIND::STRING,
         { { { PCB_TEXT_T, PCB_FIELD_T, PCB_TEXTBOX_T, PCB_TABLECELL_T, PCB_BARCODE_T,
               PCB_DIM_LEADER_T }, name( wxT( "Text" ) ) },
           { { PCB_DIM_ALIGNED_T, PCB_DIM_ORTHOGONAL_T, PCB_DIM_RADIAL_T }, name( wxT( "Value" ) ) },
           { { PCB_DIM_CENTER_T }, name( wxT( "Override Text" ) ) } } );

    add( wxT( "style" ), _( "Line Style" ), CHANGE_KIND::ENUM,
         { { { PCB_SHAPE_T }, name( wxT( "Line Style" ) ) },
           { { PCB_TEXTBOX_T, PCB_TABLE_T, PCB_DRILL_CHART_T, PCB_STACKUP_TABLE_T }, name( wxT( "Border Style" ) ) } } );

    add( wxT( "thermals" ), _( "Zone Connection (Thermals)" ), CHANGE_KIND::ENUM,
         { { { PCB_PAD_T, PCB_FOOTPRINT_T }, name( wxT( "Zone Connection Style" ) ) },
           { { PCB_ZONE_T }, name( wxT( "Pad Connections" ) ) } } );

    add( wxT( "rank" ), _( "Zone Priority (Rank)" ), CHANGE_KIND::INTEGER,
         { { { PCB_ZONE_T }, name( wxT( "Priority" ) ) } } );

    add( wxT( "pour" ), _( "Zone Fill (Pour)" ), CHANGE_KIND::ENUM,
         { { { PCB_ZONE_T }, name( wxT( "Fill Mode" ) ) } } );

    add( wxT( "spacing" ), _( "Hatch Gap (Spacing)" ), CHANGE_KIND::DISTANCE,
         { { { PCB_ZONE_T }, name( wxT( "Hatch Gap" ) ) } } );

    add( wxT( "orphans" ), _( "Remove Islands (Orphans)" ), CHANGE_KIND::ENUM,
         { { { PCB_ZONE_T }, name( wxT( "Remove Islands" ) ) } } );

    add( wxT( "stop" ), _( "Via Tenting (Stop)" ), CHANGE_KIND::ENUM,
         { { { PCB_VIA_T }, { wxT( "Front Tenting" ), wxT( "Back Tenting" ) }, false } } );

    add( wxT( "netclass" ), _( "Net Class" ), CHANGE_KIND::NETCLASS,
         { { { PCB_TRACE_T, PCB_ARC_T, PCB_VIA_T, PCB_PAD_T, PCB_ZONE_T, PCB_SHAPE_T }, {} } },
         SPECIAL::NETCLASS );

    add( wxT( "net" ), _( "Net" ), CHANGE_KIND::NET,
         { { { PCB_TRACE_T, PCB_ARC_T, PCB_VIA_T, PCB_PAD_T, PCB_ZONE_T, PCB_SHAPE_T },
             name( wxT( "Net" ) ) } } );

    add( wxT( "angle" ), _( "Orientation (Angle)" ), CHANGE_KIND::ANGLE,
         { { { PCB_FOOTPRINT_T, PCB_PAD_T, PCB_TEXT_T, PCB_FIELD_T, PCB_TEXTBOX_T, PCB_BARCODE_T,
               PCB_DIM_ALIGNED_T, PCB_DIM_ORTHOGONAL_T, PCB_DIM_RADIAL_T, PCB_DIM_CENTER_T,
               PCB_DIM_LEADER_T }, name( wxT( "Orientation" ) ) } } );

    add( wxT( "locked" ), _( "Locked" ), CHANGE_KIND::BOOLEAN,
         { { { PCB_TRACE_T, PCB_ARC_T, PCB_VIA_T, PCB_ZONE_T, PCB_FOOTPRINT_T, PCB_TEXT_T, PCB_FIELD_T,
               PCB_TEXTBOX_T, PCB_SHAPE_T, PCB_TABLE_T, PCB_TABLECELL_T, PCB_BARCODE_T,
               PCB_DRILL_CHART_T, PCB_DRILL_MAP_T, PCB_STACKUP_TABLE_T, PCB_3D_BODY_T,
               PCB_GENERATOR_T, PCB_REFERENCE_IMAGE_T, PCB_TARGET_T, PCB_POINT_T, PCB_GROUP_T,
               PCB_DIM_ALIGNED_T, PCB_DIM_ORTHOGONAL_T, PCB_DIM_RADIAL_T, PCB_DIM_CENTER_T,
               PCB_DIM_LEADER_T }, name( wxT( "Locked" ) ) } } );

    // Properties all texts have in common
    const wxString             textGroup = _( "Text Properties" );
    const std::vector<KICAD_T> knockoutTypes = { PCB_TEXT_T, PCB_FIELD_T, PCB_TEXTBOX_T, PCB_BARCODE_T };

    auto addText =
            [&]( const wxString& aId, const wxString& aProperty, CHANGE_KIND aKind,
                 const std::vector<KICAD_T>& aTypes )
            {
                add( aId, wxGetTranslation( aProperty ), aKind, { { aTypes, name( aProperty ) } },
                     SPECIAL::NONE, textGroup );
            };

    addText( wxT( "thickness" ), wxT( "Thickness" ), CHANGE_KIND::DISTANCE, TEXT_TYPES );
    addText( wxT( "autothickness" ), wxT( "Auto Thickness" ), CHANGE_KIND::BOOLEAN, TEXT_TYPES );
    addText( wxT( "bold" ), wxT( "Bold" ), CHANGE_KIND::BOOLEAN, TEXT_TYPES );
    addText( wxT( "italic" ), wxT( "Italic" ), CHANGE_KIND::BOOLEAN, TEXT_TYPES );
    addText( wxT( "mirrored" ), wxT( "Mirrored" ), CHANGE_KIND::BOOLEAN, TEXT_TYPES );
    addText( wxT( "halign" ), wxT( "Horizontal Justification" ), CHANGE_KIND::ENUM, TEXT_TYPES );
    addText( wxT( "valign" ), wxT( "Vertical Justification" ), CHANGE_KIND::ENUM,
             { PCB_TEXT_T, PCB_FIELD_T, PCB_TEXTBOX_T, PCB_TABLECELL_T } );
    addText( wxT( "visible" ), wxT( "Visible" ), CHANGE_KIND::BOOLEAN, { PCB_FIELD_T } );
    addText( wxT( "knockout" ), wxT( "Knockout" ), CHANGE_KIND::BOOLEAN, knockoutTypes );
}


void CHANGE_PARAMETERS::buildSpecific()
{
    PROPERTY_MANAGER& propMgr = PROPERTY_MANAGER::Instance();

    for( const CHANGE_FAMILY& family : Families() )
    {
        struct PROPERTY_ENTRY
        {
            PROPERTY_BASE* m_Property;
            BOARD_ITEM*    m_Item;
            size_t         m_Group;
            int            m_Order;
        };

        std::map<wxString, PROPERTY_ENTRY> candidates;

        auto isCovered =
                [&]( const wxString& aName )
                {
                    // Every type of the family having the property must be served by a shared one
                    for( const std::shared_ptr<BOARD_ITEM>& item : m_prototypes[family.m_Key] )
                    {
                        if( !findProperty( item.get(), aName ) )
                            continue;

                        bool covered = false;

                        for( const CHANGE_PARAMETER& shared : m_shared )
                        {
                            const CHANGE_BINDING* binding = shared.BindingFor( item->Type() );

                            if( binding && binding->m_Complete
                                && alg::contains( binding->m_Properties, aName ) )
                            {
                                covered = true;
                                break;
                            }
                        }

                        if( !covered )
                            return false;
                    }

                    return true;
                };

        for( const std::shared_ptr<BOARD_ITEM>& item : m_prototypes[family.m_Key] )
        {
            const TYPE_ID                type = TYPE_HASH( *item );
            const std::vector<wxString>& groups = propMgr.GetGroupDisplayOrder( type );
            const auto&                  order = propMgr.GetDisplayOrder( type );

            for( PROPERTY_BASE* property : propMgr.GetProperties( type ) )
            {
                if( candidates.contains( property->Name() ) || !ExclusionReason( property, item->Type() ).IsEmpty() )
                    continue;

                // Properties which are not usable in any of the variants are not usable at all
                if( findProperty( item.get(), property->Name() ) != property )
                    continue;

                size_t group = std::find( groups.begin(), groups.end(), property->Group() )
                               - groups.begin();

                candidates[property->Name()] = { property, item.get(), group, order.at( property ) };
            }
        }

        std::vector<PROPERTY_ENTRY> sorted;

        for( const auto& [name, candidate] : candidates )
        {
            if( !isCovered( name ) )
                sorted.push_back( candidate );
        }

        std::sort( sorted.begin(), sorted.end(),
                   []( const PROPERTY_ENTRY& a, const PROPERTY_ENTRY& b )
                   {
                       return std::tie( a.m_Group, a.m_Order ) < std::tie( b.m_Group, b.m_Order );
                   } );

        for( const PROPERTY_ENTRY& candidate : sorted )
        {
            const PROPERTY_BASE* property = candidate.m_Property;

            CHANGE_PARAMETER param;
            param.m_Id = family.m_Key + wxT( "/" ) + property->Name();
            param.m_Label = wxGetTranslation( property->Name() );
            param.m_Family = family.m_Key;
            param.m_Kind = kindOf( property );
            param.m_Optional = isOptional( property );
            param.m_CopperOnly = isCopperOnly( family.m_Types.front() );
            param.m_Bindings = { { family.m_Types, { property->Name() } } };

            if( !property->Group().IsEmpty() )
                param.m_Group = wxGetTranslation( property->Group() );

            addChoices( param, property, candidate.m_Item );
            m_specific.push_back( std::move( param ) );
        }

        if( family.m_Key == wxT( "dimension" ) )
        {
            for( const DIMENSION_SETTING& setting : dimensionSettings() )
            {
                if( isCovered( setting.m_Name ) && setting.m_Name == wxT( "Line Thickness" ) )
                    continue;

                // Known as a property of some of the types; resolve() finds the setting of the others
                if( Find( family.m_Key + wxT( "/" ) + setting.m_Name ) )
                    continue;

                CHANGE_PARAMETER param;
                param.m_Id = family.m_Key + wxT( "/" ) + setting.m_Name;
                param.m_Label = wxGetTranslation( setting.m_Name );
                param.m_Family = family.m_Key;
                param.m_Group = _( "Dimension Properties" );
                param.m_Kind = CHANGE_KIND::DISTANCE;
                param.m_Bindings = { { setting.m_Types, { setting.m_Name } } };
                m_specific.push_back( std::move( param ) );
            }
        }
        else if( family.m_Key == wxT( "footprint" ) )
        {
            std::set<wxString> names;

            for( FOOTPRINT* footprint : m_board->Footprints() )
            {
                for( const PCB_FIELD* field : footprint->GetFields() )
                {
                    if( !field->IsReference() )
                        names.insert( field->GetUntranslatedName() );
                }
            }

            const wxString valueName = GetDefaultFieldName( FIELD_T::VALUE, UNTRANSLATED );

            names.insert( valueName );

            CHANGE_PARAMETER reference;
            reference.m_Id = wxT( "footprint/reference" );
            reference.m_Label = _( "Reference Designator" );
            reference.m_Family = family.m_Key;
            reference.m_Group = _( "Fields" );
            reference.m_Kind = CHANGE_KIND::STRING;
            reference.m_Special = SPECIAL::REFERENCE;
            reference.m_FieldName = GetDefaultFieldName( FIELD_T::REFERENCE, UNTRANSLATED );
            reference.m_Bindings = { { { PCB_FOOTPRINT_T, PCB_FIELD_T }, {} } };
            m_specific.push_back( std::move( reference ) );

            for( const wxString& name : names )
            {
                CHANGE_PARAMETER param;
                param.m_Id = wxT( "footprint/field:" ) + name;
                param.m_Label = wxGetTranslation( name );
                param.m_Family = family.m_Key;
                param.m_Group = _( "Fields" );
                param.m_Kind = CHANGE_KIND::STRING;
                param.m_Special = SPECIAL::FIELD;
                param.m_FieldName = name;
                param.m_Bindings = { { family.m_Types, {} } };

                // The text itself may be clicked as well
                if( name == valueName )
                    param.m_Bindings.front().m_Types.push_back( PCB_FIELD_T );

                m_specific.push_back( std::move( param ) );
            }
        }
    }
}


const CHANGE_PARAMETER* CHANGE_PARAMETERS::Find( const wxString& aId ) const
{
    for( const std::vector<CHANGE_PARAMETER>* list : { &m_shared, &m_specific } )
    {
        for( const CHANGE_PARAMETER& param : *list )
        {
            if( param.m_Id == aId )
                return &param;
        }
    }

    return nullptr;
}


bool CHANGE_PARAMETERS::resolve( const CHANGE_PARAMETER& aParam, BOARD_ITEM* aItem,
                                 const CHANGE_VALUE* aValue, std::vector<OPERATION>& aOperations ) const
{
    const CHANGE_BINDING* binding = aParam.BindingFor( aItem->Type() );
    const CHANGE_VALUE    value = aValue ? *aValue : CHANGE_VALUE();

    if( !binding )
        return false;

    if( aParam.m_Special == SPECIAL::NETCLASS )
        return static_cast<BOARD_CONNECTED_ITEM*>( aItem )->GetNetCode() > 0;

    if( aParam.m_Special == SPECIAL::FIELD || aParam.m_Special == SPECIAL::REFERENCE )
    {
        const bool isReference = aParam.m_Special == SPECIAL::REFERENCE;

        if( aItem->Type() == PCB_FIELD_T )
        {
            const PCB_FIELD* field = static_cast<PCB_FIELD*>( aItem );

            if( isReference ? !field->IsReference() : !field->IsValue() )
                return false;
        }
        else if( !static_cast<FOOTPRINT*>( aItem )->GetField( aParam.m_FieldName ) )
        {
            return false;
        }

        OPERATION operation;
        operation.m_Field = aParam.m_FieldName;
        operation.m_IsReference = isReference;
        operation.m_Value = value;
        aOperations.push_back( operation );
        return true;
    }

    // The reference designator is a text, but it must remain unique
    if( aItem->Type() == PCB_FIELD_T && aParam.m_Id == wxT( "text" )
        && static_cast<PCB_FIELD*>( aItem )->IsReference() )
    {
        return false;
    }

    PAD* pad = aItem->Type() == PCB_PAD_T ? static_cast<PAD*>( aItem ) : nullptr;

    if( pad && aParam.m_Special == SPECIAL::DRILL && pad->GetDrillShape() != PAD_DRILL_SHAPE::CIRCLE )
        return false;

    if( pad && aParam.m_Special == SPECIAL::DIAMETER
        && pad->GetSize( PADSTACK::ALL_LAYERS ).x != pad->GetSize( PADSTACK::ALL_LAYERS ).y )
    {
        return false;
    }

    for( const wxString& name : binding->m_Properties )
    {
        OPERATION operation;
        operation.m_Value = value;
        operation.m_Property = findProperty( aItem, name );

        // KiCad only offers this for thieving zones, as other zones may have several layers.
        // Picking one layer for a zone is what the user asks for here.
        if( !operation.m_Property && aItem->Type() == PCB_ZONE_T && name == wxT( "Layer" ) )
            operation.m_Property = findProperty( aItem, name, false );

        if( !operation.m_Property )
            operation.m_Setting = findDimensionSetting( aItem->Type(), name );

        if( !operation.m_Property && !operation.m_Setting )
            continue;

        if( aParam.m_Special == SPECIAL::TEXT_RATIO && aValue )
        {
            const EDA_TEXT*       text = dynamic_cast<const EDA_TEXT*>( aItem );
            std::optional<double> ratio = asNumber( value );

            if( !text || !ratio )
                return false;

            operation.m_Value = static_cast<long long>(
                    std::llround( text->GetTextHeight() * *ratio / 100.0 ) );
        }

        aOperations.push_back( operation );

        // Round means that both axes are equal, but PAD only stores what it is told
        if( pad && ( name == wxT( "Hole Size X" ) && pad->GetDrillShape() == PAD_DRILL_SHAPE::CIRCLE ) )
        {
            operation.m_Property = findProperty( aItem, wxT( "Hole Size Y" ), false );
            aOperations.push_back( operation );
        }
        else if( pad && aParam.m_Special == SPECIAL::DIAMETER )
        {
            operation.m_Property = findProperty( aItem, wxT( "Size Y" ), false );
            aOperations.push_back( operation );
        }
    }

    return !aOperations.empty();
}


bool CHANGE_PARAMETERS::Applies( const CHANGE_PARAMETER& aParam, BOARD_ITEM* aItem ) const
{
    std::vector<OPERATION> operations;

    return aItem && resolve( aParam, aItem, nullptr, operations );
}


bool CHANGE_PARAMETERS::Accepts( const CHANGE_PARAMETER& aParam, const CHANGE_VALUE& aValue,
                                 BOARD_ITEM* aItem ) const
{
    std::vector<OPERATION> operations;
    wxString               error;

    return aItem && resolve( aParam, aItem, &aValue, operations )
           && std::all_of( operations.begin(), operations.end(),
                           [&]( const OPERATION& aOperation )
                           {
                               return validate( aItem, aOperation, error );
                           } );
}


bool CHANGE_PARAMETERS::IsLocked( const CHANGE_PARAMETER& aParam, const BOARD_ITEM* aItem )
{
    // Otherwise nothing could ever be unlocked.  Net classes do not touch the item at all.
    if( aParam.m_Id == wxT( "locked" ) || aParam.m_Special == SPECIAL::NETCLASS )
        return false;

    if( aItem->IsLocked() )
        return true;

    if( aItem->Type() == PCB_TABLECELL_T && aItem->GetParent() && aItem->GetParent()->IsLocked() )
        return true;

    const FOOTPRINT* footprint = aItem->GetParentFootprint();

    return footprint && footprint->IsLocked();
}


std::vector<BOARD_ITEM*> CHANGE_PARAMETERS::Expand( const CHANGE_PARAMETER&         aParam,
                                                    const CHANGE_VALUE&             aValue,
                                                    const std::vector<BOARD_ITEM*>& aItems ) const
{
    std::vector<BOARD_ITEM*>       result;
    std::set<BOARD_ITEM*>          seen;
    std::set<BOARD_ITEM*>          footprints;
    std::function<void( BOARD_ITEM* )> add;

    auto append =
            [&]( BOARD_ITEM* aItem )
            {
                if( seen.insert( aItem ).second )
                    result.push_back( aItem );
            };

    add = [&]( BOARD_ITEM* aItem )
    {
        if( aItem->Type() == PCB_GROUP_T && !Applies( aParam, aItem ) )
        {
            for( BOARD_ITEM* member : static_cast<PCB_GROUP*>( aItem )->GetBoardItems() )
                add( member );
        }
        else if( aItem->Type() == PCB_FOOTPRINT_T && !Accepts( aParam, aValue, aItem ) )
        {
            FOOTPRINT* footprint = static_cast<FOOTPRINT*>( aItem );
            bool       expanded = false;

            for( PCB_FIELD* field : footprint->GetFields() )
            {
                if( field->IsVisible() && Applies( aParam, field ) )
                {
                    append( field );
                    expanded = true;
                }
            }

            for( BOARD_ITEM* item : footprint->GraphicalItems() )
            {
                if( item->Type() == PCB_TEXT_T && Applies( aParam, item ) )
                {
                    append( item );
                    expanded = true;
                }
            }

            // Keep it, so that it gets reported as not applicable
            if( !expanded )
                append( aItem );
        }
        else if( aItem->Type() == PCB_TABLE_T && !Applies( aParam, aItem ) )
        {
            for( PCB_TABLECELL* cell : static_cast<PCB_TABLE*>( aItem )->GetCells() )
                append( cell );
        }
        else
        {
            if( aItem->Type() == PCB_FOOTPRINT_T )
                footprints.insert( aItem );

            append( aItem );
        }
    };

    for( BOARD_ITEM* item : aItems )
        add( item );

    // Changing both a footprint and its children would apply the value twice, for instance by
    // flipping the footprint and then moving its texts to the layer it was flipped to.
    std::erase_if( result,
                   [&]( BOARD_ITEM* aItem )
                   {
                       return aItem->GetParentFootprint() && aItem->Type() != PCB_FOOTPRINT_T
                              && footprints.contains( aItem->GetParentFootprint() );
                   } );

    return result;
}


bool CHANGE_PARAMETERS::validate( BOARD_ITEM* aItem, const OPERATION& aOperation, wxString& aError ) const
{
    const wxString        name = aOperation.Name();
    std::optional<double> number = asNumber( aOperation.m_Value );
    CHANGE_KIND           kind = CHANGE_KIND::STRING;

    if( aOperation.m_Setting )
        kind = CHANGE_KIND::DISTANCE;
    else if( aOperation.m_Property )
        kind = kindOf( aOperation.m_Property );

    if( number && ( kind == CHANGE_KIND::DISTANCE || kind == CHANGE_KIND::AREA || kind == CHANGE_KIND::INTEGER
                    || kind == CHANGE_KIND::DOUBLE || kind == CHANGE_KIND::TIME ) )
    {
        if( *number <= 0 && mustBePositive( name ) )
        {
            aError = _( "Value must be greater than zero." );
            return false;
        }

        if( *number < 0 && !mayBeNegative( name ) )
        {
            aError = _( "Value must not be negative." );
            return false;
        }
    }

    // PCB_BARCODE silently raises smaller margins
    if( aItem->Type() == PCB_BARCODE_T && ( name == wxT( "Margin X" ) || name == wxT( "Margin Y" ) )
        && number && *number < pcbIUScale.mmToIU( 1 ) )
    {
        aError = wxString::Format( _( "The margin must be at least %s." ),
                                   m_units->StringFromValue( pcbIUScale.mmToIU( 1 ), true ) );
        return false;
    }

    if( aOperation.m_Setting )
        return number && std::abs( *number ) <= INT_MAX;

    if( !aOperation.m_Property )
    {
        const wxString* text = std::get_if<wxString>( &aOperation.m_Value );

        if( !text )
        {
            aError = _( "Value is not valid for this item." );
            return false;
        }

        if( aOperation.m_IsReference )
        {
            if( text->IsEmpty() || text->find_first_of( wxT( " \t\r\n" ) ) != wxString::npos )
            {
                aError = _( "A reference designator must not be empty or contain spaces." );
                return false;
            }

            for( const FOOTPRINT* footprint : m_board->Footprints() )
            {
                // The item may be a copy, so compare what they are
                if( footprint->m_Uuid != ( aItem->Type() == PCB_FOOTPRINT_T
                                                   ? aItem->m_Uuid
                                                   : aItem->GetParentFootprint()->m_Uuid )
                    && footprint->GetReference() == *text )
                {
                    aError = wxString::Format( _( "Reference designator %s is already in use." ), *text );
                    return false;
                }
            }
        }

        return true;
    }

    if( aItem->Type() == PCB_ZONE_T && name == wxT( "Clearance" )
        && std::holds_alternative<std::monostate>( aOperation.m_Value ) )
    {
        aError = _( "Zones always have a clearance of their own." );
        return false;
    }

    std::optional<wxAny> value = toAny( aOperation.m_Property, aOperation.m_Value );

    if( !value )
    {
        aError = _( "Value is not valid for this item." );
        return false;
    }

    if( kind == CHANGE_KIND::LAYER )
    {
        PCB_LAYER_ID layer = ToLAYER_ID( static_cast<int>( *number ) );
        LSET         allowed = m_board->GetEnabledLayers();

        if( isCopperOnly( aItem->Type() ) )
            allowed &= LSET::AllCuMask();
        else if( aItem->Type() == PCB_FOOTPRINT_T )
            allowed = LSET( { F_Cu, B_Cu } );

        if( !allowed.Contains( layer ) )
        {
            if( aItem->Type() == PCB_FOOTPRINT_T )
                aError = _( "Footprints can only be on the front or back copper layer." );
            else
                aError = _( "This item cannot be on that layer." );

            return false;
        }
    }

    // Values which are only valid in some states of the item
    if( kind == CHANGE_KIND::ENUM )
    {
        wxPGChoices choices = aOperation.m_Property->GetChoices( aItem );

        if( choices.GetCount() > 0 && choices.Index( static_cast<int>( *number ) ) == wxNOT_FOUND )
        {
            aError = _( "Value is not valid for this item." );
            return false;
        }
    }

    // The validator of the arc angle wants a plain number
    if( kind == CHANGE_KIND::ANGLE && aOperation.m_Property->TypeHash() == TYPE_HASH( EDA_ANGLE ) )
        value = wxAny( *number );

    if( VALIDATOR_RESULT failure = aOperation.m_Property->Validate( wxAny( *value ), aItem ) )
    {
        aError = wxString::Format( wxT( "%s: %s" ), wxGetTranslation( name ),
                                   failure->get()->Format( m_units ) );
        return false;
    }

    return true;
}


bool CHANGE_PARAMETERS::validate( const CHANGE_PARAMETER& aParam, const CHANGE_VALUE& aValue,
                                  BOARD_ITEM* aItem, const std::vector<OPERATION>& aOperations,
                                  wxString& aError ) const
{
    if( aParam.m_Special == SPECIAL::TEXT_RATIO )
    {
        std::optional<double> ratio = asNumber( aValue );

        if( !ratio || *ratio < 1 || *ratio > 100 )
        {
            aError = _( "The ratio must be between 1% and 100%." );
            return false;
        }
    }

    return std::all_of( aOperations.begin(), aOperations.end(),
                        [&]( const OPERATION& aOperation )
                        {
                            return validate( aItem, aOperation, aError );
                        } );
}


void CHANGE_PARAMETERS::stage( COMMIT& aCommit, BOARD_ITEM* aItem )
{
    // Same rules as PCB_PROPERTIES_PANEL::valueChanged()
    if( aItem->Type() == PCB_TABLECELL_T )
        aCommit.Modify( aItem->GetParent(), nullptr, RECURSE_MODE::NO_RECURSE );
    else if( aItem->Type() == PCB_GENERATOR_T )
        aCommit.Modify( aItem, nullptr, RECURSE_MODE::RECURSE );
    else
        aCommit.Modify( aItem, nullptr, RECURSE_MODE::NO_RECURSE );
}


CHANGE_RESULT CHANGE_PARAMETERS::Apply( COMMIT& aCommit, const CHANGE_PARAMETER& aParam,
                                        const CHANGE_VALUE& aValue,
                                        const std::vector<BOARD_ITEM*>& aItems,
                                        bool aOverrideLocks ) const
{
    if( aParam.m_Special == SPECIAL::NETCLASS )
    {
        const wxString* netclass = std::get_if<wxString>( &aValue );
        return applyNetclass( netclass ? *netclass : wxString(), aItems );
    }

    CHANGE_RESULT         result;
    std::set<BOARD_ITEM*> done;

    for( BOARD_ITEM* item : aItems )
    {
        if( !item || !done.insert( item ).second )
            continue;

        std::vector<OPERATION> operations;

        if( !resolve( aParam, item, &aValue, operations ) )
        {
            result.m_NotApplicable++;
            continue;
        }

        if( !aOverrideLocks && IsLocked( aParam, item ) )
        {
            result.m_Locked++;
            continue;
        }

        if( !validate( aParam, aValue, item, operations, result.m_Message ) )
        {
            result.m_Invalid++;
            continue;
        }

        if( std::all_of( operations.begin(), operations.end(),
                         [&]( const OPERATION& aOperation )
                         {
                             return aOperation.IsUnchanged( item );
                         } ) )
        {
            result.m_Unchanged++;
            continue;
        }

        stage( aCommit, item );

        for( const OPERATION& operation : operations )
            operation.Execute( item );

        result.m_Changed++;
    }

    return result;
}


/// KiCad accepts holes which are larger than their pad, but nobody asks for one.
static bool holeExceedsPad( const BOARD_ITEM* aItem )
{
    if( aItem->Type() != PCB_PAD_T )
        return false;

    const PAD* pad = static_cast<const PAD*>( aItem );

    if( pad->GetAttribute() != PAD_ATTRIB::PTH || pad->GetShape( F_Cu ) == PAD_SHAPE::CUSTOM )
        return false;

    const VECTOR2I size = pad->GetSize( PADSTACK::ALL_LAYERS );

    return pad->GetDrillSize().x > size.x || pad->GetDrillSize().y > size.y;
}


/// Put the name of the parameter in front, unless the property has done so already.
static wxString namedError( const wxString& aLabel, const wxString& aError )
{
    return aError.Contains( wxT( ": " ) ) ? aError : wxString::Format( wxT( "%s: %s" ), aLabel, aError );
}


/// Items whose setters reach beyond the item itself, so that they cannot be tried on a copy.
static bool canTryOnCopy( const BOARD_ITEM* aItem )
{
    switch( aItem->Type() )
    {
    case PCB_GENERATOR_T:
    case PCB_GROUP_T:
    case PCB_TABLECELL_T:
    case PCB_3D_BODY_T:
        return false;

    default:
        return true;
    }
}


void CHANGE_RESULT::Add( const CHANGE_RESULT& aOther )
{
    m_Changed += aOther.m_Changed;
    m_Unchanged += aOther.m_Unchanged;
    m_NotApplicable += aOther.m_NotApplicable;
    m_Locked += aOther.m_Locked;
    m_Invalid += aOther.m_Invalid;
    m_Skipped.insert( aOther.m_Skipped.begin(), aOther.m_Skipped.end() );
    m_ProjectChanged |= aOther.m_ProjectChanged;

    if( !aOther.m_Message.IsEmpty() )
        m_Message = aOther.m_Message;
}


CHANGE_PARAMETERS::PLAN CHANGE_PARAMETERS::plan( const std::vector<CHANGE_ASSIGNMENT>& aAssignments,
                                                 BOARD_ITEM* aItem, bool aOverrideLocks,
                                                 std::vector<STEP>& aSteps, CHANGE_RESULT& aResult ) const
{
    std::vector<const CHANGE_ASSIGNMENT*> pending;
    std::unique_ptr<BOARD_ITEM>           copy;
    BOARD_ITEM*                           trial = aItem;
    bool                                  unlocks = false;
    bool                                  changes = false;

    for( const CHANGE_ASSIGNMENT& assignment : aAssignments )
    {
        const CHANGE_PARAMETER& param = *assignment.m_Params.front();

        if( param.m_Special == SPECIAL::NETCLASS )
            continue;

        // Unlocking makes the other changes possible, locking would prevent them
        if( param.m_Id == wxT( "locked" ) && assignment.m_Value == CHANGE_VALUE( false ) )
        {
            pending.insert( pending.begin(), &assignment );
            unlocks = param.BindingFor( aItem->Type() ) != nullptr;
        }
        else
        {
            pending.push_back( &assignment );
        }
    }

    std::stable_partition( pending.begin(), pending.end(),
                           []( const CHANGE_ASSIGNMENT* aAssignment )
                           {
                               return aAssignment->m_Params.front()->m_Id != wxT( "locked" )
                                      || aAssignment->m_Value != CHANGE_VALUE( true );
                           } );

    if( canTryOnCopy( aItem ) )
    {
        copy.reset( static_cast<BOARD_ITEM*>( aItem->Clone() ) );
        trial = copy.get();
    }

    // What is possible depends on the state of the item, and thereby on the other values.  So keep
    // going until nothing moves any more; whatever is still refused then is refused for good.
    for( bool progress = true; progress && !pending.empty(); )
    {
        progress = false;

        for( auto it = pending.begin(); it != pending.end(); )
        {
            const CHANGE_ASSIGNMENT& assignment = **it;
            std::vector<OPERATION>   operations;
            const CHANGE_PARAMETER*  param = nullptr;

            for( const CHANGE_PARAMETER* candidate : assignment.m_Params )
            {
                operations.clear();

                if( resolve( *candidate, trial, &assignment.m_Value, operations ) )
                {
                    param = candidate;
                    break;
                }
            }

            if( !param )
            {
                ++it;
                continue;
            }

            if( !aOverrideLocks && IsLocked( *param, trial ) && !( unlocks && !copy ) )
                return PLAN::LOCKED;

            wxString error;

            if( !validate( *param, assignment.m_Value, trial, operations, error ) )
            {
                ++it;
                continue;
            }

            for( const OPERATION& operation : operations )
            {
                changes |= !operation.IsUnchanged( trial );

                if( copy )
                    operation.Execute( trial );
            }

            aSteps.push_back( { param, assignment.m_Value } );
            it = pending.erase( it );
            progress = true;
        }
    }

    std::set<wxString> skipped;

    for( const CHANGE_ASSIGNMENT* assignment : pending )
    {
        bool applies = false;

        for( const CHANGE_PARAMETER* candidate : assignment->m_Params )
        {
            std::vector<OPERATION> operations;
            wxString               error;

            if( resolve( *candidate, trial, &assignment->m_Value, operations ) )
            {
                validate( *candidate, assignment->m_Value, trial, operations, error );
                aResult.m_Message = namedError( assignment->m_Label, error );
                applies = true;
                break;
            }
        }

        if( applies )
            return PLAN::INVALID;

        skipped.insert( assignment->m_Label );
    }

    // A value may have become impossible through one that came later
    if( copy )
    {
        for( const STEP& step : aSteps )
        {
            std::vector<OPERATION> operations;
            wxString               error;

            if( resolve( *step.m_Param, trial, &step.m_Value, operations )
                && !validate( *step.m_Param, step.m_Value, trial, operations, error ) )
            {
                aResult.m_Message = namedError( step.m_Param->m_Label, error );
                return PLAN::INVALID;
            }
        }

        if( holeExceedsPad( trial ) && !holeExceedsPad( aItem ) )
        {
            aResult.m_Message = _( "The hole would be larger than the pad." );
            return PLAN::INVALID;
        }
    }

    if( aSteps.empty() )
        return PLAN::NOT_APPLICABLE;

    aResult.m_Skipped.insert( skipped.begin(), skipped.end() );

    return changes ? PLAN::CHANGE : PLAN::UNCHANGED;
}


CHANGE_RESULT CHANGE_PARAMETERS::Apply( COMMIT& aCommit, const std::vector<CHANGE_ASSIGNMENT>& aAssignments,
                                        const std::vector<BOARD_ITEM*>& aItems, bool aOverrideLocks ) const
{
    CHANGE_RESULT           result;
    std::set<BOARD_ITEM*>   done;
    std::set<FOOTPRINT*>    renamed;
    const CHANGE_PARAMETER* netclassParam = nullptr;
    wxString                netclass;
    wxString                netclassLabel;

    for( const CHANGE_ASSIGNMENT& assignment : aAssignments )
    {
        wxCHECK( !assignment.m_Params.empty(), result );

        const CHANGE_PARAMETER* param = assignment.m_Params.front();

        if( param->m_Special == SPECIAL::NETCLASS )
        {
            const wxString* name = std::get_if<wxString>( &assignment.m_Value );
            const auto&     settings = m_board->GetDesignSettings().m_NetSettings;

            if( !name || !settings || ( *name != NETCLASS::Default && !settings->HasNetclass( *name ) ) )
            {
                result.m_Invalid = static_cast<int>( aItems.size() );
                result.m_Message = _( "There is no such net class." );
                return result;
            }

            netclassParam = param;
            netclass = *name;
            netclassLabel = assignment.m_Label;
        }
        else if( param->m_Special == SPECIAL::REFERENCE )
        {
            for( BOARD_ITEM* item : aItems )
            {
                if( item && Applies( *param, item ) )
                    renamed.insert( item->GetParentFootprint() ? item->GetParentFootprint()
                                                               : static_cast<FOOTPRINT*>( item ) );
            }
        }
    }

    if( renamed.size() > 1 )
    {
        result.m_Invalid = static_cast<int>( aItems.size() );
        result.m_Message = _( "Only one footprint at a time can get this reference designator." );
        return result;
    }

    for( BOARD_ITEM* item : aItems )
    {
        if( !item || !done.insert( item ).second )
            continue;

        std::vector<STEP> steps;
        PLAN              outcome = plan( aAssignments, item, aOverrideLocks, steps, result );

        switch( outcome )
        {
        case PLAN::LOCKED: result.m_Locked++; continue;
        case PLAN::INVALID: result.m_Invalid++; continue;
        default: break;
        }

        if( outcome == PLAN::CHANGE )
        {
            stage( aCommit, item );

            for( const STEP& step : steps )
            {
                std::vector<OPERATION> operations;

                if( resolve( *step.m_Param, item, &step.m_Value, operations ) )
                {
                    for( const OPERATION& operation : operations )
                        operation.Execute( item );
                }
            }
        }

        // Only now, as the net of the item may be one of the changes
        if( netclassParam )
        {
            if( Applies( *netclassParam, item ) )
            {
                CHANGE_RESULT assigned = applyNetclass( netclass, { item } );

                if( !assigned.m_Message.IsEmpty() )
                    result.m_Message = assigned.m_Message;

                if( assigned.m_Changed > 0 )
                {
                    result.m_ProjectChanged = true;
                    outcome = PLAN::CHANGE;
                }
                else if( outcome == PLAN::NOT_APPLICABLE )
                {
                    outcome = PLAN::UNCHANGED;
                }
            }
            else if( outcome != PLAN::NOT_APPLICABLE )
            {
                result.m_Skipped.insert( netclassLabel );
            }
        }

        if( outcome == PLAN::CHANGE )
            result.m_Changed++;
        else if( outcome == PLAN::UNCHANGED )
            result.m_Unchanged++;
        else
            result.m_NotApplicable++;
    }

    return result;
}


CHANGE_RESULT CHANGE_PARAMETERS::applyNetclass( const wxString&                 aNetclass,
                                                const std::vector<BOARD_ITEM*>& aItems ) const
{
    CHANGE_RESULT                 result;
    std::shared_ptr<NET_SETTINGS> settings = m_board->GetDesignSettings().m_NetSettings;
    const CHANGE_PARAMETER*       param = Find( wxT( "netclass" ) );
    std::set<NETINFO_ITEM*>       nets;

    if( !settings || ( aNetclass != NETCLASS::Default && !settings->HasNetclass( aNetclass ) ) )
    {
        result.m_Invalid = 1;
        result.m_Message = _( "There is no such net class." );
        return result;
    }

    for( BOARD_ITEM* item : aItems )
    {
        if( item && Applies( *param, item ) )
            nets.insert( static_cast<BOARD_CONNECTED_ITEM*>( item )->GetNet() );
        else
            result.m_NotApplicable++;
    }

    auto& assignments = settings->GetNetclassPatternAssignments();

    for( NETINFO_ITEM* net : nets )
    {
        const wxString name = net->GetNetname();
        bool           present = false;

        // Replace what was assigned to exactly this net before.  Patterns matching more nets
        // belong to the user, and stay.
        size_t removed = std::erase_if( assignments,
                [&]( const auto& aAssignment )
                {
                    if( aAssignment.first->GetPattern() != name )
                        return false;

                    if( aAssignment.second == aNetclass )
                    {
                        present = true;
                        return false;
                    }

                    return true;
                } );

        if( aNetclass != NETCLASS::Default && !present )
            settings->SetNetclassPatternAssignment( name, aNetclass );
        else if( removed == 0 )
        {
            result.m_Unchanged++;
            continue;
        }

        result.m_Changed++;
    }

    if( result.m_Changed == 0 )
        return result;

    settings->ClearAllCaches();
    m_board->SynchronizeNetsAndNetClasses( false );

    for( NETINFO_ITEM* net : nets )
    {
        const std::shared_ptr<NETCLASS> effective = settings->GetEffectiveNetClass( net->GetNetname() );

        if( effective && !effective->ContainsNetclassWithName( aNetclass ) )
        {
            result.m_Message = wxString::Format(
                    _( "Net %s stays in class %s because of a label or pattern." ),
                    UnescapeString( net->GetNetname() ), effective->GetHumanReadableName() );
        }
        else if( net->HasAutoGeneratedNetname() )
        {
            result.m_Message = wxString::Format(
                    _( "Net %s has no fixed name: the class is lost if the net is renamed." ),
                    UnescapeString( net->GetNetname() ) );
        }
    }

    return result;
}


/// Merge sizes that occur more than once; the net classes using them are listed together.
static std::vector<CHANGE_PREDEFINED_SIZE>
collectSizes( const BOARD_DESIGN_SETTINGS&                                       aSettings,
              const std::vector<std::pair<int, int>>&                            aBoardSizes,
              const std::function<std::pair<int, int>( const NETCLASS& aClass )>& aFromClass )
{
    std::map<std::pair<int, int>, wxString> sizes;

    for( const std::pair<int, int>& size : aBoardSizes )
        sizes.try_emplace( size );

    auto addClass =
            [&]( const NETCLASS& aClass, const wxString& aName )
            {
                auto [size, drill] = aFromClass( aClass );

                if( size <= 0 || drill < 0 )
                    return;

                wxString& source = sizes[{ size, drill }];

                if( !source.IsEmpty() )
                    source += wxT( ", " );

                source += aName;
            };

    if( aSettings.m_NetSettings )
    {
        if( aSettings.m_NetSettings->GetDefaultNetclass() )
            addClass( *aSettings.m_NetSettings->GetDefaultNetclass(), _( "Default" ) );

        for( const auto& [name, netclass] : aSettings.m_NetSettings->GetNetclasses() )
            addClass( *netclass, name );
    }

    std::vector<CHANGE_PREDEFINED_SIZE> result;

    for( const auto& [size, source] : sizes )
    {
        if( size.first > 0 )
            result.push_back( { size.first, size.second, source } );
    }

    return result;
}


std::vector<CHANGE_PREDEFINED_SIZE> CHANGE_PARAMETERS::PredefinedTrackWidths() const
{
    const BOARD_DESIGN_SETTINGS&     bds = m_board->GetDesignSettings();
    std::vector<std::pair<int, int>> sizes;

    // The first entry stands for the net class
    for( size_t ii = 1; ii < bds.m_TrackWidthList.size(); ++ii )
        sizes.emplace_back( bds.m_TrackWidthList[ii], 0 );

    return collectSizes( bds, sizes,
                         []( const NETCLASS& aClass )
                         {
                             return std::make_pair( aClass.GetTrackWidth(), 0 );
                         } );
}


std::vector<CHANGE_PREDEFINED_SIZE> CHANGE_PARAMETERS::PredefinedViaSizes() const
{
    const BOARD_DESIGN_SETTINGS&     bds = m_board->GetDesignSettings();
    std::vector<std::pair<int, int>> sizes;

    for( size_t ii = 1; ii < bds.m_ViasDimensionsList.size(); ++ii )
        sizes.emplace_back( bds.m_ViasDimensionsList[ii].m_Diameter, bds.m_ViasDimensionsList[ii].m_Drill );

    // A net class may leave one of both to the default class
    const NETCLASS* fallback = bds.m_NetSettings ? bds.m_NetSettings->GetDefaultNetclass().get() : nullptr;

    return collectSizes( bds, sizes,
                         [fallback]( const NETCLASS& aClass )
                         {
                             if( !aClass.HasViaDiameter() && !aClass.HasViaDrill() )
                                 return std::make_pair( 0, 0 );

                             return std::make_pair(
                                     aClass.HasViaDiameter() || !fallback ? aClass.GetViaDiameter()
                                                                          : fallback->GetViaDiameter(),
                                     aClass.HasViaDrill() || !fallback ? aClass.GetViaDrill()
                                                                       : fallback->GetViaDrill() );
                         } );
}


bool CHANGE_PARAMETERS::AcceptsCustomValue( const CHANGE_PARAMETER& aParam )
{
    switch( aParam.m_Kind )
    {
    case CHANGE_KIND::BOOLEAN:
    case CHANGE_KIND::ENUM:
    case CHANGE_KIND::STRING_ENUM:
    case CHANGE_KIND::LAYER:
    case CHANGE_KIND::NETCLASS:
        return false;

    case CHANGE_KIND::INTEGER:
        return aParam.m_Choices.empty();

    default:
        return true;
    }
}


std::vector<std::pair<wxString, CHANGE_VALUE>> CHANGE_PARAMETERS::Values( const CHANGE_PARAMETER& aParam ) const
{
    if( !aParam.m_Choices.empty() )
        return aParam.m_Choices;

    std::vector<std::pair<wxString, CHANGE_VALUE>> values;
    const BOARD_DESIGN_SETTINGS&                   bds = m_board->GetDesignSettings();
    const EDA_UNITS                                units = m_units->GetUserUnits();

    auto addNumbers =
            [&]( const std::vector<double>& aNumbers )
            {
                for( double number : aNumbers )
                    values.emplace_back( Format( aParam, number ), number );
            };

    if( aParam.m_Optional )
        values.emplace_back( _( "None (use inherited value)" ), std::monostate() );

    switch( aParam.m_Kind )
    {
    case CHANGE_KIND::BOOLEAN:
        values.emplace_back( _( "On" ), true );
        values.emplace_back( _( "Off" ), false );
        break;

    case CHANGE_KIND::LAYER:
    {
        LSET layers = m_board->GetEnabledLayers();

        if( aParam.m_CopperOnly )
            layers &= LSET::AllCuMask();

        if( aParam.m_OutsideOnly )
            layers &= LSET( { F_Cu, B_Cu } );

        for( PCB_LAYER_ID layer : layers.UIOrder() )
            values.emplace_back( m_board->GetLayerName( layer ), static_cast<long long>( layer ) );

        break;
    }

    case CHANGE_KIND::NETCLASS:
        values.emplace_back( _( "Default" ), wxString( NETCLASS::Default ) );

        if( bds.m_NetSettings )
        {
            for( const auto& [name, netclass] : bds.m_NetSettings->GetNetclasses() )
                values.emplace_back( name, name );
        }

        break;

    case CHANGE_KIND::NET:
        for( const auto& [code, net] : m_board->GetNetInfo().NetsByNetcode() )
        {
            wxString name = UnescapeString( net->GetNetname() );
            values.emplace_back( name.IsEmpty() ? _( "<no net>" ) : name, static_cast<long long>( code ) );
        }

        std::stable_sort( values.begin(), values.end(),
                          []( const auto& a, const auto& b )
                          {
                              return StrNumCmp( a.first, b.first, CMP_T::IGNORE_CASE ) < 0;
                          } );
        break;

    case CHANGE_KIND::DISTANCE:
    {
        std::set<int> sizes;
        bool          mils = units == EDA_UNITS::MILS || units == EDA_UNITS::INCH;

        auto addStandard =
                [&]( const std::vector<double>& aMillimetres, const std::vector<double>& aMils )
                {
                    for( double size : mils ? aMils : aMillimetres )
                        sizes.insert( mils ? pcbIUScale.MilsToIU( KiROUND( size ) ) : pcbIUScale.mmToIU( size ) );
                };

        if( aParam.m_Id == wxT( "width" ) )
        {
            // The first entry of these lists stands for the net class
            sizes.insert( bds.m_TrackWidthList.begin(), bds.m_TrackWidthList.end() );

            if( bds.m_NetSettings )
                sizes.insert( bds.m_NetSettings->GetDefaultNetclass()->GetTrackWidth() );

            sizes.insert( bds.GetLineThickness( F_SilkS ) );
            addStandard( { 0.1, 0.15, 0.2, 0.25, 0.3, 0.4, 0.5, 0.8, 1, 1.5, 2, 3 },
                         { 4, 5, 6, 8, 10, 12, 16, 20, 24, 32, 40, 50, 100 } );
        }
        else if( aParam.m_Id == wxT( "drill" ) || aParam.m_Id == wxT( "diameter" ) )
        {
            bool drill = aParam.m_Id == wxT( "drill" );

            for( const VIA_DIMENSION& via : bds.m_ViasDimensionsList )
                sizes.insert( drill ? via.m_Drill : via.m_Diameter );

            if( bds.m_NetSettings )
            {
                std::shared_ptr<NETCLASS> netclass = bds.m_NetSettings->GetDefaultNetclass();
                sizes.insert( drill ? netclass->GetViaDrill() : netclass->GetViaDiameter() );
            }

            if( drill )
                addStandard( { 0.2, 0.25, 0.3, 0.4, 0.5, 0.6, 0.8, 1, 1.2, 3.2 },
                             { 8, 10, 12, 13, 16, 20, 24, 32, 40, 125 } );
            else
                addStandard( { 0.4, 0.45, 0.5, 0.6, 0.8, 1, 1.2, 1.6, 2 },
                             { 16, 18, 20, 24, 30, 40, 50, 60, 80 } );
        }
        else if( aParam.m_Id == wxT( "size" ) )
        {
            for( PCB_LAYER_ID layer : { F_SilkS, F_Cu, F_Fab } )
                sizes.insert( bds.GetTextSize( layer ).y );

            addStandard( { 0.6, 0.8, 1, 1.27, 1.5, 1.778, 2, 2.54, 3 },
                         { 24, 32, 40, 50, 60, 70, 80, 100, 120 } );
        }
        else if( aParam.m_Id.StartsWith( wxT( "barcode/Margin" ) ) )
        {
            sizes.insert( pcbIUScale.mmToIU( 1 ) );
            addStandard( { 1.5, 2, 3 }, { 50, 80, 120 } );
        }
        else
        {
            const std::vector<wxString>& properties = aParam.m_Bindings.front().m_Properties;

            if( !properties.empty() && !mustBePositive( properties.front() ) )
                sizes.insert( 0 );

            addStandard( { 0.05, 0.1, 0.15, 0.2, 0.25, 0.3, 0.4, 0.5, 1, 2 },
                         { 2, 4, 6, 8, 10, 12, 16, 20, 40, 80 } );
        }

        bool allowZero = aParam.m_Id != wxT( "width" ) && aParam.m_Id != wxT( "drill" )
                         && aParam.m_Id != wxT( "diameter" ) && aParam.m_Id != wxT( "size" );

        for( int size : sizes )
        {
            if( size > 0 || ( size == 0 && allowZero ) )
                values.emplace_back( Format( aParam, static_cast<long long>( size ) ),
                                     static_cast<long long>( size ) );
        }

        break;
    }

    case CHANGE_KIND::ANGLE:
        addNumbers( { 0, 45, 90, 135, 180, 225, 270, 315 } );
        break;

    case CHANGE_KIND::RATIO:
        addNumbers( { -0.2, -0.1, -0.05, 0, 0.05, 0.1 } );
        break;

    case CHANGE_KIND::DOUBLE:
        if( aParam.m_Id.Contains( wxT( "Radius Ratio" ) ) || aParam.m_Id.Contains( wxT( "Chamfer" ) ) )
            addNumbers( { 0.05, 0.1, 0.15, 0.2, 0.25, 0.3, 0.4, 0.5 } );
        else
            addNumbers( { 0.25, 0.5, 0.75, 1 } );

        break;

    case CHANGE_KIND::INTEGER:
        if( aParam.m_Special == SPECIAL::TEXT_RATIO )
        {
            for( long long ratio : { 8, 10, 12, 15, 18, 20, 25 } )
                values.emplace_back( Format( aParam, ratio ), ratio );
        }
        else if( aParam.m_Id.Contains( wxT( "%" ) ) )
        {
            for( long long percentage : { 0, 25, 50, 75, 80, 100 } )
                values.emplace_back( Format( aParam, percentage ), percentage );
        }
        else
        {
            for( long long number = 0; number <= 6; ++number )
                values.emplace_back( Format( aParam, number ), number );
        }

        break;

    case CHANGE_KIND::FONT:
    {
        PCB_TEXT text( static_cast<BOARD_ITEM*>( m_board ) );

        if( const PROPERTY_BASE* property = findProperty( &text, wxT( "Font" ) ) )
        {
            wxPGChoices choices = property->GetChoices( &text );

            for( unsigned ii = 0; ii < choices.GetCount(); ++ii )
                values.emplace_back( choices.GetLabel( ii ), choices.GetLabel( ii ) );
        }

        break;
    }

    case CHANGE_KIND::COLOR:
        values.emplace_back( _( "Layer color" ), KIGFX::COLOR4D( KIGFX::COLOR4D::UNSPECIFIED ) );
        break;

    default:
        break;
    }

    return values;
}


wxString CHANGE_PARAMETERS::Format( const CHANGE_PARAMETER& aParam, const CHANGE_VALUE& aValue ) const
{
    if( std::holds_alternative<std::monostate>( aValue ) )
        return _( "none" );

    if( const bool* value = std::get_if<bool>( &aValue ) )
        return *value ? _( "On" ) : _( "Off" );

    if( const wxString* value = std::get_if<wxString>( &aValue ) )
        return *value;

    if( const KIGFX::COLOR4D* value = std::get_if<KIGFX::COLOR4D>( &aValue ) )
    {
        if( *value == KIGFX::COLOR4D::UNSPECIFIED )
            return _( "Layer color" );

        return value->ToCSSString();
    }

    for( const auto& [label, choice] : aParam.m_Choices )
    {
        if( choice == aValue )
            return label;
    }

    const double number = *asNumber( aValue );

    switch( aParam.m_Kind )
    {
    case CHANGE_KIND::DISTANCE:
        return m_units->StringFromValue( number, true );

    case CHANGE_KIND::AREA:
        return m_units->StringFromValue( number, true, EDA_DATA_TYPE::AREA );

    case CHANGE_KIND::TIME:
        return m_units->StringFromValue( number, true, EDA_DATA_TYPE::TIME );

    case CHANGE_KIND::ANGLE:
        return m_units->StringFromValue( EDA_ANGLE( number, DEGREES_T ), true );

    case CHANGE_KIND::RATIO:
        return wxString::Format( wxT( "%g%%" ), number * 100.0 );

    case CHANGE_KIND::LAYER:
        return m_board->GetLayerName( ToLAYER_ID( static_cast<int>( number ) ) );

    case CHANGE_KIND::NET:
    {
        NETINFO_ITEM* net = m_board->FindNet( static_cast<int>( number ) );

        if( !net || net->GetNetname().IsEmpty() )
            return _( "<no net>" );

        return UnescapeString( net->GetNetname() );
    }

    case CHANGE_KIND::INTEGER:
        if( aParam.m_Special == SPECIAL::TEXT_RATIO )
            return wxString::Format( wxT( "%g%%" ), number );

        KI_FALLTHROUGH;

    default:
        return wxString::Format( wxT( "%g" ), number );
    }
}


std::optional<CHANGE_VALUE> CHANGE_PARAMETERS::Parse( const CHANGE_PARAMETER& aParam, const wxString& aText,
                                                      wxString* aError ) const
{
    auto fail =
            [&]( const wxString& aMessage ) -> std::optional<CHANGE_VALUE>
            {
                if( aError )
                    *aError = aMessage;

                return std::nullopt;
            };

    if( aParam.m_Kind == CHANGE_KIND::STRING || aParam.m_Kind == CHANGE_KIND::FONT )
        return CHANGE_VALUE( aText );

    wxString text = aText;
    text.Trim( true ).Trim( false );

    if( text.IsEmpty() )
    {
        if( aParam.m_Optional )
            return CHANGE_VALUE( std::monostate() );

        return fail( _( "A value is required." ) );
    }

    // The unit conversion reads anything it does not understand as zero
    wxString digits = text;

    if( digits.StartsWith( wxT( "-" ) ) || digits.StartsWith( wxT( "+" ) ) )
        digits = digits.Mid( 1 );

    if( digits.StartsWith( wxT( "." ) ) || digits.StartsWith( wxT( "," ) ) )
        digits = digits.Mid( 1 );

    if( digits.IsEmpty() || !wxIsdigit( digits[0] ) )
        return fail( wxString::Format( _( "'%s' is not a number." ), text ) );

    auto toInteger =
            [&]( double aValue ) -> std::optional<CHANGE_VALUE>
            {
                double limit = aParam.m_Kind == CHANGE_KIND::AREA ? 9e18 : INT_MAX;

                if( !std::isfinite( aValue ) || std::abs( aValue ) > limit )
                    return fail( _( "The value is too large." ) );

                return CHANGE_VALUE( static_cast<long long>( std::llround( aValue ) ) );
            };

    auto fromUnits =
            [&]( EDA_DATA_TYPE aType )
            {
                return EDA_UNIT_UTILS::UI::DoubleValueFromString( m_units->GetIuScale(),
                                                                  m_units->GetUnitsFromType( aType ),
                                                                  text, aType );
            };

    switch( aParam.m_Kind )
    {
    case CHANGE_KIND::DISTANCE:
        return toInteger( fromUnits( EDA_DATA_TYPE::DISTANCE ) );

    case CHANGE_KIND::AREA:
        return toInteger( fromUnits( EDA_DATA_TYPE::AREA ) );

    case CHANGE_KIND::TIME:
        return toInteger( fromUnits( EDA_DATA_TYPE::TIME ) );

    case CHANGE_KIND::ANGLE:
        return CHANGE_VALUE( m_units->AngleValueFromString( text ).AsDegrees() );

    default:
        break;
    }

    if( text.EndsWith( wxT( "%" ) ) )
        text.RemoveLast().Trim( true );

    text.Replace( wxT( "," ), wxT( "." ) );

    double number = 0.0;

    if( !text.ToCDouble( &number ) )
        return fail( wxString::Format( _( "'%s' is not a number." ), aText ) );

    if( aParam.m_Kind == CHANGE_KIND::RATIO )
        return CHANGE_VALUE( number / 100.0 );

    if( aParam.m_Kind == CHANGE_KIND::DOUBLE )
        return CHANGE_VALUE( number );

    if( number != std::floor( number ) )
        return fail( _( "A whole number is required." ) );

    return toInteger( number );
}

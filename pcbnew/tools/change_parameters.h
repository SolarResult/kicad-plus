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

#ifndef CHANGE_PARAMETERS_H
#define CHANGE_PARAMETERS_H

#include <map>
#include <memory>
#include <optional>
#include <set>
#include <variant>
#include <vector>

#include <wx/string.h>

#include <core/typeinfo.h>
#include <gal/color4d.h>
#include <layer_ids.h>

class BOARD;
class BOARD_ITEM;
class COMMIT;
class PROPERTY_BASE;
class UNITS_PROVIDER;


/// How the value of a change parameter is presented, entered and converted.
enum class CHANGE_KIND
{
    BOOLEAN,
    INTEGER,
    DOUBLE,
    DISTANCE,       ///< Internal units
    AREA,           ///< Internal units squared
    TIME,           ///< Internal time units
    ANGLE,          ///< Degrees
    RATIO,          ///< Stored as a fraction, shown as a percentage
    STRING,
    STRING_ENUM,    ///< A string out of a fixed set
    FONT,
    ENUM,
    LAYER,
    NET,            ///< Net code
    NETCLASS,       ///< Net class name; applied to the net, not to the item
    COLOR
};


/**
 * The value to apply.  A monostate means "no value", which removes a local override from
 * properties that can be unset.  Enums, layers, nets and all lengths are stored as long long;
 * angles (in degrees), ratios and plain floating point values as double.
 */
using CHANGE_VALUE = std::variant<std::monostate, bool, long long, double, wxString, KIGFX::COLOR4D>;


/// The properties a parameter maps to for a set of item types.
struct CHANGE_BINDING
{
    std::vector<KICAD_T>  m_Types;
    std::vector<wxString> m_Properties;

    /// True if the binding covers everything the properties can do, so that there is no need to
    /// offer them again in the menu of the item type.
    bool                  m_Complete = true;
};


struct CHANGE_PARAMETER
{
    enum class SPECIAL
    {
        NONE,
        DRILL,          ///< Round holes: both axes at once
        DIAMETER,       ///< Vias, and pads which are as wide as they are high
        TEXT_RATIO,     ///< Stroke width as a percentage of the text height
        FIELD,          ///< A footprint field, named by m_FieldName
        REFERENCE,      ///< The reference designator, which has to stay unique
        NETCLASS
    };

    const CHANGE_BINDING* BindingFor( KICAD_T aType ) const;

    wxString                    m_Id;       ///< Stable and untranslated
    wxString                    m_Label;    ///< Translated
    wxString                    m_Family;   ///< Item type menu it belongs to; empty if shared
    wxString                    m_Group;    ///< Translated property group, for nested menus
    CHANGE_KIND                 m_Kind = CHANGE_KIND::STRING;
    bool                        m_Optional = false;     ///< Accepts "no value"
    bool                        m_CopperOnly = false;   ///< Restrict layer choices to copper
    bool                        m_OutsideOnly = false;  ///< Restrict layer choices to top and bottom
    SPECIAL                     m_Special = SPECIAL::NONE;
    wxString                    m_FieldName;
    std::vector<CHANGE_BINDING> m_Bindings;

    /// Fixed set of values for ENUM and STRING_ENUM.
    std::vector<std::pair<wxString, CHANGE_VALUE>> m_Choices;
};


/// A group of item types sharing one submenu.
struct CHANGE_FAMILY
{
    wxString             m_Key;
    wxString             m_Label;       ///< Translated
    std::vector<KICAD_T> m_Types;
    bool                 m_Common;      ///< Shown directly in the main menu
};


struct CHANGE_RESULT
{
    int                m_Changed = 0;
    int                m_Unchanged = 0; ///< Already had the requested value
    int                m_NotApplicable = 0;
    int                m_Locked = 0;
    int                m_Invalid = 0;
    wxString           m_Message;       ///< Reason for the last refusal, or a warning

    // Only used if several parameters are applied at once
    std::set<wxString> m_Skipped;       ///< Labels of parameters some item does not have
    bool               m_ProjectChanged = false; ///< Net classes changed; they are not in the commit

    void Add( const CHANGE_RESULT& aOther );
};


/// One value to apply together with others.
struct CHANGE_ASSIGNMENT
{
    wxString                             m_Label;
    std::vector<const CHANGE_PARAMETER*> m_Params; ///< Alternatives: the first one that applies is used
    CHANGE_VALUE                         m_Value;
};


/// A size from the board setup or from a net class.
struct CHANGE_PREDEFINED_SIZE
{
    int      m_Size = 0;
    int      m_Drill = 0;   ///< Vias only
    wxString m_Source;      ///< Net classes using this size; empty for the lists of the board setup
};


/**
 * The logic behind the Change tool: which parameters exist, which items they apply to, and how
 * to convert and apply their values.  Knows nothing about the user interface.
 */
class CHANGE_PARAMETERS
{
public:
    CHANGE_PARAMETERS( BOARD* aBoard, UNITS_PROVIDER* aUnits );
    ~CHANGE_PARAMETERS();

    static std::vector<CHANGE_FAMILY> Families();

    /// Parameters shared between item types, in menu order.
    const std::vector<CHANGE_PARAMETER>& Shared() const { return m_shared; }

    /// Parameters which only make sense for one family of items.
    const std::vector<CHANGE_PARAMETER>& Specific() const { return m_specific; }

    const CHANGE_PARAMETER* Find( const wxString& aId ) const;

    /**
     * Why a writable property is deliberately not offered.
     * @return an empty string if the property is not excluded.
     */
    static wxString ExclusionReason( const PROPERTY_BASE* aProperty, KICAD_T aType );

    /// Sample items of a family, in enough variants to make every usable property available.
    static std::vector<std::shared_ptr<BOARD_ITEM>> Prototypes( const wxString& aFamily,
                                                                BOARD* aBoard );

    /// @return true if \a aParam can be changed on \a aItem in its current state.
    bool Applies( const CHANGE_PARAMETER& aParam, BOARD_ITEM* aItem ) const;

    /// @return true if \a aParam can be set to \a aValue on \a aItem.  Does not consider locks.
    bool Accepts( const CHANGE_PARAMETER& aParam, const CHANGE_VALUE& aValue,
                  BOARD_ITEM* aItem ) const;

    /// @return true if a lock prevents \a aParam from being changed on \a aItem.
    static bool IsLocked( const CHANGE_PARAMETER& aParam, const BOARD_ITEM* aItem );

    /**
     * Turn a group of items into the list of items to change.
     *
     * Groups are replaced by their members.  A footprint stands for its fields and texts if the
     * footprint itself cannot take the value.  It never stands for its pads, as that
     * would silently modify the land patterns.
     */
    std::vector<BOARD_ITEM*> Expand( const CHANGE_PARAMETER& aParam, const CHANGE_VALUE& aValue,
                                     const std::vector<BOARD_ITEM*>& aItems ) const;

    /**
     * Apply a value to a number of items, staging every item which really changes in \a aCommit.
     *
     * The caller must keep a PROPERTY_COMMIT_HANDLER alive and push the commit.  Net classes are
     * project settings and therefore not part of the commit.
     */
    CHANGE_RESULT Apply( COMMIT& aCommit, const CHANGE_PARAMETER& aParam,
                         const CHANGE_VALUE& aValue, const std::vector<BOARD_ITEM*>& aItems,
                         bool aOverrideLocks = false ) const;

    /**
     * Apply several values to each of the items, all or nothing per item.
     *
     * The values are judged together: a via may get a larger drill and a larger diameter at once,
     * whatever the order.  Parameters the item does not have are skipped and reported.
     */
    CHANGE_RESULT Apply( COMMIT& aCommit, const std::vector<CHANGE_ASSIGNMENT>& aAssignments,
                         const std::vector<BOARD_ITEM*>& aItems, bool aOverrideLocks = false ) const;

    /// Track widths of the board setup and the net classes, ascending.
    std::vector<CHANGE_PREDEFINED_SIZE> PredefinedTrackWidths() const;

    /// Via sizes of the board setup and the net classes, ascending.
    std::vector<CHANGE_PREDEFINED_SIZE> PredefinedViaSizes() const;

    /// Values to offer in the menu.
    std::vector<std::pair<wxString, CHANGE_VALUE>> Values( const CHANGE_PARAMETER& aParam ) const;

    /// @return true if values outside of Values() can be entered.
    static bool AcceptsCustomValue( const CHANGE_PARAMETER& aParam );

    wxString Format( const CHANGE_PARAMETER& aParam, const CHANGE_VALUE& aValue ) const;

    /**
     * Convert user input, in user units unless a unit is given.
     * @return no value (and a message in \a aError) if the text cannot be converted.
     */
    std::optional<CHANGE_VALUE> Parse( const CHANGE_PARAMETER& aParam, const wxString& aText,
                                       wxString* aError = nullptr ) const;

private:
    struct OPERATION;

    /// A parameter chosen from an assignment, in the order in which it can be executed.
    struct STEP
    {
        const CHANGE_PARAMETER* m_Param;
        CHANGE_VALUE            m_Value;
    };

    enum class PLAN
    {
        CHANGE,
        UNCHANGED,
        NOT_APPLICABLE,
        LOCKED,
        INVALID
    };

    PLAN plan( const std::vector<CHANGE_ASSIGNMENT>& aAssignments, BOARD_ITEM* aItem,
               bool aOverrideLocks, std::vector<STEP>& aSteps, CHANGE_RESULT& aResult ) const;

    /// Check everything \a aOperations would do with \a aItem in its current state.
    bool validate( const CHANGE_PARAMETER& aParam, const CHANGE_VALUE& aValue, BOARD_ITEM* aItem,
                   const std::vector<OPERATION>& aOperations, wxString& aError ) const;

    static void stage( COMMIT& aCommit, BOARD_ITEM* aItem );

    void buildShared();
    void buildSpecific();

    const PROPERTY_BASE* prototypeProperty( KICAD_T aType, const wxString& aName ) const;

    bool resolve( const CHANGE_PARAMETER& aParam, BOARD_ITEM* aItem, const CHANGE_VALUE* aValue,
                  std::vector<OPERATION>& aOperations ) const;

    bool validate( BOARD_ITEM* aItem, const OPERATION& aOperation, wxString& aError ) const;

    CHANGE_RESULT applyNetclass( const wxString& aNetclass,
                                 const std::vector<BOARD_ITEM*>& aItems ) const;

private:
    BOARD*                                                          m_board;
    UNITS_PROVIDER*                                                 m_units;
    std::map<wxString, std::vector<std::shared_ptr<BOARD_ITEM>>>    m_prototypes;
    std::vector<CHANGE_PARAMETER>                                   m_shared;
    std::vector<CHANGE_PARAMETER>                                   m_specific;
};

#endif // CHANGE_PARAMETERS_H

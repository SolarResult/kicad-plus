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
#include "dialog_change.h"

#include <wx/button.h>
#include <wx/checkbox.h>
#include <wx/choice.h>
#include <wx/combobox.h>
#include <wx/listbox.h>
#include <wx/panel.h>
#include <wx/scrolwin.h>
#include <wx/sizer.h>
#include <wx/statline.h>
#include <wx/stattext.h>
#include <wx/textctrl.h>
#include <wx/weakref.h>
#include <wx/wupdlock.h>

#include <board.h>
#include <kiway.h>
#include <pcb_base_edit_frame.h>
#include <pcb_draw_panel_gal.h>
#include <pcb_layer_box_selector.h>
#include <pgm_base.h>
#include <settings/common_settings.h>
#include <settings/common_settings_internals.h>
#include <widgets/color_swatch.h>
#include <widgets/net_selector.h>


// Also the key under which the position is stored, so it is not translated
static const std::string DIALOG_KEY = "Change";


static wxString controlLabel( const wxString& aText )
{
    wxString label = aText;
    label.Replace( wxT( "&" ), wxT( "&&" ) );
    return label;
}


DIALOG_CHANGE::DIALOG_CHANGE( PCB_BASE_EDIT_FRAME* aFrame, CHANGE_ENTRIES& aEntries, wxString& aTabKey,
                              std::function<void()> aOnClose ) :
        DIALOG_SHIM( aFrame, wxID_ANY, _( "Change" ), wxDefaultPosition, wxDefaultSize,
                     wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER ),
        m_frame( aFrame ),
        m_entries( aEntries ),
        m_tabKey( aTabKey ),
        m_onClose( std::move( aOnClose ) ),
        m_contents( nullptr ),
        m_tabList( nullptr ),
        m_result( nullptr ),
        m_updating( false ),
        m_listUsed( false )
{
    m_hash_key = DIALOG_KEY;

    // Only the position is kept between sessions: ticks from last week would be a trap
    OptOut( this );

    // This dialog does not block anything: other windows may be used, and must not close it
    if( HasKiway() )
        Kiway().SetBlockingDialog( nullptr );

    wxBoxSizer* mainSizer = new wxBoxSizer( wxVERTICAL );

    wxStaticText* hint = new wxStaticText( this, wxID_ANY,
                                           _( "Tick what to change, then click the objects on the board." ) );
    mainSizer->Add( hint, 0, wxLEFT | wxRIGHT | wxTOP, 10 );

    m_contents = new wxPanel( this );
    m_contents->SetSizer( new wxBoxSizer( wxHORIZONTAL ) );
    mainSizer->Add( m_contents, 1, wxEXPAND | wxALL, 5 );

    m_result = new wxStaticText( this, wxID_ANY, wxEmptyString, wxDefaultPosition, wxDefaultSize,
                                 wxST_ELLIPSIZE_END | wxST_NO_AUTORESIZE );
    mainSizer->Add( m_result, 0, wxEXPAND | wxLEFT | wxRIGHT, 10 );

    wxBoxSizer* buttonSizer = new wxBoxSizer( wxHORIZONTAL );
    wxButton*   untick = new wxButton( this, wxID_ANY, _( "Untick All" ) );
    wxButton*   close = new wxButton( this, wxID_CANCEL, _( "Close" ) );

    untick->SetToolTip( _( "Untick everything on this tab; the values stay" ) );
    buttonSizer->Add( untick, 0, wxALL, 5 );
    buttonSizer->AddStretchSpacer();
    buttonSizer->Add( close, 0, wxALL, 5 );
    mainSizer->Add( buttonSizer, 0, wxEXPAND | wxALL, 5 );

    SetSizer( mainSizer );
    buildContents();

    SetMinSize( FromDIP( wxSize( 420, 300 ) ) );
    SetSize( FromDIP( wxSize( 600, 600 ) ) );

    untick->Bind( wxEVT_BUTTON, &DIALOG_CHANGE::onUntickAll, this );
    close->Bind( wxEVT_BUTTON, [this]( wxCommandEvent& ) { onClose(); } );

    // Ctrl+enter; there is nothing to confirm
    Bind( wxEVT_BUTTON, []( wxCommandEvent& ) {}, wxID_OK );
    Bind( wxEVT_CLOSE_WINDOW, [this]( wxCloseEvent& ) { onClose(); } );
    Bind( wxEVT_ACTIVATE, &DIALOG_CHANGE::onActivate, this );
    m_frame->Bind( EDA_EVT_UNITS_CHANGED, &DIALOG_CHANGE::onUnitsChanged, this );
}


DIALOG_CHANGE::~DIALOG_CHANGE()
{
    m_frame->Unbind( EDA_EVT_UNITS_CHANGED, &DIALOG_CHANGE::onUnitsChanged, this );
}


void DIALOG_CHANGE::PlaceInitially()
{
    if( COMMON_SETTINGS* settings = Pgm().GetCommonSettings() )
    {
        const auto& dialogs = settings->CsInternals().m_dialogControlValues;
        auto        it = dialogs.find( DIALOG_KEY );

        if( it != dialogs.end() && it->second.contains( "__geometry" ) )
            return;
    }

    // Clear of the toolbar, as its button closes the dialog again
    wxRect canvas = m_frame->GetCanvas()->GetScreenRect();

    SetPosition( wxPoint( canvas.GetRight() - GetSize().x - FromDIP( 10 ), canvas.y + FromDIP( 10 ) ) );
}


const CHANGE_TAB* DIALOG_CHANGE::ActiveTab() const
{
    int page = m_tabList->GetSelection();

    return page >= 0 ? &m_form->Tabs()[page] : nullptr;
}


void DIALOG_CHANGE::buildContents()
{
    wxWindowUpdateLocker lock( this );
    wxSizer*             sizer = m_contents->GetSizer();

    m_updating = true;
    sizer->Clear( true );
    m_rows.clear();
    m_predefined.clear();
    m_pages.clear();

    m_signature = CHANGE_FORM::Signature( m_frame->GetBoard(), m_frame );
    m_form = std::make_unique<CHANGE_FORM>( m_frame->GetBoard(), m_frame, m_entries );
    m_tabList = new wxListBox( m_contents, wxID_ANY, wxDefaultPosition, FromDIP( wxSize( 125, -1 ) ), 0,
                               nullptr, wxLB_SINGLE | wxLB_NEEDED_SB );

    sizer->Add( m_tabList, 0, wxEXPAND | wxRIGHT, 5 );

    // A page is built when it is first shown: all of them together take a noticeable time
    m_pages.resize( m_form->Tabs().size(), nullptr );

    int front = 0;

    for( size_t ii = 0; ii < m_form->Tabs().size(); ++ii )
    {
        m_tabList->Append( m_form->Tabs()[ii].m_Label );

        if( m_form->Tabs()[ii].m_Key == m_tabKey )
            front = static_cast<int>( ii );
    }

    m_tabList->Bind( wxEVT_LISTBOX,
                     [this]( wxCommandEvent& aEvent )
                     {
                         if( aEvent.GetSelection() >= 0 )
                             selectTab( aEvent.GetSelection() );
                     } );

    m_tabList->SetSelection( front );
    selectTab( front );
    updateTabTitles();
    Layout();
    m_updating = false;
}


void DIALOG_CHANGE::selectTab( int aIndex )
{
    wxWindowUpdateLocker lock( this );

    if( !m_pages[aIndex] )
    {
        const bool wasUpdating = m_updating;

        // Filling the controls is not a change by the user
        m_updating = true;
        m_pages[aIndex] = buildPage( m_form->Tabs()[aIndex] );
        m_updating = wasUpdating;
    }

    for( size_t ii = 0; ii < m_pages.size(); ++ii )
    {
        if( m_pages[ii] )
            m_pages[ii]->Show( static_cast<int>( ii ) == aIndex );
    }

    m_contents->Layout();
    m_tabKey = m_form->Tabs()[aIndex].m_Key;
}


wxWindow* DIALOG_CHANGE::buildPage( const CHANGE_TAB& aTab )
{
    // A wxSimplebook would focus every page it gets, and take the hotkeys from the canvas
    wxScrolledWindow* page = new wxScrolledWindow( m_contents, wxID_ANY, wxDefaultPosition, wxDefaultSize,
                                                   wxVSCROLL | wxTAB_TRAVERSAL | wxBORDER_THEME );
    wxBoxSizer*       sizer = new wxBoxSizer( wxVERTICAL );

    addPredefined( aTab, page, sizer );

    for( const CHANGE_SECTION& section : aTab.m_Sections )
    {
        if( !section.m_Title.IsEmpty() )
        {
            wxStaticText* title = new wxStaticText( page, wxID_ANY, controlLabel( section.m_Title ) );

            title->SetFont( title->GetFont().Bold() );
            sizer->Add( title, 0, wxLEFT | wxRIGHT | wxTOP, 10 );
            sizer->Add( new wxStaticLine( page ), 0, wxEXPAND | wxLEFT | wxRIGHT | wxTOP, 5 );
        }

        wxFlexGridSizer* grid = new wxFlexGridSizer( 2, FromDIP( 4 ), FromDIP( 10 ) );
        grid->AddGrowableCol( 1 );

        for( const CHANGE_ROW& row : section.m_Rows )
        {
            auto controls = std::make_unique<ROW_CONTROLS>();

            controls->m_Tab = &aTab;
            controls->m_Row = &row;
            controls->m_Tick = new wxCheckBox( page, wxID_ANY, controlLabel( row.m_Label ) );

            // Long names would leave no room for the values
            controls->m_Tick->SetMinSize( FromDIP( wxSize( 230, -1 ) ) );
            controls->m_Tick->SetToolTip( row.m_Label );
            createControl( *controls, page );

            if( row.Param().m_Kind == CHANGE_KIND::NETCLASS )
                controls->m_Control->SetToolTip( _( "Assigned to the net of the object; undo does not revert it" ) );

            controls->m_Tick->Bind( wxEVT_CHECKBOX,
                                    [this, line = controls.get()]( wxCommandEvent& aEvent )
                                    {
                                        m_form->SetTicked( *line->m_Row, aEvent.IsChecked() );
                                        showPredefined( *line->m_Tab );
                                        updateTabTitles();
                                    } );

            grid->Add( controls->m_Tick, 0, wxALIGN_CENTER_VERTICAL );
            grid->Add( controls->m_Control, 0, wxEXPAND | wxALIGN_CENTER_VERTICAL );

            showEntry( *controls );
            m_rows.push_back( std::move( controls ) );
        }

        sizer->Add( grid, 0, wxEXPAND | wxALL, 10 );
    }

    page->SetSizer( sizer );
    page->SetScrollRate( 0, FromDIP( 12 ) );
    page->FitInside();

    page->Hide();
    m_contents->GetSizer()->Add( page, 1, wxEXPAND );
    showPredefined( aTab );
    return page;
}


void DIALOG_CHANGE::addPredefined( const CHANGE_TAB& aTab, wxWindow* aPage, wxSizer* aSizer )
{
    const bool isTrack = aTab.m_Key == wxT( "track" );

    if( !isTrack && aTab.m_Key != wxT( "via" ) )
        return;

    const CHANGE_ROW* size = aTab.Find( isTrack ? wxT( "track:width" ) : wxT( "via:diameter" ) );
    const CHANGE_ROW* drill = isTrack ? nullptr : aTab.Find( wxT( "via:drill" ) );

    wxCHECK_RET( size && ( isTrack || drill ), wxT( "Missing size" ) );

    std::vector<CHANGE_PREDEFINED_SIZE> sizes = isTrack ? m_form->Parameters().PredefinedTrackWidths()
                                                        : m_form->Parameters().PredefinedViaSizes();
    wxArrayString                       labels;

    for( const CHANGE_PREDEFINED_SIZE& entry : sizes )
    {
        wxString label = m_frame->StringFromValue( entry.m_Size, true );

        if( !isTrack )
            label += wxT( " / " ) + m_frame->StringFromValue( entry.m_Drill, true );

        if( !entry.m_Source.IsEmpty() )
            label += wxString::Format( wxT( "   (%s: %s)" ), _( "net class" ), entry.m_Source );

        labels.Add( label );
    }

    wxStaticText* title = new wxStaticText( aPage, wxID_ANY,
                                            isTrack ? _( "Predefined widths" )
                                                    : _( "Predefined sizes (diameter / hole)" ) );
    wxListBox*    list = new wxListBox( aPage, wxID_ANY, wxDefaultPosition,
                                        FromDIP( wxSize( -1, 150 ) ), labels, wxLB_SINGLE );

    title->SetFont( title->GetFont().Bold() );
    aSizer->Add( title, 0, wxLEFT | wxRIGHT | wxTOP, 10 );
    aSizer->Add( list, 0, wxEXPAND | wxLEFT | wxRIGHT | wxTOP, 10 );

    // GTK selects the first line by itself when the list is shown or gets the focus.  That must not
    // tick anything, so only believe a selection after a click or a key.
    list->Bind( wxEVT_LEFT_DOWN,
                [this]( wxMouseEvent& aEvent )
                {
                    m_listUsed = true;
                    aEvent.Skip();
                } );
    list->Bind( wxEVT_KEY_DOWN,
                [this]( wxKeyEvent& aEvent )
                {
                    m_listUsed = aEvent.GetKeyCode() != WXK_TAB;
                    aEvent.Skip();
                } );
    list->Bind( wxEVT_KILL_FOCUS,
                [this]( wxFocusEvent& aEvent )
                {
                    m_listUsed = false;
                    aEvent.Skip();
                } );

    list->Bind( wxEVT_LISTBOX,
                [this, size, drill, key = aTab.m_Key]( wxCommandEvent& aEvent )
                {
                    const auto& entries = m_predefined[key].second;
                    int         index = aEvent.GetSelection();

                    if( m_updating || index < 0 || index >= static_cast<int>( entries.size() ) )
                        return;

                    if( !m_listUsed )
                    {
                        CallAfter( [this, key]()
                                   {
                                       if( const CHANGE_TAB* tab = m_form->FindTab( key ) )
                                           showPredefined( *tab );
                                   } );
                        return;
                    }

                    m_form->SetValue( *size, static_cast<long long>( entries[index].m_Size ) );

                    if( drill )
                        m_form->SetValue( *drill, static_cast<long long>( entries[index].m_Drill ) );

                    for( const std::unique_ptr<ROW_CONTROLS>& row : m_rows )
                    {
                        if( row->m_Row == size || row->m_Row == drill )
                            showEntry( *row );
                    }

                    updateTabTitles();
                } );

    m_predefined[aTab.m_Key] = { list, std::move( sizes ) };
}


void DIALOG_CHANGE::createControl( ROW_CONTROLS& aRow, wxWindow* aParent )
{
    const CHANGE_PARAMETER& param = aRow.m_Row->Param();
    ROW_CONTROLS*           row = &aRow;

    // Turning the wheel is meant for the page.  Changing a value that way would go unnoticed.
    auto forwardWheel =
            [aParent]( wxWindow* aControl )
            {
                aControl->Bind( wxEVT_MOUSEWHEEL,
                                [aParent]( wxMouseEvent& aEvent )
                                {
                                    wxMouseEvent event( aEvent );
                                    event.SetEventObject( aParent );
                                    aParent->GetEventHandler()->ProcessEvent( event );
                                } );
            };

    switch( param.m_Kind )
    {
    case CHANGE_KIND::LAYER:
    {
        PCB_LAYER_BOX_SELECTOR* layers = new PCB_LAYER_BOX_SELECTOR( aParent, wxID_ANY );
        LSET                    allowed;

        for( const auto& [label, value] : m_form->Parameters().Values( param ) )
        {
            if( const long long* layer = std::get_if<long long>( &value ) )
                allowed.set( static_cast<size_t>( *layer ) );
        }

        layers->SetLayersHotkeys( false );
        layers->SetBoardFrame( m_frame );
        layers->SetNotAllowedLayerSet( ~allowed );
        layers->Resync();
        layers->SetSelection( wxNOT_FOUND );
        layers->Bind( wxEVT_COMBOBOX,
                      [this, row, layers]( wxCommandEvent& )
                      {
                          setValue( *row, static_cast<long long>( layers->GetLayerSelection() ) );
                      } );
        forwardWheel( layers );
        aRow.m_Control = layers;
        break;
    }

    case CHANGE_KIND::NET:
    {
        NET_SELECTOR* nets = new NET_SELECTOR( aParent, wxID_ANY );

        nets->SetIndeterminateString( wxT( " " ) );
        nets->SetNetInfo( &m_frame->GetBoard()->GetNetInfo() );
        nets->SetIndeterminate();
        nets->Bind( FILTERED_ITEM_SELECTED,
                    [this, row, nets]( wxCommandEvent& )
                    {
                        if( !nets->IsIndeterminate() )
                            setValue( *row, static_cast<long long>( nets->GetSelectedNetcode() ) );
                    } );
        aRow.m_Control = nets;
        break;
    }

    case CHANGE_KIND::COLOR:
    {
        COLOR_SWATCH* swatch = new COLOR_SWATCH( aParent, KIGFX::COLOR4D::UNSPECIFIED, wxID_ANY,
                                                 KIGFX::COLOR4D::UNSPECIFIED, KIGFX::COLOR4D::UNSPECIFIED,
                                                 SWATCH_MEDIUM, true );

        swatch->Bind( COLOR_SWATCH_CHANGED,
                      [this, row, swatch]( wxCommandEvent& )
                      {
                          setValue( *row, swatch->GetSwatchColor() );
                      } );
        aRow.m_Control = swatch;
        break;
    }

    case CHANGE_KIND::STRING:
    {
        const bool  multiline = param.m_Id == wxT( "text" );
        wxTextCtrl* text = new wxTextCtrl( aParent, wxID_ANY, wxEmptyString, wxDefaultPosition,
                                           multiline ? FromDIP( wxSize( -1, 60 ) ) : wxDefaultSize,
                                           multiline ? wxTE_MULTILINE : 0 );

        text->Bind( wxEVT_TEXT,
                    [this, row, text]( wxCommandEvent& aEvent )
                    {
                        setValue( *row, text->GetValue() );
                        aEvent.Skip();
                    } );
        aRow.m_Control = text;
        break;
    }

    default:
    {
        wxArrayString labels;

        for( const auto& [label, value] : m_form->Parameters().Values( param ) )
        {
            labels.Add( label );
            aRow.m_Values.push_back( value );
        }

        if( param.m_Kind == CHANGE_KIND::FONT || !CHANGE_PARAMETERS::AcceptsCustomValue( param ) )
        {
            wxChoice* choice = new wxChoice( aParent, wxID_ANY, wxDefaultPosition, wxDefaultSize, labels );

            choice->Bind( wxEVT_CHOICE,
                          [this, row]( wxCommandEvent& aEvent )
                          {
                              int index = aEvent.GetSelection();

                              if( index >= 0 && index < static_cast<int>( row->m_Values.size() ) )
                                  setValue( *row, row->m_Values[index] );

                              aEvent.Skip();
                          } );
            forwardWheel( choice );
            aRow.m_Control = choice;
            break;
        }

        wxComboBox* combo = new wxComboBox( aParent, wxID_ANY, wxEmptyString, wxDefaultPosition, wxDefaultSize,
                                            labels, wxCB_DROPDOWN );

        combo->Bind( wxEVT_TEXT,
                     [this, row, combo]( wxCommandEvent& aEvent )
                     {
                         aEvent.Skip();

                         if( m_updating )
                             return;

                         if( combo->GetValue().IsEmpty() )
                             m_form->SetTicked( *row->m_Row, false );
                         else
                             m_form->SetText( *row->m_Row, combo->GetValue() );

                         onChanged( *row );
                     } );

        // Exactly the value in the list, without the detour through its text
        combo->Bind( wxEVT_COMBOBOX,
                     [this, row]( wxCommandEvent& aEvent )
                     {
                         int index = aEvent.GetSelection();

                         if( index >= 0 && index < static_cast<int>( row->m_Values.size() ) )
                             setValue( *row, row->m_Values[index] );

                         aEvent.Skip();
                     } );
        forwardWheel( combo );
        aRow.m_Control = combo;
        break;
    }
    }

    // The dropdowns would otherwise ask for as much room as their longest entry
    if( param.m_Kind != CHANGE_KIND::COLOR )
        aRow.m_Control->SetMinSize( wxSize( FromDIP( 160 ), aRow.m_Control->GetMinSize().y ) );
}


void DIALOG_CHANGE::setValue( const ROW_CONTROLS& aRow, const CHANGE_VALUE& aValue )
{
    if( m_updating )
        return;

    m_form->SetValue( *aRow.m_Row, aValue );
    onChanged( aRow );
}


void DIALOG_CHANGE::onChanged( const ROW_CONTROLS& aRow )
{
    showEntry( aRow, true );
    showPredefined( *aRow.m_Tab );
    updateTabTitles();
}


void DIALOG_CHANGE::showEntry( const ROW_CONTROLS& aRow, bool aTickOnly )
{
    const CHANGE_PARAMETER& param = aRow.m_Row->Param();
    const CHANGE_ENTRY&     entry = m_form->Entry( *aRow.m_Row );
    const bool              wasUpdating = m_updating;

    m_updating = true;
    aRow.m_Tick->SetValue( entry.m_Ticked );

    if( aTickOnly )
    {
        m_updating = wasUpdating;
        return;
    }

    if( PCB_LAYER_BOX_SELECTOR* layers = dynamic_cast<PCB_LAYER_BOX_SELECTOR*>( aRow.m_Control ) )
    {
        if( const long long* layer = entry.m_Value ? std::get_if<long long>( &*entry.m_Value ) : nullptr )
            layers->SetLayerSelection( static_cast<int>( *layer ) );
    }
    else if( NET_SELECTOR* nets = dynamic_cast<NET_SELECTOR*>( aRow.m_Control ) )
    {
        if( const wxString* net = entry.m_Value ? std::get_if<wxString>( &*entry.m_Value ) : nullptr )
        {
            if( net->IsEmpty() )
                nets->SetSelectedNetcode( 0 );
            else
                nets->SetSelectedNet( *net );
        }
    }
    else if( COLOR_SWATCH* swatch = dynamic_cast<COLOR_SWATCH*>( aRow.m_Control ) )
    {
        if( const KIGFX::COLOR4D* color = entry.m_Value ? std::get_if<KIGFX::COLOR4D>( &*entry.m_Value )
                                                        : nullptr )
        {
            swatch->SetSwatchColor( *color, false );
        }
    }
    else if( wxTextCtrl* text = dynamic_cast<wxTextCtrl*>( aRow.m_Control ) )
    {
        if( const wxString* value = entry.m_Value ? std::get_if<wxString>( &*entry.m_Value ) : nullptr )
            text->ChangeValue( *value );
    }
    else if( wxComboBox* combo = dynamic_cast<wxComboBox*>( aRow.m_Control ) )
    {
        if( entry.m_Value )
            combo->ChangeValue( m_form->Parameters().Format( param, *entry.m_Value ) );
        else
            combo->ChangeValue( entry.m_Text );
    }
    else if( wxChoice* choice = dynamic_cast<wxChoice*>( aRow.m_Control ) )
    {
        auto it = entry.m_Value ? std::find( aRow.m_Values.begin(), aRow.m_Values.end(), *entry.m_Value )
                                : aRow.m_Values.end();

        choice->SetSelection( it == aRow.m_Values.end() ? wxNOT_FOUND
                                                        : static_cast<int>( it - aRow.m_Values.begin() ) );
    }

    m_updating = wasUpdating;
}


void DIALOG_CHANGE::showPredefined( const CHANGE_TAB& aTab )
{
    auto it = m_predefined.find( aTab.m_Key );

    if( it == m_predefined.end() )
        return;

    const bool          isTrack = aTab.m_Key == wxT( "track" );
    const auto& [list, sizes] = it->second;
    int                 selected = wxNOT_FOUND;

    auto isSetTo =
            [&]( const wxString& aKey, int aSize )
            {
                const CHANGE_ENTRY& entry = m_form->Entry( *aTab.Find( aKey ) );

                return entry.m_Ticked && entry.m_Value
                       && *entry.m_Value == CHANGE_VALUE( static_cast<long long>( aSize ) );
            };

    for( size_t ii = 0; ii < sizes.size(); ++ii )
    {
        if( isTrack ? isSetTo( wxT( "track:width" ), sizes[ii].m_Size )
                    : isSetTo( wxT( "via:diameter" ), sizes[ii].m_Size )
                              && isSetTo( wxT( "via:drill" ), sizes[ii].m_Drill ) )
        {
            selected = static_cast<int>( ii );
        }
    }

    if( list->GetSelection() != selected )
        list->SetSelection( selected );
}


void DIALOG_CHANGE::updateTabTitles()
{
    for( size_t ii = 0; ii < m_form->Tabs().size() && ii < m_tabList->GetCount(); ++ii )
    {
        const CHANGE_TAB& tab = m_form->Tabs()[ii];
        int               count = m_form->TickedCount( tab );
        wxString          title = tab.m_Label;

        // Ticks also work while another tab is in front, so they have to be visible
        if( count > 0 )
            title += wxString::Format( wxT( " (%d)" ), count );

        if( m_tabList->GetString( ii ) != title )
            m_tabList->SetString( ii, title );
    }
}


void DIALOG_CHANGE::SyncWithBoard()
{
    if( CHANGE_FORM::Signature( m_frame->GetBoard(), m_frame ) == m_signature )
        return;

    buildContents();
}


void DIALOG_CHANGE::ShowResult( const wxString& aText )
{
    m_result->SetLabel( controlLabel( aText ) );
    m_result->SetToolTip( aText );
}


void DIALOG_CHANGE::onUnitsChanged( wxCommandEvent& aEvent )
{
    SyncWithBoard();
    aEvent.Skip();
}


void DIALOG_CHANGE::onActivate( wxActivateEvent& aEvent )
{
    aEvent.Skip();

    if( !aEvent.GetActive() )
        return;

    // The board setup may have been changed in the meantime.  Not right now, as this may be a
    // click on one of the controls.
    CallAfter( [self = wxWeakRef<DIALOG_CHANGE>( this )]()
               {
                   if( self && self->IsShown() && self->m_frame->GetBoard() )
                       self->SyncWithBoard();
               } );
}


void DIALOG_CHANGE::onUntickAll( wxCommandEvent& aEvent )
{
    const CHANGE_TAB* tab = ActiveTab();

    if( !tab )
        return;

    m_form->UntickAll( *tab );

    for( const std::unique_ptr<ROW_CONTROLS>& row : m_rows )
    {
        if( row->m_Tab == tab )
            showEntry( *row, true );
    }

    showPredefined( *tab );
    updateTabTitles();
}


void DIALOG_CHANGE::onClose()
{
    if( m_onClose )
        m_onClose();
}

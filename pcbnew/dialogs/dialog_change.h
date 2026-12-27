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
#ifndef DIALOG_CHANGE_H
#define DIALOG_CHANGE_H

#include <functional>
#include <map>
#include <memory>
#include <vector>

#include <dialog_shim.h>
#include <tools/change_form.h>

class PCB_BASE_EDIT_FRAME;
class wxCheckBox;
class wxListBox;
class wxPanel;
class wxScrolledWindow;
class wxSizer;
class wxStaticText;


/**
 * The window of the Change tool.  It stays open next to the canvas: tick what to change, choose
 * the values, and then click on the objects.
 *
 * It is generated from a CHANGE_FORM, and only shows what is in there.
 */
class DIALOG_CHANGE : public DIALOG_SHIM
{
public:
    /**
     * @param aEntries and @param aTabKey are kept by the tool, so that they survive the dialog.
     * @param aOnClose is called when the user closes the dialog; the owner has to destroy it.
     */
    DIALOG_CHANGE( PCB_BASE_EDIT_FRAME* aFrame, CHANGE_ENTRIES& aEntries, wxString& aTabKey,
                   std::function<void()> aOnClose );
    ~DIALOG_CHANGE() override;

    const CHANGE_FORM& Form() const { return *m_form; }

    /// The tab in front.
    const CHANGE_TAB* ActiveTab() const;

    /// Build the contents again if the board or the units got other choices to offer.
    void SyncWithBoard();

    void ShowResult( const wxString& aText );

    /// Next to the canvas, unless the user has put it somewhere else before.
    void PlaceInitially();

private:
    struct ROW_CONTROLS
    {
        const CHANGE_TAB*         m_Tab = nullptr;
        const CHANGE_ROW*         m_Row = nullptr;
        wxCheckBox*               m_Tick = nullptr;
        wxWindow*                 m_Control = nullptr;
        std::vector<CHANGE_VALUE> m_Values;     ///< Of the entries of a choice
    };

    void buildContents();
    wxWindow* buildPage( const CHANGE_TAB& aTab );
    void addPredefined( const CHANGE_TAB& aTab, wxWindow* aPage, wxSizer* aSizer );
    void createControl( ROW_CONTROLS& aRow, wxWindow* aParent );

    /// Show the entry of a row.  Events caused by that are ignored.
    void showEntry( const ROW_CONTROLS& aRow, bool aTickOnly = false );
    void showPredefined( const CHANGE_TAB& aTab );
    void selectTab( int aIndex );
    void updateTabTitles();

    void setValue( const ROW_CONTROLS& aRow, const CHANGE_VALUE& aValue );
    void onChanged( const ROW_CONTROLS& aRow );

    void onUnitsChanged( wxCommandEvent& aEvent );
    void onActivate( wxActivateEvent& aEvent );
    void onUntickAll( wxCommandEvent& aEvent );
    void onClose();

private:
    PCB_BASE_EDIT_FRAME*         m_frame;
    CHANGE_ENTRIES&              m_entries;
    wxString&                    m_tabKey;
    std::function<void()>        m_onClose;
    std::unique_ptr<CHANGE_FORM> m_form;
    wxString                     m_signature;

    wxPanel*               m_contents;
    wxListBox*             m_tabList;    ///< At the side: nine tabs in a row would need a very wide window
    std::vector<wxWindow*> m_pages;      ///< One for each tab, null until the tab is first shown
    wxStaticText*          m_result;

    std::vector<std::unique_ptr<ROW_CONTROLS>> m_rows;

    /// The lists with the predefined sizes, by the key of their tab.
    std::map<wxString, std::pair<wxListBox*, std::vector<CHANGE_PREDEFINED_SIZE>>> m_predefined;

    bool m_updating;
    bool m_listUsed;    ///< The user clicked or typed in the list with predefined sizes
};

#endif // DIALOG_CHANGE_H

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

#include <plus_updater.h>

#include <algorithm>
#include <chrono>
#include <fstream>
#include <sstream>

#include <kicad_curl/kicad_curl.h>
#include <kicad_curl/kicad_curl_easy.h>

#include <confirm.h>
#include <kicad_manager_frame.h>
#include <pgm_base.h>
#include <settings/kicad_settings.h>
#include <settings/settings_manager.h>
#include <widgets/new_setting_dot.h>

#include <wx/busyinfo.h>
#include <wx/filename.h>
#include <wx/log.h>
#include <wx/msgdlg.h>
#include <wx/progdlg.h>
#include <wx/richmsgdlg.h>
#include <wx/stdpaths.h>
#include <wx/utils.h>


PLUS_UPDATER::PLUS_UPDATER( KICAD_MANAGER_FRAME* aFrame ) :
        m_frame( aFrame ),
        m_working( false ),
        m_cancel( false )
{
}


PLUS_UPDATER::~PLUS_UPDATER()
{
    m_cancel = true;

    if( m_task.valid() )
        m_task.wait();
}


/// The folder for the downloaded file. Only this user can write in it.
static wxFileName downloadFolder()
{
    wxFileName folder = wxFileName::DirName( wxStandardPaths::Get().GetUserLocalDataDir() );
    folder.AppendDir( wxS( "update" ) );
    return folder;
}


void PLUS_UPDATER::Check( bool aAsked )
{
    if( m_working.exchange( true ) )
        return;

    // Not the shared thread pool: a firewall can keep this waiting until the timeout
    m_task = std::async( std::launch::async,
            [this, aAsked]()
            {
                std::stringstream answer;
                long              status = 0;
                wxString          error;

                try
                {
                    KICAD_CURL_EASY curl;
                    curl.SetURL( PLUS_UPDATE::ApiUrl() );
                    curl.SetHeader( "Accept", "application/vnd.github+json" );
                    curl.SetFollowRedirects( true );
                    curl.SetConnectTimeout( 10 );
                    curl.SetTimeout( 30 );
                    curl.SetOutputStream( &answer );
                    curl.SetTransferCallback(
                            [this]( size_t, size_t aNow, size_t, size_t ) -> int
                            {
                                return m_cancel || aNow > 4000000;
                            },
                            100000L );

                    int code = curl.Perform();

                    if( code == CURLE_OK )
                        status = curl.GetResponseStatusCode();
                    else
                        error = wxString::FromUTF8( curl.GetErrorText( code ) );
                }
                catch( const std::exception& e )
                {
                    error = wxString::FromUTF8( e.what() );
                }

                if( m_cancel )
                    return;

                // The frame owns this object, and forgets pending calls when it goes away
                m_frame->CallAfter(
                        [this, status, json = answer.str(), error, aAsked]()
                        {
                            m_working = false;
                            onAnswer( status, json, error, aAsked );
                        } );
            } );
}


void PLUS_UPDATER::onAnswer( long aStatus, const std::string& aJson, const wxString& aError, bool aAsked )
{
    if( Pgm().m_Quitting )
        return;

    std::optional<PLUS_UPDATE::RELEASE> release;
    wxString                            error = aError;

    if( error.IsEmpty() && aStatus != 200 )
        error = wxString::Format( _( "The server answered with code %ld." ), aStatus );

    if( error.IsEmpty() )
    {
        try
        {
            release = PLUS_UPDATE::FindUpdate( aJson, NEW_SETTINGS::CURRENT_RELEASE,
                    PLUS_UPDATE::InstalledPackage( wxStandardPaths::Get().GetExecutablePath() ) );
        }
        catch( const std::exception& e )
        {
            error = wxString::FromUTF8( e.what() );
        }
    }

    if( !error.IsEmpty() )
    {
        // Someone who works without internet should not hear about it at every start
        if( aAsked )
            DisplayErrorMessage( m_frame, _( "Could not check for updates." ), error );

        return;
    }

    KICAD_SETTINGS* settings = GetAppSettings<KICAD_SETTINGS>( "kicad" );

    if( settings )
        settings->m_lastUpdateCheckTime = wxDateTime::Now().FormatISOCombined();

    if( !release )
    {
        // An update that was installed leaves its file behind
        if( downloadFolder().DirExists() )
            downloadFolder().Rmdir( wxPATH_RMDIR_RECURSIVE );

        if( aAsked )
        {
            DisplayInfoMessage( m_frame, wxString::Format( _( "You have the newest KiCad Plus (version %d)." ),
                                                           NEW_SETTINGS::CURRENT_RELEASE ) );
        }

        return;
    }

    if( aAsked || !settings || settings->m_lastReceivedUpdate != release->tag )
        offer( *release );
}


void PLUS_UPDATER::offer( const PLUS_UPDATE::RELEASE& aRelease )
{
    wxRichMessageDialog dialog( m_frame,
            wxString::Format( _( "KiCad Plus version %d is available. You have version %d." ),
                              aRelease.number, NEW_SETTINGS::CURRENT_RELEASE ),
            _( "Update KiCad Plus" ), wxYES_NO | wxCANCEL | wxICON_INFORMATION );

    if( aRelease.HasFile() )
    {
        dialog.SetExtendedMessage( wxString::Format( _( "The update is a download of %d MB. KiCad Plus "
                                                        "closes and starts again; you can save your "
                                                        "work first." ),
                                                     static_cast<int>( aRelease.fileSize / 1000000 ) ) );
        dialog.SetYesNoCancelLabels( _( "Update Now" ), _( "What's New" ), _( "Later" ) );
    }
    else
    {
        dialog.SetExtendedMessage( _( "This copy can't update itself. You can download the new version "
                                      "from its web page." ) );
        dialog.SetYesNoCancelLabels( _( "Open Web Page" ), _( "What's New" ), _( "Later" ) );
    }

    dialog.ShowCheckBox( _( "Skip this version" ) );

    int answer = dialog.ShowModal();

    // Reading what is new should not make the question disappear
    while( answer == wxID_NO )
    {
        wxLaunchDefaultBrowser( aRelease.pageUrl, wxBROWSER_NEW_WINDOW );
        answer = dialog.ShowModal();
    }

    if( answer == wxID_YES )
    {
        if( aRelease.HasFile() )
            update( aRelease );
        else
            wxLaunchDefaultBrowser( aRelease.pageUrl, wxBROWSER_NEW_WINDOW );
    }
    else if( dialog.IsCheckBoxChecked() )
    {
        if( KICAD_SETTINGS* settings = GetAppSettings<KICAD_SETTINGS>( "kicad" ) )
            settings->m_lastReceivedUpdate = aRelease.tag;
    }
}


wxString PLUS_UPDATER::download( const PLUS_UPDATE::RELEASE& aRelease )
{
    wxFileName file = downloadFolder();

    if( file.DirExists() )
        file.Rmdir( wxPATH_RMDIR_RECURSIVE );

    if( !file.Mkdir( 0700, wxPATH_MKDIR_FULL ) )
    {
        DisplayErrorMessage( m_frame, wxString::Format( _( "Could not create the folder '%s'." ),
                                                        file.GetPath() ) );
        return wxString();
    }

    file.SetFullName( aRelease.fileName );

    const wxString      path = file.GetFullPath();
    std::atomic<size_t> received( 0 );
    std::atomic<bool>   cancelled( false );

    // Gives an error message, or nothing if all is well
    std::future<wxString> task = std::async( std::launch::async,
            [&]() -> wxString
            {
                try
                {
                    std::ofstream   stream( path.fn_str(), std::ios::binary );
                    KICAD_CURL_EASY curl;

                    curl.SetURL( aRelease.fileUrl );
                    curl.SetFollowRedirects( true );
                    curl.SetConnectTimeout( 15 );
                    curl.SetStallTimeout( 1000, 60 );
                    curl.SetOutputStream( &stream );
                    curl.SetTransferCallback(
                            [&]( size_t, size_t aNow, size_t, size_t ) -> int
                            {
                                received = aNow;
                                return cancelled.load();
                            },
                            100000L );

                    int code = curl.Perform();

                    if( code != CURLE_OK )
                        return wxString::FromUTF8( curl.GetErrorText( code ) );

                    if( curl.GetResponseStatusCode() != 200 )
                    {
                        return wxString::Format( _( "The server answered with code %d." ),
                                                 curl.GetResponseStatusCode() );
                    }

                    stream.close();

                    if( !stream )
                        return _( "The file could not be saved. Is the disk full?" );
                }
                catch( const std::exception& e )
                {
                    return wxString::FromUTF8( e.what() );
                }

                if( !PLUS_UPDATE::CheckFile( path, aRelease.sha256 ) )
                    return _( "The downloaded file is damaged: its checksum is wrong." );

                return wxString();
            } );

    {
        wxProgressDialog progress( _( "Update KiCad Plus" ), _( "Downloading the update..." ), 1000, m_frame,
                                   wxPD_APP_MODAL | wxPD_CAN_ABORT | wxPD_REMAINING_TIME | wxPD_SMOOTH );

        while( task.wait_for( std::chrono::milliseconds( 50 ) ) != std::future_status::ready )
        {
            const double part = aRelease.fileSize ? received / static_cast<double>( aRelease.fileSize ) : 0.0;

            // At the maximum the dialog would close itself
            if( !progress.Update( std::clamp( static_cast<int>( part * 1000 ), 0, 999 ) ) )
                cancelled = true;
        }
    }

    const wxString error = task.get();

    if( error.IsEmpty() && !cancelled )
        return path;

    downloadFolder().Rmdir( wxPATH_RMDIR_RECURSIVE );

    if( !cancelled )
        DisplayErrorMessage( m_frame, _( "KiCad Plus was not updated." ), error );

    return wxString();
}


void PLUS_UPDATER::update( const PLUS_UPDATE::RELEASE& aRelease )
{
    const wxString file = download( aRelease );

    if( file.IsEmpty() )
        return;

#ifdef __WXMSW__
    installOnWindows( file );
#else
    installOnDebian( file, aRelease );
#endif
}


void PLUS_UPDATER::installOnWindows( const wxString& aFile )
{
    // Windows can't replace a program that is running. The installer waits until everything is
    // closed, shows its progress and starts KiCad Plus again.
    const wxString command = wxString::Format( wxS( "\"%s\" /UPDATE" ), aFile );

    // Asks to save changes. This object can be gone after it.
    if( m_frame->Close() )
        wxExecute( command, wxEXEC_ASYNC );
}


void PLUS_UPDATER::installOnDebian( const wxString& aFile, const PLUS_UPDATE::RELEASE& aRelease )
{
    wxArrayString output, errors;
    long          code;

    {
        wxBusyInfo busy( _( "Installing the update..." ), m_frame );
        wxLogNull  noLog;

        // pkexec asks for the password. The name of the file was checked, so quotes are enough.
        code = wxExecute( wxString::Format( wxS( "/usr/bin/pkexec /usr/bin/apt-get install -y \"%s\"" ), aFile ),
                          output, errors, wxEXEC_SYNC );
    }

    // 126: the user closed the question for the password
    if( code == 126 )
        return;

    if( code != 0 )
    {
        DisplayErrorMessage( m_frame, _( "KiCad Plus was not updated." ), wxJoin( errors, '\n', 0 ) );
        return;
    }

    wxMessageDialog dialog( m_frame,
            wxString::Format( _( "KiCad Plus version %d is installed. Restart now?" ), aRelease.number ),
            _( "Update KiCad Plus" ), wxYES_NO | wxICON_QUESTION );
    dialog.SetExtendedMessage( _( "You can save your work first. Until the restart you keep working in the "
                                  "old version, and windows that are not open yet may fail to open." ) );
    dialog.SetYesNoLabels( _( "Restart" ), _( "Later" ) );

    // Asks to save changes. This object can be gone after it.
    if( dialog.ShowModal() == wxID_YES && m_frame->Close() )
        wxExecute( wxS( "/opt/kicad-plus/bin/kicad" ), wxEXEC_ASYNC | wxEXEC_MAKE_GROUP_LEADER );
}

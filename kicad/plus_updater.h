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

#ifndef PLUS_UPDATER_H
#define PLUS_UPDATER_H

#include <atomic>
#include <future>

#include <plus_update.h>

class KICAD_MANAGER_FRAME;

/**
 * Looks for a newer KiCad Plus, and downloads and installs it if the user wants that.
 */
class PLUS_UPDATER
{
public:
    PLUS_UPDATER( KICAD_MANAGER_FRAME* aFrame );
    ~PLUS_UPDATER();

    /**
     * Ask GitHub in the background for a newer version.
     *
     * @param aAsked is true if the user asked for it: then also tell if there is nothing new or if
     *               it failed, and offer a version that was skipped before.
     */
    void Check( bool aAsked );

private:
    void onAnswer( long aStatus, const std::string& aJson, const wxString& aError, bool aAsked );
    void offer( const PLUS_UPDATE::RELEASE& aRelease );
    void update( const PLUS_UPDATE::RELEASE& aRelease );

    /// @return the path of the checked file, or empty if it failed or was cancelled.
    wxString download( const PLUS_UPDATE::RELEASE& aRelease );

    void installOnWindows( const wxString& aFile );
    void installOnDebian( const wxString& aFile, const PLUS_UPDATE::RELEASE& aRelease );

    KICAD_MANAGER_FRAME* m_frame;
    std::atomic<bool>    m_working;
    std::atomic<bool>    m_cancel;
    std::future<void>    m_task;
};

#endif // PLUS_UPDATER_H

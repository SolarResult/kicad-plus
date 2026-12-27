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

#ifndef KIGFX_FRAME_PACER_H
#define KIGFX_FRAME_PACER_H

#include <algorithm>
#include <chrono>

namespace KIGFX
{

/**
 * Keeps a canvas from painting more often than a given period on average.
 *
 * Frames start on input events, which do not come at multiples of the period.  Measuring from the
 * start of the last frame would round every period up to the next event: with a mouse that reports
 * each millisecond a period of 3.3 ms would become 4 ms.  So a frame that starts late does not
 * move the time of the one after it, up to one period.
 */
class FRAME_PACER
{
public:
    using CLOCK = std::chrono::steady_clock;

    /// @return how long to wait before the next frame may start.
    CLOCK::duration Remaining( CLOCK::time_point aNow ) const
    {
        return std::max( m_next - aNow, CLOCK::duration::zero() );
    }

    void FrameStarted( CLOCK::time_point aNow, CLOCK::duration aPeriod )
    {
        m_next = std::clamp( m_next + aPeriod, aNow, aNow + aPeriod );
    }

    /**
     * @param aDisplayHz is the refresh rate of the display, 0 if unknown.
     * @param aSynced is true if the driver holds a frame back until the display can take it.
     */
    static CLOCK::duration Period( double aDisplayHz, bool aSynced )
    {
        double seconds;

        if( aSynced )
        {
            // The driver does the pacing. This only keeps work from queueing up faster than it can.
            // It has to stay well below the time between two frames: a frame that is held back
            // waits for a timer, which on Windows takes 10 ms or more.
            seconds = 0.003;

            if( aDisplayHz > 0.0 )
                seconds = std::min( seconds, 0.5 / aDisplayHz );
        }
        else
        {
            // Frames above the refresh rate are never seen. Slightly faster avoids adding latency.
            seconds = 1.0 / ( ( aDisplayHz > 0.0 ? aDisplayHz : 60.0 ) + 5.0 );
        }

        return std::chrono::duration_cast<CLOCK::duration>( std::chrono::duration<double>( seconds ) );
    }

private:
    CLOCK::time_point m_next;
};

} // namespace KIGFX

#endif // KIGFX_FRAME_PACER_H

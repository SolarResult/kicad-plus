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

#include <boost/test/unit_test.hpp>

#include <eda_cursor_broadcaster.h>
#include <gal/frame_pacer.h>
#include <gal/gal_display_options.h>
#include <gal/graphics_abstraction_layer.h>


class TEST_GAL : public KIGFX::GAL
{
public:
    TEST_GAL( KIGFX::GAL_DISPLAY_OPTIONS& aOptions ) :
            GAL( aOptions )
    {
    }

    void ForceDisplayCursor( bool aEnabled ) { m_forceDisplayCursor = aEnabled; }
};


class TEST_CURSOR_OWNER : public EDA_CURSOR_OWNER
{
public:
    TEST_CURSOR_OWNER() { EDA_CURSOR_BROADCASTER::Instance().Register( this ); }

    ~TEST_CURSOR_OWNER() override { EDA_CURSOR_BROADCASTER::Instance().Unregister( this ); }

    bool IsCursorInCanvas() const override { return m_inCanvas; }

    void HideCursorInCanvas() override { m_inCanvas = false; }

    void Enter() { m_inCanvas = true; }

private:
    bool m_inCanvas = false;
};


BOOST_AUTO_TEST_SUITE( GalCursor )


BOOST_AUTO_TEST_CASE( HiddenOutsideCanvas )
{
    KIGFX::GAL_DISPLAY_OPTIONS options;
    TEST_GAL                   gal( options );

    gal.SetCursorEnabled( true );
    BOOST_CHECK( !gal.IsCursorEnabled() );

    gal.SetCursorInCanvas( true );
    BOOST_CHECK( gal.IsCursorEnabled() );

    gal.SetCursorInCanvas( false );
    BOOST_CHECK( !gal.IsCursorEnabled() );

    gal.SetCursorEnabled( false );
    gal.ForceDisplayCursor( true );
    BOOST_CHECK( !gal.IsCursorEnabled() );

    gal.SetCursorInCanvas( true );
    BOOST_CHECK( gal.IsCursorEnabled() );
}


BOOST_AUTO_TEST_CASE( EnterHidesEveryOtherLiveOwner )
{
    TEST_CURSOR_OWNER first;
    TEST_CURSOR_OWNER entering;

    first.Enter();

    {
        TEST_CURSOR_OWNER destroyed;
        destroyed.Enter();
    }

    entering.Enter();
    EDA_CURSOR_BROADCASTER::Instance().NotifyCursorEntered( &entering );

    BOOST_CHECK( !first.IsCursorInCanvas() );
    BOOST_CHECK( entering.IsCursorInCanvas() );
}


BOOST_AUTO_TEST_CASE( ToolOverridesCrosshairShape )
{
    KIGFX::GAL_DISPLAY_OPTIONS options;
    TEST_GAL                   gal( options );

    BOOST_CHECK( gal.GetCrosshairMode() == KIGFX::CROSS_HAIR_MODE::SMALL_CROSS );

    KIGFX::CROSSHAIR crosshair;
    crosshair.mode = KIGFX::CROSS_HAIR_MODE::FULLSCREEN_CROSS;
    gal.SetCrosshair( crosshair );
    BOOST_CHECK( gal.GetCrosshairMode() == KIGFX::CROSS_HAIR_MODE::FULLSCREEN_CROSS );

    gal.SetCrosshair( KIGFX::CROSSHAIR() );
    BOOST_CHECK( gal.GetCrosshairMode() == KIGFX::CROSS_HAIR_MODE::SMALL_CROSS );
}


BOOST_AUTO_TEST_CASE( SystemCrosshairImage )
{
    const KIGFX::COLOR4D white( 1, 1, 1, 1 );

    auto isColor = []( const wxImage& aImage, int aX, int aY, int aGrey, int aAlpha )
    {
        return aImage.GetRed( aX, aY ) == aGrey && aImage.GetAlpha( aX, aY ) == aAlpha;
    };

    // Without a picture: arms of 40 pixels on both sides of the centre, with an outline of one
    wxPoint hotspot;
    wxImage image = CURSOR_STORE::DrawCrosshair( wxImage(), hotspot, white, 80, 1 );

    BOOST_CHECK( hotspot == wxPoint( 41, 41 ) );
    BOOST_CHECK( image.GetSize() == wxSize( 83, 83 ) );
    BOOST_CHECK( isColor( image, 41, 41, 255, 255 ) );
    BOOST_CHECK( isColor( image, 1, 41, 255, 255 ) );
    BOOST_CHECK( isColor( image, 41, 81, 255, 255 ) );
    BOOST_CHECK( isColor( image, 0, 41, 0, 153 ) );
    BOOST_CHECK( isColor( image, 20, 40, 0, 153 ) );
    BOOST_CHECK_EQUAL( image.GetAlpha( 20, 39 ), 0 );

    // A picture whose hotspot is in its top left corner sticks out at the other side
    wxImage picture( 100, 10 );
    picture.SetRGB( wxRect( 0, 0, 100, 10 ), 200, 200, 200 );
    hotspot = wxPoint( 2, 3 );
    image = CURSOR_STORE::DrawCrosshair( picture, hotspot, white, 80, 1 );

    BOOST_CHECK( hotspot == wxPoint( 41, 41 ) );
    BOOST_CHECK_EQUAL( image.GetWidth(), 41 + 98 );
    BOOST_CHECK_EQUAL( image.GetHeight(), 83 );
    BOOST_CHECK( isColor( image, 41 + 97, 41 + 6, 200, 255 ) );
    BOOST_CHECK_EQUAL( image.GetAlpha( 41 + 97, 41 + 7 ), 0 );

    // An arrow, a tool picture, and a stock cursor whose picture belongs to the system
    BOOST_CHECK( CURSOR_STORE::HasCrosshair( KICURSOR::ARROW ) );
    BOOST_CHECK( CURSOR_STORE::HasCrosshair( KICURSOR::PENCIL ) );
    BOOST_CHECK( !CURSOR_STORE::HasCrosshair( KICURSOR::HAND ) );
}


/// Frames in one second of mouse events that come every \a aEventUs microseconds.
static int framesPerSecond( int aEventUs, double aDisplayHz, bool aSynced )
{
    using namespace std::chrono;

    KIGFX::FRAME_PACER             pacer;
    const steady_clock::time_point start = steady_clock::now();
    int                            frames = 0;

    for( int us = 0; us < 1000000; us += aEventUs )
    {
        // Events are never exactly on time
        const steady_clock::time_point now = start + microseconds( us + ( us / aEventUs % 3 ) * 20 );

        if( pacer.Remaining( now ) > steady_clock::duration::zero() )
            continue;

        pacer.FrameStarted( now, KIGFX::FRAME_PACER::Period( aDisplayHz, aSynced ) );
        frames++;
    }

    return frames;
}


BOOST_AUTO_TEST_CASE( FramesKeepUpWithTheDisplay )
{
    for( bool synced : { false, true } )
    {
        for( int eventUs : { 125, 500, 1000, 2000 } )
        {
            BOOST_TEST_CONTEXT( "synced " << synced << ", event every " << eventUs << " us" )
            {
                BOOST_CHECK_GE( framesPerSecond( eventUs, 300.0, synced ), 299 );
                BOOST_CHECK_LE( framesPerSecond( eventUs, 300.0, synced ), synced ? 667 : 306 );
            }
        }
    }

    BOOST_CHECK_GE( framesPerSecond( 1000, 480.0, true ), 480 );

    // Without vsync no faster than a slow display shows
    BOOST_CHECK_LE( framesPerSecond( 1000, 60.0, false ), 66 );
    BOOST_CHECK_LE( framesPerSecond( 1000, 0.0, false ), 66 );

    // A slow mouse gets a frame for every event
    BOOST_CHECK_EQUAL( framesPerSecond( 8000, 300.0, true ), 125 );
}


BOOST_AUTO_TEST_CASE( FramePacerDoesNotCatchUp )
{
    using namespace std::chrono;

    KIGFX::FRAME_PACER       pacer;
    steady_clock::time_point now = steady_clock::now();

    // Forced repaints in a row do not push the next one away
    for( int ii = 0; ii < 10; ++ii )
        pacer.FrameStarted( now, milliseconds( 10 ) );

    BOOST_CHECK( pacer.Remaining( now ) == milliseconds( 10 ) );

    // After a rest there is one frame at once and not a burst
    now += seconds( 1 );
    BOOST_CHECK( pacer.Remaining( now ) == steady_clock::duration::zero() );
    pacer.FrameStarted( now, milliseconds( 10 ) );
    pacer.FrameStarted( now, milliseconds( 10 ) );
    BOOST_CHECK( pacer.Remaining( now ) == milliseconds( 10 ) );
}


BOOST_AUTO_TEST_SUITE_END()

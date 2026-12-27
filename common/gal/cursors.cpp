/*
 * This program source code file is part of KiCad, a free EDA CAD application.
 *
 * Copyright The KiCad Developers, see AUTHORS.TXT for contributors.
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

#include <vector>
#include <map>

#include <gal/cursors.h>
#include <kiplatform/ui.h>
#include <pgm_base.h>
#include <settings/common_settings.h>

// Cursor files
#include <cursors/cursor-add.xpm>
#include <cursors/cursor-component.xpm>
#include <cursors/cursor-eraser.xpm>
#include <cursors/cursor-label-global.xpm>
#include <cursors/cursor-label-hier.xpm>
#include <cursors/cursor-label-net.xpm>
#include <cursors/cursor-line-bus.xpm>
#include <cursors/cursor-line-graphic.xpm>
#include <cursors/cursor-line-wire.xpm>
#include <cursors/cursor-measure.xpm>
#include <cursors/cursor-pencil.xpm>
#include <cursors/cursor-select-lasso.xpm>
#include <cursors/cursor-select-window.xpm>
#include <cursors/cursor-subtract.xpm>
#include <cursors/cursor-text.xpm>
#include <cursors/cursor-xor.xpm>
#include <cursors/cursor-zoom-in.xpm>
#include <cursors/cursor-zoom-out.xpm>
// Under MSW, the standard cursor is white on black.  Elsewhere it is black on white
#ifdef __WINDOWS__
#include <cursors/cursor_tune.xpm>
#include <cursors/voltage_probe_win.xpm>
#include <cursors/current_probe_win.xpm>
#else
#include <cursors/cursor_tune_black.xpm>
#include <cursors/voltage_probe_black.xpm>
#include <cursors/current_probe_black.xpm>
#endif

// HiDPI cursor files
#include <cursors/cursor-add64.xpm>
#include <cursors/cursor-component64.xpm>
#include <cursors/cursor-eraser64.xpm>
#include <cursors/cursor-label-global64.xpm>
#include <cursors/cursor-label-hier64.xpm>
#include <cursors/cursor-label-net64.xpm>
#include <cursors/cursor-line-bus64.xpm>
#include <cursors/cursor-line-graphic64.xpm>
#include <cursors/cursor-line-wire64.xpm>
#include <cursors/cursor-measure64.xpm>
#include <cursors/cursor-pencil64.xpm>
#include <cursors/cursor-select-lasso64.xpm>
#include <cursors/cursor-select-window64.xpm>
#include <cursors/cursor-subtract64.xpm>
#include <cursors/cursor-text64.xpm>
#include <cursors/cursor-xor64.xpm>
#include <cursors/cursor-zoom-in64.xpm>
#include <cursors/cursor-zoom-out64.xpm>
#ifdef __WINDOWS__
#include <cursors/cursor_tune64.xpm>
#include <cursors/voltage_probe_win64.xpm>
#include <cursors/current_probe_win64.xpm>
#else
#include <cursors/cursor_tune_black64.xpm>
#include <cursors/voltage_probe_black64.xpm>
#include <cursors/current_probe_black64.xpm>
#endif


// Under MSW, the standard cursor is white on black.  Elsewhere it is black on white
#ifdef __WINDOWS__
#include <cursors/cursor-place.xpm>
#include <cursors/cursor-place64.xpm>
#include <cursors/cursor-select-m.xpm>
#include <cursors/cursor-select-m64.xpm>
#include <cursors/cursor-warning.xpm>
#include <cursors/cursor-warning64.xpm>
#else
#include <cursors/cursor-place-black.xpm>
#include <cursors/cursor-place-black64.xpm>
#include <cursors/cursor-select-m-black.xpm>
#include <cursors/cursor-select-m-black64.xpm>
#include <cursors/cursor-warning-black.xpm>
#include <cursors/cursor-warning-black64.xpm>
#endif

#include <wx/bitmap.h>
#include <wx/debug.h>
#include <wx/bmpbndl.h>

#ifdef __WXMSW__
#include <wx/msw/wrapwin.h>
#endif

#include <algorithm>
#include <map>
#include <tuple>


static const std::map<KICURSOR, std::vector<CURSOR_STORE::CURSOR_DEF>> cursors_defs = {
    {
        KICURSOR::VOLTAGE_PROBE,
        {
            { voltage_probe_xpm, { 1, 31 } },
            { voltage_probe64_xpm, { 1, 62 } }
        }
    },
    {
        KICURSOR::CURRENT_PROBE,
        {
            { current_probe_xpm, { 4, 27 } },
            { current_probe64_xpm, { 8, 54 } }
        }
    },
    {
        KICURSOR::TUNE,
        {
            { cursor_tune_xpm, { 1, 30 } },
            { cursor_tune64_xpm, { 2, 60 } }
        }
    },
    {
        KICURSOR::PENCIL,
        {
            { cursor_pencil_xpm, { 4, 27 } },
            { cursor_pencil64_xpm, { 8, 54 } }
        }
    },
    {
        KICURSOR::MOVING,
        {
            {
#ifdef __WINDOWS__
                cursor_select_m_xpm,
#else
                cursor_select_m_black_xpm,
#endif
                { 1, 1 }
            },
            {
#ifdef __WINDOWS__
                cursor_select_m64_xpm,
#else
                cursor_select_m_black64_xpm,
#endif
                { 2, 2 }
            }
        }
    },
    {
        KICURSOR::WARNING,
        {
            {
#ifdef __WINDOWS__
                cursor_warning_xpm,
#else
                cursor_warning_black_xpm,
#endif
                { 1, 1 }
            },
            {
#ifdef __WINDOWS__
                cursor_warning64_xpm,
#else
                cursor_warning_black64_xpm,
#endif
                { 2, 2 }
            }
        }
    },
    {
        KICURSOR::REMOVE,
        {
            { cursor_eraser_xpm, { 4, 4 } },
            { cursor_eraser64_xpm, { 8, 8 } }
        }
    },
    {
        KICURSOR::TEXT,
        {
            { cursor_text_xpm, { 7, 7 } },
            { cursor_text64_xpm, { 14, 14 } }
        }
    },
    {
        KICURSOR::MEASURE,
        {
            { cursor_measure_xpm, { 4, 4 } },
            { cursor_measure64_xpm, { 8, 8 } }
        }
    },
    {
        KICURSOR::ADD,
        {
            { cursor_add_xpm, { 7, 7 } },
            { cursor_add64_xpm, { 14, 14 } }
        }
    },
    {
        KICURSOR::SUBTRACT,
        {
            { cursor_subtract_xpm, { 7, 7 } },
            { cursor_subtract64_xpm, { 14, 14 } }
        }
    },
    {
        KICURSOR::XOR,
        {
            { cursor_xor_xpm, { 7, 7 } },
            { cursor_xor64_xpm, { 14, 14 } }
        }
    },
    {
        KICURSOR::ZOOM_IN,
        {
            { cursor_zoom_in_xpm, { 6, 6 } },
            { cursor_zoom_in64_xpm, { 12, 12 } }
        }
    },
    {
        KICURSOR::ZOOM_OUT,
        {
            { cursor_zoom_out_xpm, { 6, 6 } },
            { cursor_zoom_out64_xpm, { 12, 12 } }
        }
    },
    {
        KICURSOR::LABEL_NET,
        {
            { cursor_label_net_xpm, { 7, 7 } },
            { cursor_label_net64_xpm, { 14, 14 } }
        }
    },
    {
        KICURSOR::LABEL_GLOBAL,
        {
            { cursor_label_global_xpm, { 7, 7 } },
            { cursor_label_global64_xpm, { 14, 14 } }
        }
    },
    {
        KICURSOR::COMPONENT,
        {
            { cursor_component_xpm, { 7, 7 } },
            { cursor_component64_xpm, { 14, 14 } }
        }
    },
    {
        KICURSOR::SELECT_LASSO,
        {
            { cursor_select_lasso_xpm, { 7, 7 } },
            { cursor_select_lasso64_xpm, { 14, 14 } }
        }
    },
    {
        KICURSOR::SELECT_WINDOW,
        {
            { cursor_select_window_xpm, { 7, 10 } },
            { cursor_select_window64_xpm, { 14, 20 } }
        }
    },
    {
        KICURSOR::LINE_BUS,
        {
            { cursor_line_bus_xpm, { 5, 26 } },
            { cursor_line_bus64_xpm, { 10, 52 } }
        }
    },
    {
        KICURSOR::LINE_WIRE,
        {
            { cursor_line_wire_xpm, { 5, 26 } },
            { cursor_line_wire64_xpm, { 10, 52 } }
        }
    },
    {
        KICURSOR::LINE_GRAPHIC,
        {
            { cursor_line_graphic_xpm, { 5, 26 } },
            { cursor_line_graphic64_xpm, { 10, 52 } }
        }
    },
    {
        KICURSOR::LABEL_HIER,
        {
            { cursor_label_hier_xpm, { 7, 7 } },
            { cursor_label_hier64_xpm, { 14, 14 } }
        }
    },
    {
        KICURSOR::PLACE,
        {
            {
#ifdef __WINDOWS__
                cursor_place_xpm,
#else
                cursor_place_black_xpm,
#endif
                { 1, 1 }
            },
            {
#ifdef __WINDOWS__
                cursor_place64_xpm,
#else
                cursor_place_black64_xpm,
#endif
                { 2, 2 }
            }
        }
    }
};


CURSOR_STORE::CURSOR_STORE()
{
    for( const auto& [cursorId, defs] : cursors_defs )
    {
        wxCHECK2( !defs.empty(), continue );

#if wxCHECK_VERSION( 3, 3, 0 )
        // For wx 3.3+, create cursor bundles from the cursor definitions
        std::vector<wxBitmap> bitmaps;

        for( const auto& [xpm, hotspot_def] : defs )
        {
            wxCHECK2( xpm, continue );
            bitmaps.push_back( wxBitmap( xpm ) );
        }

        wxBitmapBundle bitmapBundle = wxBitmapBundle::FromBitmaps( bitmaps );

        wxPoint hotspot = defs[0].m_hotspot; // Use hotspot from standard cursor
        m_bundleMap[cursorId] = wxCursorBundle( bitmapBundle, hotspot );
#else
        auto constructCursor = []( const CURSOR_STORE::CURSOR_DEF& aDef ) -> wxCursor
        {
            wxCHECK( aDef.m_xpm, wxNullCursor );
            wxImage xpmImage = wxImage( aDef.m_xpm );

            xpmImage.SetOption( wxIMAGE_OPTION_CUR_HOTSPOT_X, aDef.m_hotspot.x );
            xpmImage.SetOption( wxIMAGE_OPTION_CUR_HOTSPOT_Y, aDef.m_hotspot.y );

            return wxCursor( xpmImage );
        };

        // Add standard cursor (first definition)
        m_standardCursorMap[cursorId] = constructCursor( defs[0] );

        // Add HiDPI cursor (second definition if available, otherwise fallback to standard)
        if( defs.size() > 1 )
            m_hidpiCursorMap[cursorId] = constructCursor( defs[1] );
        else
            m_hidpiCursorMap[cursorId] = m_standardCursorMap[cursorId];
#endif
    }
}

#if wxCHECK_VERSION( 3, 3, 0 )
const wxCursorBundle& CURSOR_STORE::storeGetBundle( KICURSOR aIdKey ) const
{
    const auto find_iter = m_bundleMap.find( aIdKey );

    if( find_iter != m_bundleMap.end() )
        return find_iter->second;

    wxASSERT_MSG( false, wxString::Format( "Could not find cursor bundle with ID %d",
                                           static_cast<int>( aIdKey ) ) );

    static const wxCursorBundle invalid;

    return invalid;
}
#else
const wxCursor& CURSOR_STORE::storeGetCursor( KICURSOR aIdKey, bool aHiDPI ) const
{
    const auto& store = aHiDPI ? m_hidpiCursorMap : m_standardCursorMap;
    const auto  find_iter = store.find( aIdKey );

    if( find_iter != store.end() )
        return find_iter->second;

    wxASSERT_MSG( false, wxString::Format( "Could not find cursor with ID %d", static_cast<int>( aIdKey ) ) );

    return wxNullCursor;
}
#endif

/* static */
const WX_CURSOR_TYPE CURSOR_STORE::GetCursor( KICURSOR aCursorType, bool aHiDPI )
{
    // Use a single cursor store instance
    static CURSOR_STORE store;

    bool useCustomCursors = true;

    if( COMMON_SETTINGS* commonSettings = Pgm().GetCommonSettings() )
        useCustomCursors = commonSettings->m_Appearance.use_custom_cursors;

    if( !useCustomCursors )
    {
        wxStockCursor stock = GetStockCursor( aCursorType );

        if( stock == wxCURSOR_MAX )
            stock = wxCURSOR_ARROW;

        return WX_CURSOR_TYPE( stock );
    }

    wxStockCursor stock = GetStockCursor( aCursorType );

    if( stock != wxCURSOR_MAX )
        return WX_CURSOR_TYPE( stock );

#if wxCHECK_VERSION( 3, 3, 0 )
    // For wx 3.3+, return the pre-built cursor bundle (aHiDPI is ignored as bundles contain both)
    return store.storeGetBundle( aCursorType );
#else
    return store.storeGetCursor( aCursorType, aHiDPI );
#endif
}

/* static */
wxStockCursor CURSOR_STORE::GetStockCursor( KICURSOR aCursorType )
{
    wxStockCursor stockCursor;
    switch( aCursorType )
    {
    case KICURSOR::MOVING:
        stockCursor = wxCURSOR_SIZING;
        break;
    case KICURSOR::BULLSEYE:
        stockCursor = wxCURSOR_BULLSEYE;
        break;
    case KICURSOR::HAND:
        stockCursor = wxCURSOR_HAND;
        break;
    case KICURSOR::ARROW:
        stockCursor = wxCURSOR_ARROW;
        break;
    default:
        stockCursor = wxCURSOR_MAX;
        break;
    }

    if( !KIPLATFORM::UI::IsStockCursorOk( stockCursor ) )
        stockCursor = wxCURSOR_MAX;

    return stockCursor;
}


/* static */
bool CURSOR_STORE::HasCrosshair( KICURSOR aCursorType )
{
    switch( aCursorType )
    {
    case KICURSOR::DEFAULT:
    case KICURSOR::ARROW:
    case KICURSOR::BULLSEYE: return true;
    default:                 return cursors_defs.contains( aCursorType );
    }
}


/* static */
wxImage CURSOR_STORE::DrawCrosshair( const wxImage& aPicture, wxPoint& aHotspot, const KIGFX::COLOR4D& aColor,
                                     int aSize, int aLineWidth )
{
    const int outline = 1;
    const int arm = aSize / 2;
    const int before = ( aLineWidth - 1 ) / 2; // pixels of the line above and left of the centre
    const int after = aLineWidth / 2;         // and below and right of it

    wxPoint centre( arm + outline, arm + outline );
    wxSize  size( 2 * centre.x + 1, 2 * centre.y + 1 );

    if( aPicture.IsOk() )
    {
        centre.x = std::max( centre.x, aHotspot.x );
        centre.y = std::max( centre.y, aHotspot.y );
        size.x = centre.x + std::max( arm + outline + 1, aPicture.GetWidth() - aHotspot.x );
        size.y = centre.y + std::max( arm + outline + 1, aPicture.GetHeight() - aHotspot.y );
    }

    wxImage image( size );
    image.InitAlpha();
    std::fill_n( image.GetAlpha(), size.x * size.y, wxIMAGE_ALPHA_TRANSPARENT );

    if( aPicture.IsOk() )
    {
        const wxPoint origin = centre - aHotspot;

        for( int y = 0; y < aPicture.GetHeight(); ++y )
        {
            for( int x = 0; x < aPicture.GetWidth(); ++x )
            {
                if( aPicture.IsTransparent( x, y, 1 ) )
                    continue;

                image.SetRGB( origin.x + x, origin.y + y, aPicture.GetRed( x, y ), aPicture.GetGreen( x, y ),
                              aPicture.GetBlue( x, y ) );
                image.SetAlpha( origin.x + x, origin.y + y,
                                aPicture.HasAlpha() ? aPicture.GetAlpha( x, y ) : wxIMAGE_ALPHA_OPAQUE );
            }
        }
    }

    auto fill = [&]( int aLeft, int aTop, int aRight, int aBottom, const KIGFX::COLOR4D& aFill )
    {
        for( int y = std::max( centre.y + aTop, 0 ); y <= std::min( centre.y + aBottom, size.y - 1 ); ++y )
        {
            for( int x = std::max( centre.x + aLeft, 0 ); x <= std::min( centre.x + aRight, size.x - 1 ); ++x )
            {
                image.SetRGB( x, y, static_cast<unsigned char>( aFill.r * 255 ),
                              static_cast<unsigned char>( aFill.g * 255 ),
                              static_cast<unsigned char>( aFill.b * 255 ) );
                image.SetAlpha( x, y, static_cast<unsigned char>( aFill.a * 255 ) );
            }
        }
    };

    // A cursor cannot invert what is below it, so an outline makes it visible on its own colour
    const KIGFX::COLOR4D contrast =
            ( aColor.GetBrightness() > 0.5 ? KIGFX::COLOR4D( 0, 0, 0, 1 ) : KIGFX::COLOR4D( 1, 1, 1, 1 ) )
                    .WithAlpha( aColor.a * 0.6 );

    fill( -arm - outline, -before - outline, arm + outline, after + outline, contrast );
    fill( -before - outline, -arm - outline, after + outline, arm + outline, contrast );
    fill( -arm, -before, arm, after, aColor );
    fill( -before, -arm, after, arm, aColor );

    aHotspot = centre;
    return image;
}


#ifdef __WXMSW__
/// A cursor with the pixels of \a aImage. wxCursor scales an image to the size of the system cursors.
static HCURSOR createCursor( const wxImage& aImage, const wxPoint& aHotspot )
{
    const int width = aImage.GetWidth();
    const int height = aImage.GetHeight();

    BITMAPV5HEADER header = {};
    header.bV5Size = sizeof( header );
    header.bV5Width = width;
    header.bV5Height = -height; // top row first
    header.bV5Planes = 1;
    header.bV5BitCount = 32;
    header.bV5Compression = BI_BITFIELDS;
    header.bV5RedMask = 0x00FF0000;
    header.bV5GreenMask = 0x0000FF00;
    header.bV5BlueMask = 0x000000FF;
    header.bV5AlphaMask = 0xFF000000;

    void*   bits = nullptr;
    HDC     screen = ::GetDC( nullptr );
    HBITMAP colour = ::CreateDIBSection( screen, reinterpret_cast<BITMAPINFO*>( &header ), DIB_RGB_COLORS, &bits,
                                         nullptr, 0 );
    ::ReleaseDC( nullptr, screen );

    HBITMAP mask = ::CreateBitmap( width, height, 1, 1, nullptr );
    HCURSOR cursor = nullptr;

    if( colour && mask )
    {
        DWORD* pixel = static_cast<DWORD*>( bits );

        for( int y = 0; y < height; ++y )
        {
            for( int x = 0; x < width; ++x )
            {
                *pixel++ = static_cast<DWORD>( aImage.GetAlpha( x, y ) ) << 24
                           | static_cast<DWORD>( aImage.GetRed( x, y ) ) << 16
                           | static_cast<DWORD>( aImage.GetGreen( x, y ) ) << 8
                           | static_cast<DWORD>( aImage.GetBlue( x, y ) );
            }
        }

        ICONINFO info = {};
        info.fIcon = FALSE;
        info.xHotspot = aHotspot.x;
        info.yHotspot = aHotspot.y;
        info.hbmMask = mask;
        info.hbmColor = colour;

        cursor = ::CreateIconIndirect( &info );
    }

    if( colour )
        ::DeleteObject( colour );

    if( mask )
        ::DeleteObject( mask );

    return cursor;
}
#endif


/* static */
WX_CURSOR_TYPE CURSOR_STORE::GetCrosshair( KICURSOR aCursorType, const KIGFX::COLOR4D& aColor, int aSize,
                                           int aLineWidth, bool aHiDPI )
{
#ifdef __WXMSW__
    // wxCursor does not delete a handle it is given, so every one is made once and kept
    static std::map<std::tuple<KICURSOR, wxUint32, int, int, bool>, HCURSOR> handles;

    HCURSOR& handle = handles[{ aCursorType, aColor.ToColour().GetRGBA(), aSize, aLineWidth, aHiDPI }];

    if( handle )
    {
        wxCursor cursor;
        cursor.SetHCURSOR( reinterpret_cast<WXHCURSOR>( handle ) );
        return WX_CURSOR_TYPE( cursor );
    }
#endif

    wxImage picture;
    wxPoint hotspot;

    if( auto it = cursors_defs.find( aCursorType ); it != cursors_defs.end() )
    {
        const CURSOR_DEF& def = aHiDPI ? it->second.back() : it->second.front();

        picture = wxImage( def.m_xpm );
        hotspot = def.m_hotspot;
    }

    wxImage image = DrawCrosshair( picture, hotspot, aColor, aSize, aLineWidth );

#ifdef __WXMSW__
    wxCursor cursor;

    handle = createCursor( image, hotspot );

    if( handle )
        cursor.SetHCURSOR( reinterpret_cast<WXHCURSOR>( handle ) );

    return WX_CURSOR_TYPE( cursor );
#else
    image.SetOption( wxIMAGE_OPTION_CUR_HOTSPOT_X, hotspot.x );
    image.SetOption( wxIMAGE_OPTION_CUR_HOTSPOT_Y, hotspot.y );

    return WX_CURSOR_TYPE( wxCursor( image ) );
#endif
}

#version 450

layout( set = 0, binding = 1 ) uniform CursorUBO
{
    vec2  cursorPos;        // Cursor position in NDC [-1, 1]
    vec2  viewport;
    vec4  crosshairColor;
    vec4  snapColor;
    float crosshairWidth;   // Width in pixels
    float snapRadius;       // Snap indicator radius in pixels
    int   showSnap;
    int   cursorType;       // 0 = small cross, 1 = fullscreen, 2 = diagonal 45°, 3 = none
    float cursorSize;       // Small cross extent in pixels
    float _pad0;
    vec2  snapPos;          // Snap indicator position in NDC [-1, 1]
};

layout( location = 0 ) in vec2 fragUV;
layout( location = 0 ) out vec4 outColor;

void main()
{
    // Measured from a corner, pixel centres sit on half pixels for any viewport size. Snap to the centre
    // because an arm's end is a tie that interpolation error would break.
    vec2 pixelPos = floor( fragUV * viewport ) + 0.5;
    vec2 cursorPixelPos = ( cursorPos * 0.5 + 0.5 ) * viewport;
    cursorPixelPos = floor( cursorPixelPos ) + 0.5;

    vec2 diff = pixelPos - cursorPixelPos;

    float halfW = crosshairWidth * 0.5;
    float crossAlpha = 0.0;

    if( cursorType == 0 )
    {
        // Small crosshair of H/V lines limited to cursorSize pixels around the cursor
        float halfSize = cursorSize * 0.5;
        float hExtent = step( abs( diff.x ), halfSize );
        float vExtent = step( abs( diff.y ), halfSize );
        float alphaH = step( abs( diff.y ), halfW ) * hExtent;
        float alphaV = step( abs( diff.x ), halfW ) * vExtent;
        crossAlpha = max( alphaH, alphaV );
    }
    else if( cursorType == 2 )
    {
        // Fullscreen 45° diagonal crosshair
        float distPos = abs( diff.x - diff.y ) * 0.70710678;
        float distNeg = abs( diff.x + diff.y ) * 0.70710678;
        float alphaPos = step( distPos, halfW );
        float alphaNeg = step( distNeg, halfW );
        crossAlpha = max( alphaPos, alphaNeg );
    }
    else if( cursorType == 1 )
    {
        // Fullscreen horizontal/vertical crosshair (default)
        float alphaH = step( abs( diff.y ), halfW );
        float alphaV = step( abs( diff.x ), halfW );
        crossAlpha = max( alphaH, alphaV );
    }

    // Snap indicator, a dot with an outline that keeps it visible on its own colour
    float snapAlpha = 0.0;
    vec3  snapFill = snapColor.rgb;

    if( showSnap != 0 )
    {
        float dist = length( pixelPos - ( snapPos * 0.5 + 0.5 ) * viewport );
        float light = step( 0.5, dot( snapColor.rgb, vec3( 0.299, 0.587, 0.114 ) ) );

        snapFill = mix( snapColor.rgb, vec3( 1.0 - light ), smoothstep( snapRadius - 0.5, snapRadius + 0.5, dist ) );
        snapAlpha = 1.0 - smoothstep( snapRadius + 1.0, snapRadius + 2.0, dist );
    }

    if( snapAlpha > crossAlpha )
        outColor = vec4( snapFill, snapColor.a * snapAlpha );
    else if( crossAlpha > 0.004 )
        outColor = vec4( crosshairColor.rgb, crosshairColor.a * crossAlpha );
    else
        discard;
}

#version 450

layout( set = 0, binding = 0 ) uniform sampler2D srcTexture;

layout( location = 0 ) in vec2 fragUV;
layout( location = 0 ) out vec4 outColor;

void main()
{
    vec2  size = vec2( textureSize( srcTexture, 0 ) );
    ivec2 factor = ivec2( round( fwidth( fragUV ) * size ) );

    // Up to two texels per pixel the linear filter is their exact average
    if( max( factor.x, factor.y ) <= 2 )
    {
        outColor = texture( srcTexture, fragUV );
        return;
    }

    ivec2 first = ivec2( round( fragUV * size - 0.5 * vec2( factor ) ) );
    vec4  sum = vec4( 0.0 );

    for( int y = 0; y < factor.y; ++y )
    {
        for( int x = 0; x < factor.x; ++x )
            sum += texelFetch( srcTexture, clamp( first + ivec2( x, y ), ivec2( 0 ), ivec2( size ) - 1 ), 0 );
    }

    outColor = sum / float( factor.x * factor.y );
}

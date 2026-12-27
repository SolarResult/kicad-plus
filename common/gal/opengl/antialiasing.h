/*
* This program source code file is part of KICAD, a free EDA CAD application.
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

#ifndef OPENGL_ANTIALIASING_H__
#define OPENGL_ANTIALIASING_H__

#include <memory>
#include <gal/opengl/shader.h>
#include <math/vector2d.h>

namespace KIGFX {

class OPENGL_COMPOSITOR;

class OPENGL_PRESENTOR
{
public:
    virtual ~OPENGL_PRESENTOR()
    {
    }

    virtual bool Init() = 0;
    virtual unsigned int CreateBuffer() = 0;

    virtual VECTOR2I GetInternalBufferSize() = 0;
    virtual void OnLostBuffers() = 0;

    virtual void Begin() = 0;
    virtual void DrawBuffer( GLuint aBuffer ) = 0;
    virtual void Present() = 0;

    /// @return the number of rendered pixels per screen pixel along each axis.
    virtual int GetSupersamplingFactor() const { return 1; }
};


class ANTIALIASING_NONE : public OPENGL_PRESENTOR
{
public:
    ANTIALIASING_NONE( OPENGL_COMPOSITOR* aCompositor );

    bool Init() override;
    unsigned int CreateBuffer() override;

    VECTOR2I GetInternalBufferSize() override;
    void OnLostBuffers() override;

    void Begin() override;
    void DrawBuffer( GLuint aBuffer ) override;
    void Present() override;

private:
    OPENGL_COMPOSITOR* compositor;
};


class ANTIALIASING_SUPERSAMPLING : public OPENGL_PRESENTOR
{
public:
    /**
     * @param aFactor is the requested supersampling factor per axis.  It is lowered if the render
     *                buffers would get too large.
     */
    ANTIALIASING_SUPERSAMPLING( OPENGL_COMPOSITOR* aCompositor, int aFactor = 2 );

    bool Init() override;
    unsigned int CreateBuffer() override;

    VECTOR2I GetInternalBufferSize() override;
    void OnLostBuffers() override;

    void Begin() override;
    void DrawBuffer( GLuint ) override;
    void Present() override;

    int GetSupersamplingFactor() const override { return factor; }

private:
    /// Pick the largest factor up to the requested one that the render buffers can handle.
    void updateFactor();

    void loadShaders();

    OPENGL_COMPOSITOR* compositor;

    int requestedFactor;
    int factor;

    unsigned int ssaaMainBuffer;
    bool areBuffersCreated;

    bool areShadersCreated;

    /// Box filter for factors above 2 (factor 2 uses a single bilinear sample)
    std::unique_ptr<SHADER> downsampleShader;
    GLint downsampleFactor;
    GLint downsampleTexelSize;
};

class ANTIALIASING_SMAA : public OPENGL_PRESENTOR
{
public:
    ANTIALIASING_SMAA( OPENGL_COMPOSITOR* aCompositor );

    bool Init() override;
    unsigned int CreateBuffer () override;

    VECTOR2I GetInternalBufferSize() override;
    void OnLostBuffers() override;

    void Begin() override;
    void DrawBuffer( GLuint buffer ) override;
    void Present() override;

private:
    void loadShaders();
    void updateUniforms();

    bool areBuffersInitialized;

    unsigned int smaaBaseBuffer;    // base + overlay temporary
    unsigned int smaaEdgesBuffer;
    unsigned int smaaBlendBuffer;

    // smaa shader lookup textures
    unsigned int smaaAreaTex;
    unsigned int smaaSearchTex;

    bool shadersLoaded;

    std::unique_ptr<SHADER> pass_1_shader;
    GLint pass_1_metrics;

    std::unique_ptr<SHADER> pass_2_shader;
    GLint pass_2_metrics;

    std::unique_ptr<SHADER> pass_3_shader;
    GLint pass_3_metrics;

    OPENGL_COMPOSITOR* compositor;
};

}

#endif

#pragma once

#include <FFGLSDK.h>

namespace residual
{
/**
	The host's GL state, saved on the way into a call and put back on the way
	out, whichever way out it is. The fleet's `HostGLState`.

	A plugin shares the host's context, and whatever it leaves changed is
	changed for everything the host draws next. Every `ffglex::Scoped*`
	binding CLEARS to 0 on exit rather than restoring, so before this the
	program and the vertex array came back as 0 whatever the host had, and
	ProcessOpenGL's own clean-up left units 0 to 4 holding no texture and unit
	0 active. `rstest --glstate` found every one of those.

	Some host state would also have broken the codec outright, so it is
	switched off (or unbound) for the duration and put back after:

	- **Blending.** The two DCT intermediates are float targets, and blending
	  applies to a float target: under a host's src-alpha blend the
	  coefficients (written with alpha 0) never changed from the clear, and
	  every frame decoded to garbage. Integer targets ignore blending, which is
	  why nothing else showed it.
	- **The scissor test, culling and the depth test.** A scissor clips every
	  pass to the host's box; culling of the wrong face drops the quad.
	- **A pixel unpack buffer** turns every allocation's null pointer into an
	  offset into the host's buffer (too small, so the texture is never
	  allocated and the effect fails); **a pixel pack buffer** sends the scene-
	  cut readback into the host's buffer instead of the one uint it is for.

	About thirty state queries a call, against a frame of motion search.
*/
class HostGLState
{
public:
	/// Texture units the passes bind: the motion select pass reads five.
	static constexpr int kUnits = 5;

	HostGLState()
	{
		glGetIntegerv( GL_VIEWPORT, viewport );
		blend       = glIsEnabled( GL_BLEND );
		depthTest   = glIsEnabled( GL_DEPTH_TEST );
		cullFace    = glIsEnabled( GL_CULL_FACE );
		scissorTest = glIsEnabled( GL_SCISSOR_TEST );
		glGetIntegerv( GL_CURRENT_PROGRAM, &program );
		glGetIntegerv( GL_VERTEX_ARRAY_BINDING, &vertexArray );
		glGetIntegerv( GL_ARRAY_BUFFER_BINDING, &arrayBuffer );
		glGetIntegerv( GL_PIXEL_PACK_BUFFER_BINDING, &packBuffer );
		glGetIntegerv( GL_PIXEL_UNPACK_BUFFER_BINDING, &unpackBuffer );
		glGetIntegerv( GL_DRAW_FRAMEBUFFER_BINDING, &drawFramebuffer );
		glGetIntegerv( GL_READ_FRAMEBUFFER_BINDING, &readFramebuffer );
		glGetIntegerv( GL_ACTIVE_TEXTURE, &activeTexture );
		for( int u = 0; u < kUnits; ++u )
		{
			glActiveTexture( static_cast< GLenum >( GL_TEXTURE0 + u ) );
			glGetIntegerv( GL_TEXTURE_BINDING_2D, &textures[ u ] );
		}

		//Everything from here on -- including the texture an allocation binds
		//while it sizes itself -- lands on a unit saved above, not on
		//whichever one the host happened to leave active.
		glActiveTexture( GL_TEXTURE0 );
		glDisable( GL_BLEND );
		glDisable( GL_DEPTH_TEST );
		glDisable( GL_CULL_FACE );
		glDisable( GL_SCISSOR_TEST );
		glBindBuffer( GL_PIXEL_PACK_BUFFER, 0 );
		glBindBuffer( GL_PIXEL_UNPACK_BUFFER, 0 );
	}

	~HostGLState()
	{
		for( int u = kUnits - 1; u >= 0; --u )
		{
			glActiveTexture( static_cast< GLenum >( GL_TEXTURE0 + u ) );
			glBindTexture( GL_TEXTURE_2D, static_cast< GLuint >( textures[ u ] ) );
		}
		glActiveTexture( static_cast< GLenum >( activeTexture ) );
		glUseProgram( static_cast< GLuint >( program ) );
		glBindVertexArray( static_cast< GLuint >( vertexArray ) );
		glBindBuffer( GL_ARRAY_BUFFER, static_cast< GLuint >( arrayBuffer ) );
		glBindBuffer( GL_PIXEL_PACK_BUFFER, static_cast< GLuint >( packBuffer ) );
		glBindBuffer( GL_PIXEL_UNPACK_BUFFER, static_cast< GLuint >( unpackBuffer ) );
		glBindFramebuffer( GL_DRAW_FRAMEBUFFER, static_cast< GLuint >( drawFramebuffer ) );
		glBindFramebuffer( GL_READ_FRAMEBUFFER, static_cast< GLuint >( readFramebuffer ) );
		glViewport( viewport[ 0 ], viewport[ 1 ], viewport[ 2 ], viewport[ 3 ] );
		set( GL_BLEND, blend );
		set( GL_DEPTH_TEST, depthTest );
		set( GL_CULL_FACE, cullFace );
		set( GL_SCISSOR_TEST, scissorTest );
	}

	HostGLState( const HostGLState& )            = delete;
	HostGLState& operator=( const HostGLState& ) = delete;

	/// The host's viewport, which the composite draws into.
	const GLint* Viewport() const
	{
		return viewport;
	}

private:
	static void set( GLenum capability, GLboolean on )
	{
		if( on )
			glEnable( capability );
		else
			glDisable( capability );
	}

	GLint viewport[ 4 ]     = {};
	GLboolean blend         = GL_FALSE;
	GLboolean depthTest     = GL_FALSE;
	GLboolean cullFace      = GL_FALSE;
	GLboolean scissorTest   = GL_FALSE;
	GLint program           = 0;
	GLint vertexArray       = 0;
	GLint arrayBuffer       = 0;
	GLint packBuffer        = 0;
	GLint unpackBuffer      = 0;
	GLint drawFramebuffer   = 0;
	GLint readFramebuffer   = 0;
	GLint activeTexture     = GL_TEXTURE0;
	GLint textures[ kUnits ] = {};
};

} // namespace residual

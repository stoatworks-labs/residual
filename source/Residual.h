#pragma once

#include "Buffer.h"
#include "Codec.h"
#include "Controls.h"
#include "Onset.h"
#include "StoatworksAboutParams.h"

#include <FFGLSDK.h>

#include <cstdint>
#include <string>
#include <vector>

/**
	Residual -- datamosh, built as a codec, as an FFGL effect.

	------------------------------------------------------------- the one idea

	Datamosh is not a glitch. It is a video decoder doing exactly its job with
	the wrong information. A P-frame is a field of motion vectors and a
	residual -- the correction -- applied to THE LAST FRAME THE DECODER
	RECONSTRUCTED. Take the I-frame away at a scene cut and the decoder keeps
	painting the old picture with the new scene's motion. Take the residual
	away and nothing ever corrects it. Repeat one frame's vectors and the
	pixels keep flowing that way. That is the bloom.

	So this is the codec: a block-matching motion estimator on luma, hierarchical
	over a small pyramid; a prediction from the decoder's own reconstructed
	frame, closed-loop, so error propagates the way it does in a real decoder; a
	quantised 8x8 DCT residual; a GOP with a scene-cut detector. And then
	controls that break exactly one piece at a time. Every datamosh look is a
	named failure of a named stage.

	------------------------------------------------------------- the state

	Two things persist across frames and both live on the GPU as integer
	textures: the DECODED frame, which is the next frame's reference, and the
	previous SOURCE frame, which is what the encoder searches against (an
	encoder matches source to source; the decoder applies the result to what
	it has). Everything else is rebuilt each frame.

	A resize reallocates both, and a reallocated buffer is cleared -- so the
	frame after a resize is an I-frame whatever Drop I says, and the log says
	so. There is nothing to predict from.

	------------------------------------------------------------- the clock

	The host's clock is used for one thing besides a line in the log: telling a
	NEW instant from the same one drawn again. Resolume draws each instant two
	or more times (the preview, the output, thumbnails) with SetTime restating
	the same time, and a codec that stepped per call coded the same picture
	again as a P-frame: the GOP, Vector Hold and the onset detector's counts
	ran two or three times as fast, a held vector field moved the picture that
	many times per instant, the closed loop healed or drifted that much faster,
	and the preview and the output disagreed. A repeat now composites the last
	decoded frame and changes nothing (`rstest --repeats`, `--repeat N`). The
	unit does not matter: a repeat restates the time exactly, and a real frame
	moves a millisecond clock by ~16 and a seconds one by ~0.016, both far past
	kRepeatSeconds. Everything else counts frames; see Onset.h for why that is
	a choice and not an omission.
*/
class Residual : public CFFGLPlugin
{
public:
	Residual();

	//CFFGLPlugin
	FFResult InitGL( const FFGLViewportStruct* vp ) override;
	FFResult ProcessOpenGL( ProcessOpenGLStruct* pGL ) override;
	FFResult DeInitGL() override;

	FFResult SetFloatParameter( unsigned int index, float value ) override;
	float GetFloatParameter( unsigned int index ) override;

	FFResult SetTime( double time ) override;

	char* GetTextParameter( unsigned int index ) override;

	/// Declared only so the About line can accept its own default.
	/// `instantiateGL` pushes every declared default back through the setters
	/// and deletes the whole instance if one fails, and CFFGLPlugin's
	/// SetTextParameter is a stub that returns exactly that failure. Omit this
	/// and the plugin cannot be created in any real host while every in-repo
	/// check still passes.
	FFResult SetTextParameter( unsigned int index, const char* value ) override;

	/// The order the host shows them in: the encoder, the residual, the
	/// breaks, and the view.
	enum ParamID : FFUInt32
	{
		//Encoder
		PT_BLOCK_SIZE,
		PT_SEARCH_RANGE,
		PT_HALF_PEL,
		PT_GOP,
		PT_SCENE_CUT,
		PT_SCENE_THRESHOLD,

		//Residual
		PT_Q,
		PT_RESIDUAL_GAIN,
		PT_CHROMA_Q,

		//Mosh
		PT_DROP_I,
		PT_VECTOR_HOLD,
		PT_VECTOR_SCALE,
		PT_REFRESH,
		PT_AUDIO,

		//View
		PT_SHOW_VECTORS,
		PT_MIX,

		//About. FFGL has no window and cannot make one, so the name, the
		//version, the maker and the links are parameters the host draws with
		//everything else. Last in the enum, so no saved composition's
		//parameter ids shift when more arrive. See StoatworksAboutParams.h.
		PT_ABOUT_FIRST,
		PT_COUNT = PT_ABOUT_FIRST + stoatworks::about::kParamCount
	};

	//-----------------------------------------------------------------------
	// What the last frame did. The harness reads these; nothing in the
	// plugin's own operation does.
	//-----------------------------------------------------------------------

	/// True if the frame just rendered was an I-frame.
	bool LastFrameIntraForTest() const
	{
		return lastIntra;
	}
	/// True if an I-frame was due and was dropped.
	bool LastFrameDroppedForTest() const
	{
		return lastDropped;
	}
	/// True if the scene-cut detector fired on the frame just rendered.
	bool LastSceneCutForTest() const
	{
		return lastSceneCut;
	}
	/// True if vectors were estimated on the frame just rendered (as opposed
	/// to held from an earlier one).
	bool LastFrameEstimatedForTest() const
	{
		return lastEstimated;
	}
	/// The mean absolute luma difference per pixel after motion compensation.
	double LastMeanSadForTest() const
	{
		return lastMeanSad;
	}
	/// The onset detector.
	const residual::audio::Onset& OnsetForTest() const
	{
		return onset;
	}
	residual::audio::Onset& OnsetForTest()
	{
		return onset;
	}

	/// The decoded frame, RGBA8, row 0 at the bottom. Read straight out of
	/// the integer texture with GL_RGBA_INTEGER, so no conversion is involved.
	bool ReadDecodedForTest( std::vector< uint8_t >& out, int& width, int& height ) const;

	/// The level-0 vectors: four ints per block (x, y in HALF-PEL units, the
	/// SAD at that vector, spare), `blocksX` across, row 0 at the bottom.
	bool ReadVectorsForTest( std::vector< int32_t >& out, int& blocksX, int& blocksY ) const;

	//-----------------------------------------------------------------------
	// Negative controls. Each removes one term of the model so the harness
	// can show the check that depends on it fails.
	//-----------------------------------------------------------------------

	/// Predict from the previous SOURCE frame instead of the decoded one:
	/// open-loop. --drift must then fail.
	void SetOpenLoopForTest( bool openLoop )
	{
		openLoopForTest = openLoop;
	}

	/// Remove the tie-break: equal SADs go to the last candidate tried.
	/// --vectors on flat blocks must then fail.
	void SetTieBreakForTest( bool tieBreak )
	{
		tieBreakForTest = tieBreak;
	}

	/// Skip the one-uint readback that feeds the scene-cut decision, so the
	/// bench can say what the synchronisation costs against what the search
	/// costs. With it off the detector never fires.
	void SetReadbackForTest( bool readback )
	{
		readbackForTest = readback;
	}

	/// Count every draw as a new frame, as before repeats were detected: a
	/// take drawn three times per instant must then differ from one drawn
	/// once. --negative's eighth control.
	void SetRepeatGuardForTest( bool guard )
	{
		repeatGuardForTest = guard;
	}

private:
	/// Bring every buffer to this frame's shape. Returns false if GL refused;
	/// sets `referenceLost` if the decoded frame was reallocated.
	bool ensureBuffers( int width, int height, int blockSize, int levels, bool& referenceLost );

	/// The motion search at one pyramid level, coarsest first: SAD chunks,
	/// each merged by a select pass, landing in `target`. `finalHalfPel`
	/// writes half-pel units (level 0).
	void searchLevel( int level, int levels, int blockSize, int range, bool halfPel, int cur, int prv );

	/// Decide whether this frame is intra, from the GOP, the scene cut, the
	/// Refresh trigger, the Drop I latch and whether there is a reference at
	/// all. Records why in the lastXxx fields.
	bool decideIntra( bool referenceLost, bool estimated, double meanSad );

	/// Is this draw the instant the last one coded, drawn again? Updates the
	/// run of repeats; see kRepeatSeconds.
	bool isRepeat( int width, int height );

	/// The decoded frame (or a mix with the source, and the vector overlay)
	/// to the host's framebuffer and viewport.
	void composite( GLuint hostFbo, const GLint* hostViewport );

	void releaseBuffers();

	ffglex::FFGLShader copyShader;
	ffglex::FFGLShader lumaShader;
	ffglex::FFGLShader downsampleShader;
	/// One pair of motion programs per (block, pad) pair the levels can ask
	/// for: 8, 16 and 32 at level 0 with no pad, and 4, 8 and 16 with half
	/// their width of pad above it. See kMotionVariants in Residual.cpp.
	ffglex::FFGLShader motionSadShaders[ 6 ];
	ffglex::FFGLShader motionSelectShaders[ 6 ];
	ffglex::FFGLShader sadRowsShader;
	ffglex::FFGLShader sadTotalShader;
	ffglex::FFGLShader predictShader;
	ffglex::FFGLShader dctRowShader;
	ffglex::FFGLShader dctColShader;
	ffglex::FFGLShader idctColShader;
	ffglex::FFGLShader idctRowShader;
	ffglex::FFGLShader compositeShader;
	ffglex::FFGLScreenQuad quad;

	//-----------------------------------------------------------------------
	// Buffers. Fixed arrays, never std::vector: a Buffer owns GL ids and must
	// not be copied.
	//-----------------------------------------------------------------------
	residual::Buffer source[ 2 ];   ///< RGBA8UI, this frame and the last
	residual::Buffer decoded[ 2 ];  ///< RGBA8UI, the reconstruction, ping-ponged
	residual::Buffer pyramid[ 2 ][ residual::codec::kMaxLevels ]; ///< R8UI luma, per source
	residual::Buffer vectors[ residual::codec::kMaxLevels ];      ///< RGBA32I, one per level
	residual::Buffer vectorsScratch; ///< RGBA32I, the other half of the chunk merge's ping-pong
	residual::Buffer sads;           ///< R32I, one SAD per (block, candidate): 9x the block grid each way
	residual::Buffer predicted;     ///< RGBA8UI
	residual::Buffer coef[ 2 ];     ///< RGBA32F, padded to whole 8x8 blocks
	residual::Buffer sadRows;       ///< R32UI, 1 x blocksY
	residual::Buffer sadTotal;      ///< R32UI, 1 x 1

	int current = 0;///< which of source[] / decoded[] / pyramid[] is THIS frame

	/// Is decoded[ 1 - current ] a real reconstruction? False on the first
	/// frame, after InitGL, and after a resize.
	bool referenceValid = false;

	/// The picture size and block grid the buffers were last shaped for.
	int pictureWidth  = 0;
	int pictureHeight = 0;
	int blockSizeWas  = 0;
	int blocksX       = 0;
	int blocksY       = 0;

	/// The DCT basis, uploaded once per pass.
	float basis[ residual::codec::kTransform * residual::codec::kTransform ] = {};

	//-----------------------------------------------------------------------
	// The GOP and the breaks.
	//-----------------------------------------------------------------------
	int framesSinceIntra = 0;   ///< 1 on an I-frame (or a dropped one), then counting up
	int holdRemaining    = 0;   ///< frames the current vectors are still held for
	bool refreshPending  = false;///< the Refresh trigger, consumed by the next frame
	bool dropArmed       = false;///< Drop I = Next or On Onset: one I-frame will be dropped

	bool lastIntra     = false;
	bool lastDropped   = false;
	bool lastSceneCut  = false;
	bool lastEstimated = false;
	double lastMeanSad = 0.0;

	residual::audio::Onset onset;

	bool openLoopForTest    = false;
	bool tieBreakForTest    = true;
	bool readbackForTest    = true;
	bool repeatGuardForTest = true;

	//-----------------------------------------------------------------------
	// The host's clock: logged, and compared to tell a repeat from a frame.
	//
	// A draw whose host time moved by less than kRepeatSeconds (and not
	// backwards) since the last CODED draw is the same instant again: it
	// composites the last decoded frame and moves nothing -- not the GOP, the
	// hold, the latch, the detector, the reference, nor drawTime itself, so a
	// run of tiny steps cannot creep forward into looking like a new instant.
	// More than kMaxRepeats in a row is a clock that has stopped, and every
	// draw codes a frame again until it moves. A host that never calls
	// SetTime never repeats. The fleet's numbers.
	//-----------------------------------------------------------------------
	static constexpr double kRepeatSeconds = 0.0005;
	static constexpr int kMaxRepeats       = 8;

	double hostTime    = -1.0;
	bool clockSeen     = false;///< SetTime has been called at least once
	double drawTime    = 0.0;  ///< the host time of the last coded draw
	bool drawTimeValid = false;///< and whether there was a clock to read then
	int repeatRun      = 0;    ///< repeats in a row, counted to kMaxRepeats + 1
	unsigned long long repeatsSeen = 0;///< for the log: how often this host draws an instant again
	int frameCount     = 0;

	float params[ PT_COUNT ] = {};

	/// GetTextParameter hands the host a bare pointer, so the string has to
	/// outlive the call.
	std::string aboutText;
};

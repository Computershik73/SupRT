//
// NoiseRenderer.h
// Draws NoiseBackground on Direct3D 11, feature level 9_3 (the phones of
// WP8.1), on a thread of its own, paced by vertical blanks (Present's sync
// interval, no timer): every blank, 60 frames a second, on a phone that keeps
// up, every second one on a phone that does not (Data/noisemath FramePacer).
// A fixed 30 looked choppy on the fast phones (Lumia 930).
//
// Threads. Each Start() runs one self-contained render thread: it creates its
// own device, context and swap chain, hands the swap chain to the UI thread
// (ISwapChainPanelNative::SetSwapChain works only there) and draws until its
// generation is superseded by Stop() or the next Start(). Nothing GPU-side is
// shared between two runs, so a thread still finishing its last frame never
// races the next one, and the UI thread never joins a thread (spec §7.2). The
// parameters it draws by - size, palette, circle - sit under a lock the thread
// holds only to copy them at the start of a frame. The palettes are copies, not
// pointers: the call screen hands colours made from a picture (M5), which no
// static array holds.
//
// Lifetime: the renderer lives in a shared_ptr held by the panel and by each
// running thread; the panel's callbacks are posted to the UI thread and hold
// the panel weakly. Device lost (DXGI_ERROR_DEVICE_REMOVED / RESET): the
// thread makes a new device and swap chain and hands that over.
//
// The buffer is half the panel's pixels; the compositor stretches it
// (IDXGISwapChain2::SetMatrixTransform, bilinear): the noise is soft anyway,
// and the GPU does a quarter of the work.
//

#pragma once

#include <atomic>
#include <functional>
#include <memory>

#include <dxgi1_3.h>

#include "Services\SrwLock.h"

namespace Sup
{
	namespace Controls
	{
		class NoiseRenderer : public std::enable_shared_from_this<NoiseRenderer>
		{
		public:
			// attach: the swap chain for the panel (UI thread). failed: Direct3D
			// cannot draw here (no device, below 9_3) - the panel falls back to a
			// plain fill (UI thread).
			NoiseRenderer(Windows::UI::Core::CoreDispatcher^ dispatcher,
				std::function<void(IDXGISwapChain1 *)> attach, std::function<void()> failed);

			// UI thread. Start: a new render thread (a running one stops after
			// its frame). Stop: the current one stops after its frame; with trim,
			// it calls IDXGIDevice3::Trim first (suspension); done runs on the UI
			// thread when it is out, or at once if none runs.
			void Start();
			void Stop(bool trim, std::function<void()> done);

			// Any thread. Sizes in DIPs, scales from SwapChainPanel::CompositionScale.
			void SetSize(float width, float height, float scaleX, float scaleY);
			void SetPalette(const uint32_t rgb[4], bool animate);  // darkest first
			void Reveal(float centerX, float centerY);  // the circle grows from here, now
			void Conceal(float centerX, float centerY);  // and closes onto here
			void ShowAll();
			void HideAll();

		private:
			NoiseRenderer(const NoiseRenderer &);
			NoiseRenderer &operator=(const NoiseRenderer &);

			struct Params
			{
				float width, height, scaleX, scaleY;  // DIPs and composition scale
				uint32_t fromPalette[4];
				uint32_t toPalette[4];
				double paletteAt;   // seconds; < 0: no cross-fade
				float centerX, centerY;
				double revealAt;    // seconds; < 0: no reveal running
				bool full;          // the circle covers everything
				bool closing;       // the reveal runs backwards (Conceal)
			};

			void Run(uint64_t generation);
			void OnExit(uint64_t generation);  // UI thread
			void Post(std::function<void()> fn);
			double Now() const;

			Windows::UI::Core::CoreDispatcher^ _dispatcher;
			std::function<void(IDXGISwapChain1 *)> _attach;
			std::function<void()> _failed;
			std::atomic<uint64_t> _generation;
			std::atomic<bool> _trim;
			// UI thread: the running thread's generation (0 none), the one Stop
			// waits for, and what to call when it is out.
			uint64_t _activeGen;
			uint64_t _stoppingGen;
			std::function<void()> _stopped;

			Services::SrwLock _lock;
			Params _params;  // under _lock

			LARGE_INTEGER _frequency;
			LARGE_INTEGER _epoch;
		};
	}
}

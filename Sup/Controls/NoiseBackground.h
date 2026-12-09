//
// NoiseBackground.h
// Sup's living background (spec §8.5): Perlin noise in Sup's emerald, or in
// red-orange when there is no network, behind the setup wizard, and in any four
// colours behind a call (M5: emerald, the peer's picture's, red) - MeeTube's
// PerlinBackground under Sup for MeeGo's header, here full screen and drawn
// by a shader (Controls/NoiseRenderer.h).
//
//   <c:NoiseBackground x:Name="Noise"/>
//
// Transparent until asked: Reveal grows it as a circle from a point to the
// farthest corner in 0.8 s, Conceal closes it back onto a point the same way
// (the wizard's end), ShowAll shows it whole, HideAll hides it. It draws
// while in the tree (Loaded / Unloaded) and the app is not suspended
// (Suspending: the render thread stops and trims the device, under the
// suspension's deferral, so the UI never waits for it), and is not covered:
// SetCovered(true) stops the thread while something opaque lies over the
// whole panel - the peer's video on the call screen, where a Lumia 520 should
// not draw a shader under a video decoder - and SetCovered(false) starts it.
//
// No Direct3D here (no device, below 9_3): a plain fill of the palette's
// middle colour, and Reveal fades it in over the same 0.8 s. Opacity is the
// page's for both (the wizard's final dissolve).
//
// UI thread only. Event handlers hold the panel weakly: a strong handler on
// its own events would keep it alive forever (C++/CX has no cycle collector).
//

#pragma once

#include <stdint.h>

#include <functional>
#include <memory>

namespace Sup
{
	namespace Controls
	{
		class NoiseRenderer;

		[Windows::Foundation::Metadata::WebHostHidden]
		public ref class NoiseBackground sealed : Windows::UI::Xaml::Controls::SwapChainPanel
		{
		public:
			NoiseBackground();

		internal:
			// Four 0xRRGGBB, darkest first; animate: cross-faded over 0.8 s.
			void SetPalette(const uint32_t rgb[4], bool animate);
			void SetCovered(bool covered);
			// done: on the UI thread when the circle has reached the corners.
			void Reveal(Windows::Foundation::Point center, std::function<void()> done);
			// done: when the circle has closed; the panel is hidden then.
			void Conceal(Windows::Foundation::Point center, std::function<void()> done);
			void ShowAll();
			void HideAll();

		private:
			enum class Shown { Hidden, Revealing, All };

			void OnLoaded();
			void OnUnloaded();
			void OnLayout();
			void OnSuspending(Windows::ApplicationModel::SuspendingEventArgs^ e);
			void OnResuming();
			void OnFailed();
			void ApplyFill();
			void Circle(bool open, Windows::Foundation::Point center, std::function<void()> done);

			std::shared_ptr<NoiseRenderer> _renderer;
			bool _fill;      // no Direct3D: a plain fill
			uint32_t _palette[4];
			bool _covered;
			bool _inTree;
			Shown _shown;
			Windows::UI::Xaml::DispatcherTimer^ _revealTimer;
			std::function<void()> _revealDone;
			Windows::Foundation::EventRegistrationToken _suspending;
			Windows::Foundation::EventRegistrationToken _resuming;
		};
	}
}

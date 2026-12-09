//
// NoiseBackground.cpp
//

#include "pch.h"
#include "Controls\NoiseBackground.h"
#include "Controls\NoiseRenderer.h"

#include <windows.ui.xaml.media.dxinterop.h>
#include <string.h>
#include <wrl\client.h>

#include "Data\noisemath.h"

using namespace Sup::Controls;

using Microsoft::WRL::ComPtr;
using namespace Platform;
using namespace Windows::ApplicationModel;
using namespace Windows::Foundation;
using namespace Windows::UI;
using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Media;
using namespace Windows::UI::Xaml::Media::Animation;

namespace
{
	TimeSpan Seconds(double s)
	{
		TimeSpan t;
		t.Duration = static_cast<long long>(s * 10000000);
		return t;
	}

	Color Rgb(uint32_t rgb)
	{
		return ColorHelper::FromArgb(0xFF, (rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF);
	}
}

NoiseBackground::NoiseBackground()
	: _fill(false), _covered(false), _inTree(false), _shown(Shown::Hidden)
{
	memcpy(_palette, sup::data::kSupPalette, sizeof(_palette));
	WeakReference weak(this);
	Loaded += ref new RoutedEventHandler([weak](Object^, RoutedEventArgs^)
	{
		if (NoiseBackground^ self = weak.Resolve<NoiseBackground>())
		{
			self->OnLoaded();
		}
	});
	Unloaded += ref new RoutedEventHandler([weak](Object^, RoutedEventArgs^)
	{
		if (NoiseBackground^ self = weak.Resolve<NoiseBackground>())
		{
			self->OnUnloaded();
		}
	});
	SizeChanged += ref new SizeChangedEventHandler([weak](Object^, SizeChangedEventArgs^)
	{
		if (NoiseBackground^ self = weak.Resolve<NoiseBackground>())
		{
			self->OnLayout();
		}
	});
	CompositionScaleChanged += ref new TypedEventHandler<Windows::UI::Xaml::Controls::SwapChainPanel^, Object^>(
		[weak](Windows::UI::Xaml::Controls::SwapChainPanel^, Object^)
	{
		if (NoiseBackground^ self = weak.Resolve<NoiseBackground>())
		{
			self->OnLayout();
		}
	});

	_renderer = std::make_shared<NoiseRenderer>(Dispatcher,
		[weak](IDXGISwapChain1 *swap)
		{
			NoiseBackground^ self = weak.Resolve<NoiseBackground>();
			if (self == nullptr)
			{
				return;
			}
			ComPtr<ISwapChainPanelNative> native;
			if (SUCCEEDED(reinterpret_cast<IUnknown *>(self)->QueryInterface(IID_PPV_ARGS(&native))))
			{
				native->SetSwapChain(swap);
			}
		},
		[weak]()
		{
			if (NoiseBackground^ self = weak.Resolve<NoiseBackground>())
			{
				self->OnFailed();
			}
		});
}

void NoiseBackground::OnLoaded()
{
	_inTree = true;
	WeakReference weak(this);
	_suspending = Application::Current->Suspending += ref new SuspendingEventHandler([weak](Object^, SuspendingEventArgs^ e)
	{
		if (NoiseBackground^ self = weak.Resolve<NoiseBackground>())
		{
			self->OnSuspending(e);
		}
	});
	_resuming = Application::Current->Resuming += ref new EventHandler<Object^>([weak](Object^, Object^)
	{
		if (NoiseBackground^ self = weak.Resolve<NoiseBackground>())
		{
			self->OnResuming();
		}
	});
	OnLayout();
	if (!_fill && !_covered)
	{
		_renderer->Start();
	}
}

void NoiseBackground::OnUnloaded()
{
	_inTree = false;
	Application::Current->Suspending -= _suspending;
	Application::Current->Resuming -= _resuming;
	_renderer->Stop(false, nullptr);
}

void NoiseBackground::OnLayout()
{
	_renderer->SetSize(static_cast<float>(ActualWidth), static_cast<float>(ActualHeight), CompositionScaleX,
		CompositionScaleY);
}

void NoiseBackground::OnSuspending(SuspendingEventArgs^ e)
{
	SuspendingDeferral^ deferral = e->SuspendingOperation->GetDeferral();
	_renderer->Stop(true, [deferral]() { deferral->Complete(); });
}

void NoiseBackground::OnResuming()
{
	if (_inTree && !_fill && !_covered)
	{
		_renderer->Start();
	}
}

void NoiseBackground::OnFailed()
{
	_fill = true;
	ApplyFill();
	Opacity = _shown == Shown::Hidden ? 0 : 1;
}

void NoiseBackground::ApplyFill()
{
	Background = ref new SolidColorBrush(Rgb(_palette[1]));
}

void NoiseBackground::SetPalette(const uint32_t rgb[4], bool animate)
{
	memcpy(_palette, rgb, sizeof(_palette));
	_renderer->SetPalette(rgb, animate);
	if (_fill)
	{
		ApplyFill();
	}
}

void NoiseBackground::SetCovered(bool covered)
{
	if (covered == _covered)
	{
		return;
	}
	_covered = covered;
	if (!_inTree || _fill)
	{
		return;
	}
	if (covered)
	{
		_renderer->Stop(false, nullptr);
	}
	else
	{
		_renderer->Start();
	}
}

void NoiseBackground::Reveal(Point center, std::function<void()> done)
{
	Circle(true, center, done);
}

void NoiseBackground::Conceal(Point center, std::function<void()> done)
{
	Circle(false, center, done);
}

void NoiseBackground::Circle(bool open, Point center, std::function<void()> done)
{
	_shown = Shown::Revealing;
	if (open)
	{
		_renderer->Reveal(center.X, center.Y);
	}
	else
	{
		_renderer->Conceal(center.X, center.Y);
	}
	if (_fill)
	{
		Opacity = open ? 0 : 1;
		auto fade = ref new DoubleAnimation();
		fade->From = open ? 0.0 : 1.0;
		fade->To = open ? 1.0 : 0.0;
		fade->Duration = DurationHelper::FromTimeSpan(Seconds(sup::data::kRevealSeconds));
		auto board = ref new Storyboard();
		Storyboard::SetTarget(fade, this);
		Storyboard::SetTargetProperty(fade, L"Opacity");
		board->Children->Append(fade);
		board->Begin();
	}
	// The same time with Direct3D and without: the page sequences by it.
	if (_revealTimer != nullptr)
	{
		_revealTimer->Stop();
	}
	_revealDone = done;
	_revealTimer = ref new DispatcherTimer();
	_revealTimer->Interval = Seconds(sup::data::kRevealSeconds);
	WeakReference weak(this);
	_revealTimer->Tick += ref new EventHandler<Object^>([weak, open](Object^, Object^)
	{
		NoiseBackground^ self = weak.Resolve<NoiseBackground>();
		if (self == nullptr)
		{
			return;
		}
		self->_revealTimer->Stop();
		self->_revealTimer = nullptr;
		if (open)
		{
			self->_shown = Shown::All;
		}
		else
		{
			self->HideAll();
		}
		std::function<void()> finished = self->_revealDone;
		self->_revealDone = nullptr;
		if (finished)
		{
			finished();
		}
	});
	_revealTimer->Start();
}

void NoiseBackground::ShowAll()
{
	_shown = Shown::All;
	_renderer->ShowAll();
	if (_fill)
	{
		Opacity = 1;
	}
}

void NoiseBackground::HideAll()
{
	_shown = Shown::Hidden;
	_renderer->HideAll();
	if (_fill)
	{
		Opacity = 0;
	}
}

//
// ProfilePhoto.xaml.cpp
//

#include "pch.h"
#include "Views\ProfilePhoto.xaml.h"
#include "Controls\Messages\MessageMedia.h"
#include "Data\utf.h"

#include <cmath>

using namespace Sup::Views;

using namespace concurrency;
using namespace Platform;
using namespace Windows::Foundation;
using namespace Windows::Storage;
using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Controls;
using namespace Windows::UI::Xaml::Media;
using namespace Windows::UI::Xaml::Media::Animation;
using namespace Windows::UI::Xaml::Media::Imaging;

namespace
{
	const double kSize = 160;            // 200 x 0.8
	const int64_t kEnterTicks = 3000000;  // 0.3 s
	const int64_t kExitTicks = 2000000;   // 0.2 s

	double Scale()
	{
		return Windows::Graphics::Display::DisplayInformation::GetForCurrentView()->RawPixelsPerViewPixel;
	}

	Duration Ticks(int64_t ticks)
	{
		TimeSpan t;
		t.Duration = ticks;
		return Duration(t);
	}

	DoubleAnimation^ Animate(DependencyObject^ target, String^ property, double from, double to, int64_t ticks,
		EasingFunctionBase^ ease)
	{
		auto a = ref new DoubleAnimation();
		a->From = from;
		a->To = to;
		a->Duration = Ticks(ticks);
		a->EasingFunction = ease;
		Storyboard::SetTarget(a, target);
		Storyboard::SetTargetProperty(a, property);
		return a;
	}

	String^ Uri16(String^ corePath)
	{
		if (corePath == nullptr || corePath->IsEmpty())
		{
			return nullptr;
		}
		return Sup::Controls::LocalUri(sup::data::utf8(corePath->Data(), corePath->Length()));
	}
}

ProfilePhoto::ProfilePhoto()
	: _avatarPath(L""), _photoPath(L""), _generation(0), _zoomed(false)
{
	InitializeComponent();
}

void ProfilePhoto::SetPhoto(String^ avatarPath, String^ photoPath, bool group)
{
	if (avatarPath == _avatarPath && photoPath == _photoPath && Picture->Source != nullptr)
	{
		return;
	}
	_avatarPath = avatarPath;
	_photoPath = photoPath;
	const int generation = ++_generation;
	String^ path = !photoPath->IsEmpty() ? photoPath : avatarPath;
	if (path->IsEmpty())
	{
		auto fallback = ref new BitmapImage();
		fallback->UriSource = ref new Uri(group ? L"ms-appx:///Assets/Wa/default-group-icon.png"
			: L"ms-appx:///Assets/Wa/default-contact-icon.png");
		Picture->Source = fallback;
		return;
	}
	WeakReference weak(this);
	Load(path, static_cast<int>(std::ceil(kSize * Scale())), [weak, generation](ImageSource^ image)
	{
		ProfilePhoto^ self = weak.Resolve<ProfilePhoto>();
		if (self != nullptr && image != nullptr && self->_generation == generation)
		{
			self->Picture->Source = image;
		}
	});
}

void ProfilePhoto::SetZoomHost(Panel^ host, UIElement^ content)
{
	_host = host;
	_content = content;
}

void ProfilePhoto::Load(String^ path, int pixelWidth, std::function<void(ImageSource^)> done)
{
	Sup::Controls::DecodePicture(Uri16(path), pixelWidth, done);
}

void ProfilePhoto::OnTap(Object^ sender, RoutedEventArgs^ e)
{
	(void) sender;
	(void) e;
	if (!_zoomed && !_photoPath->IsEmpty() && _host != nullptr)
	{
		Zoom();
	}
}

void ProfilePhoto::Zoom()
{
	const double width = _host->ActualWidth;
	const double height = _host->ActualHeight;
	if (width <= 0)
	{
		return;
	}
	if (_large == nullptr)
	{
		_large = ref new Image();
		_large->Stretch = Stretch::Uniform;
		_large->HorizontalAlignment = Windows::UI::Xaml::HorizontalAlignment::Left;
		_large->VerticalAlignment = Windows::UI::Xaml::VerticalAlignment::Top;
		_large->RenderTransform = ref new CompositeTransform();
		_host->Children->Append(_large);
	}
	_large->Width = width;
	_large->Height = width;
	_large->Opacity = 1;
	_large->Source = Picture->Source;  // the small one at once, the full one when decoded
	_large->Visibility = Windows::UI::Xaml::Visibility::Visible;
	const int generation = _generation;
	WeakReference weak(this);
	Load(_photoPath, static_cast<int>(std::ceil(width * Scale())), [weak, generation](ImageSource^ image)
	{
		ProfilePhoto^ self = weak.Resolve<ProfilePhoto>();
		if (self != nullptr && image != nullptr && self->_generation == generation && self->_zoomed)
		{
			self->_large->Source = image;
		}
	});

	// EnterProfileImage 2.16: from the picture's place and size to the page's middle.
	const Point at = Picture->TransformToVisual(_host)->TransformPoint(Point(0, 0));
	const double startScale = kSize / width;
	auto ease = ref new ExponentialEase();
	ease->Exponent = 6;
	ease->EasingMode = EasingMode::EaseOut;
	auto board = ref new Storyboard();
	CompositeTransform^ t = safe_cast<CompositeTransform^>(_large->RenderTransform);
	board->Children->Append(Animate(_content, L"Opacity", 1, 0, 1000000, nullptr));
	board->Children->Append(Animate(t, L"TranslateX", at.X, 0, kEnterTicks, ease));
	board->Children->Append(Animate(t, L"TranslateY", at.Y, (height - width) / 2, kEnterTicks, ease));
	board->Children->Append(Animate(t, L"ScaleX", startScale, 1, kEnterTicks, ease));
	board->Children->Append(Animate(t, L"ScaleY", startScale, 1, kEnterTicks, ease));
	if (_running != nullptr)
	{
		_running->Stop();
	}
	_running = board;
	_content->IsHitTestVisible = false;
	board->Begin();
	_zoomed = true;
	if (ZoomChanged)
	{
		ZoomChanged(true);
	}
}

bool ProfilePhoto::Unzoom()
{
	if (!_zoomed)
	{
		return false;
	}
	_zoomed = false;
	// ExitProfileImage 2.16: back to the picture's place, fading.
	const double width = _host->ActualWidth;
	const double height = _host->ActualHeight;
	const Point at = Picture->TransformToVisual(_host)->TransformPoint(Point(0, 0));
	const double startScale = kSize / width;
	auto ease = ref new ExponentialEase();
	ease->Exponent = 6;
	ease->EasingMode = EasingMode::EaseOut;
	CompositeTransform^ t = safe_cast<CompositeTransform^>(_large->RenderTransform);
	auto board = ref new Storyboard();
	auto back = Animate(_content, L"Opacity", 0, 1, 1500000, nullptr);
	TimeSpan begin;
	begin.Duration = 500000;  // 0.05 s
	back->BeginTime = begin;
	board->Children->Append(back);
	board->Children->Append(Animate(_large, L"Opacity", 1, 0, kExitTicks, nullptr));
	board->Children->Append(Animate(t, L"TranslateX", 0, at.X, kExitTicks, ease));
	board->Children->Append(Animate(t, L"TranslateY", (height - width) / 2, at.Y, kExitTicks, ease));
	board->Children->Append(Animate(t, L"ScaleX", 1, startScale, kExitTicks, ease));
	board->Children->Append(Animate(t, L"ScaleY", 1, startScale, kExitTicks, ease));
	if (_running != nullptr)
	{
		_running->Stop();
	}
	_running = board;
	WeakReference weak(this);
	board->Completed += ref new EventHandler<Object^>([weak](Object^, Object^)
	{
		ProfilePhoto^ self = weak.Resolve<ProfilePhoto>();
		if (self != nullptr && !self->_zoomed)
		{
			self->_large->Visibility = Windows::UI::Xaml::Visibility::Collapsed;
			self->_content->IsHitTestVisible = true;
		}
	});
	board->Begin();
	if (ZoomChanged)
	{
		ZoomChanged(false);
	}
	return true;
}

void ProfilePhoto::Save(std::function<void(bool)> done)
{
	String^ uri = Uri16(_photoPath);
	if (uri == nullptr)
	{
		done(false);
		return;
	}
	create_task(StorageFile::GetFileFromApplicationUriAsync(ref new Uri(uri))).then([](StorageFile^ file)
	{
		return file->CopyAsync(KnownFolders::SavedPictures, file->Name, NameCollisionOption::GenerateUniqueName);
	}).then([done](task<StorageFile^> t)
	{
		try
		{
			t.get();
		}
		catch (Exception^)
		{
			done(false);
			return;
		}
		done(true);
	}, task_continuation_context::use_current());
}

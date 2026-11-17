//
// Motion.cpp
//

#include "pch.h"
#include "Controls\Motion.h"

using namespace Sup::Controls;

using namespace Platform;
using namespace Windows::Foundation;
using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Media::Animation;

namespace
{
	Windows::UI::ViewManagement::UISettings^ g_ui;  // UI thread only

	// A key time: 0 while the phone's animations are off, so every board made
	// here lands on its end at once and still says Completed.
	TimeSpan At(double s)
	{
		return Motion::Seconds(Motion::Enabled() ? s : 0);
	}

	DiscreteDoubleKeyFrame^ Hold(double at, double value)
	{
		auto frame = ref new DiscreteDoubleKeyFrame();
		frame->KeyTime = KeyTimeHelper::FromTimeSpan(At(at));
		frame->Value = value;
		return frame;
	}

	EasingDoubleKeyFrame^ Ease(double at, double value, double exponent, EasingMode mode = EasingMode::EaseOut)
	{
		auto ease = ref new ExponentialEase();
		ease->EasingMode = mode;
		ease->Exponent = exponent;
		auto frame = ref new EasingDoubleKeyFrame();
		frame->KeyTime = KeyTimeHelper::FromTimeSpan(At(at));
		frame->Value = value;
		frame->EasingFunction = ease;
		return frame;
	}

	void Add(Storyboard^ board, DependencyObject^ target, String^ property, DoubleAnimationUsingKeyFrames^ a)
	{
		Storyboard::SetTarget(a, target);
		Storyboard::SetTargetProperty(a, property);
		board->Children->Append(a);
	}
}

TimeSpan Motion::Seconds(double s)
{
	TimeSpan t;
	t.Duration = static_cast<long long>(s * 10000000);
	return t;
}

bool Motion::Enabled()
{
	try
	{
		if (g_ui == nullptr)
		{
			g_ui = ref new Windows::UI::ViewManagement::UISettings();
		}
		return g_ui->AnimationsEnabled;  // read each time: the setting may change while Sup runs
	}
	catch (Exception^)
	{
		return true;
	}
}

void Motion::Begin(Storyboard^ board)
{
	board->SpeedRatio = Enabled() ? 1.0 : 1000.0;
	board->Begin();
}

void Motion::Buzz(int ms)
{
	try
	{
		auto motor = Windows::Phone::Devices::Notification::VibrationDevice::GetDefault();
		motor->Vibrate(Seconds(ms / 1000.0));
		Windows::System::Threading::ThreadPoolTimer::CreateTimer(ref new Windows::System::Threading::TimerElapsedHandler(
			[motor](Windows::System::Threading::ThreadPoolTimer^)
		{
			try
			{
				motor->Cancel();
			}
			catch (Exception^)
			{
			}
		}), Seconds((ms + 20) / 1000.0));
	}
	catch (Exception^)
	{
	}
}

FrameworkElement^ Motion::TemplatePart(DependencyObject^ root, String^ name)
{
	const int n = Windows::UI::Xaml::Media::VisualTreeHelper::GetChildrenCount(root);
	for (int i = 0; i < n; ++i)
	{
		DependencyObject^ child = Windows::UI::Xaml::Media::VisualTreeHelper::GetChild(root, i);
		FrameworkElement^ element = dynamic_cast<FrameworkElement^>(child);
		if (element != nullptr && element->Name == name)
		{
			return element;
		}
		if (FrameworkElement^ found = TemplatePart(child, name))
		{
			return found;
		}
	}
	return nullptr;
}

void Motion::AddFlyIn(Storyboard^ board, DependencyObject^ target, String^ property, double delay)
{
	const double kOffset = 900;  // past the screen's width, in landscape too
	auto a = ref new DoubleAnimationUsingKeyFrames();
	a->KeyFrames->Append(Hold(0, kOffset));
	a->KeyFrames->Append(Hold(delay, kOffset));
	a->KeyFrames->Append(Ease(delay + 0.8, 0, 7));
	Add(board, target, property, a);
}

void Motion::AddTurnstileIn(Storyboard^ board, FrameworkElement^ target, double delay, UIElement^ hinge)
{
	auto projection = dynamic_cast<Windows::UI::Xaml::Media::PlaneProjection^>(target->Projection);
	if (projection == nullptr)
	{
		projection = ref new Windows::UI::Xaml::Media::PlaneProjection();
		target->Projection = projection;
	}
	// CenterOfRotationX is a fraction of target's width: the hinge's left edge
	// is that far to the left of target's own (a negative fraction).
	double centre = 0;
	if (hinge != nullptr && target->ActualWidth > 0)
	{
		const double x = target->TransformToVisual(hinge)->TransformPoint(Windows::Foundation::Point(0, 0)).X;
		centre = -x / target->ActualWidth;
	}
	projection->CenterOfRotationX = centre;
	auto a = ref new DoubleAnimationUsingKeyFrames();
	a->KeyFrames->Append(Hold(0, -80));
	a->KeyFrames->Append(Hold(delay, -80));
	a->KeyFrames->Append(Ease(delay + 0.35, 0, 6));
	Add(board, target, L"(UIElement.Projection).(PlaneProjection.RotationY)", a);
	auto shown = ref new DoubleAnimationUsingKeyFrames();
	shown->KeyFrames->Append(Hold(0, 0));
	shown->KeyFrames->Append(Hold(delay, 1));
	Add(board, target, L"Opacity", shown);
}

void Motion::AddBoardIn(Storyboard^ board, FrameworkElement^ target, double delay)
{
	auto projection = ref new Windows::UI::Xaml::Media::PlaneProjection();
	projection->CenterOfRotationY = 0;  // the top edge
	target->Projection = projection;
	auto a = ref new DoubleAnimationUsingKeyFrames();
	a->KeyFrames->Append(Hold(0, -60));
	a->KeyFrames->Append(Hold(delay, -60));
	a->KeyFrames->Append(Ease(delay + 0.3, 0, 6));
	Add(board, target, L"(UIElement.Projection).(PlaneProjection.RotationX)", a);
	auto shown = ref new DoubleAnimationUsingKeyFrames();
	shown->KeyFrames->Append(Hold(0, 0));
	shown->KeyFrames->Append(Hold(delay, 1));
	Add(board, target, L"Opacity", shown);
}

void Motion::BeginTurnstile(Storyboard^ board, const std::vector<UIElement^> &targets)
{
	std::vector<UIElement^> done(targets);
	board->Completed += ref new EventHandler<Object^>([board, done](Object^, Object^)
	{
		board->Stop();  // back to the elements' own values: facing, shown
		for (UIElement^ target : done)
		{
			target->Projection = nullptr;
		}
	});
	board->Begin();
}

void Motion::AddFade(Storyboard^ board, DependencyObject^ target, double from, double to, double delay, double duration)
{
	auto a = ref new DoubleAnimationUsingKeyFrames();
	a->KeyFrames->Append(Hold(0, from));
	a->KeyFrames->Append(Hold(delay, from));
	auto line = ref new LinearDoubleKeyFrame();
	line->KeyTime = KeyTimeHelper::FromTimeSpan(At(delay + duration));
	line->Value = to;
	a->KeyFrames->Append(line);
	Add(board, target, L"Opacity", a);
}

void Motion::AddSlide(Storyboard^ board, DependencyObject^ target, String^ property, double fromX, double toX,
	double delay, double duration)
{
	auto a = ref new DoubleAnimationUsingKeyFrames();
	a->KeyFrames->Append(Hold(0, fromX));
	a->KeyFrames->Append(Hold(delay, fromX));
	a->KeyFrames->Append(Ease(delay + duration, toX, 6));
	Add(board, target, property, a);
}

void Motion::AddSlideAway(Storyboard^ board, DependencyObject^ target, String^ property, double fromX, double toX,
	double delay, double duration)
{
	auto a = ref new DoubleAnimationUsingKeyFrames();
	a->KeyFrames->Append(Hold(0, fromX));
	a->KeyFrames->Append(Hold(delay, fromX));
	a->KeyFrames->Append(Ease(delay + duration, toX, 6, EasingMode::EaseIn));
	Add(board, target, property, a);
}

void Motion::Roll(FrameworkElement^ element, bool open, std::function<void()> done)
{
	auto scale = ref new Windows::UI::Xaml::Media::ScaleTransform();
	auto clip = ref new Windows::UI::Xaml::Media::RectangleGeometry();
	clip->Rect = Rect(0, 0, static_cast<float>(element->ActualWidth), static_cast<float>(element->ActualHeight));
	clip->Transform = scale;
	element->Clip = clip;
	// The end value set before Begin, only Stop at the end: a value written
	// when a board ends does not show on the phone (probes D3, D4).
	scale->ScaleY = open ? 1 : 0;
	auto board = ref new Storyboard();
	if (open)
	{
		AddSlide(board, scale, L"ScaleY", 0, 1, 0, 0.35);
	}
	else
	{
		AddSlideAway(board, scale, L"ScaleY", 1, 0, 0, 0.25);
	}
	board->Completed += ref new EventHandler<Object^>([element, done](Object^ sender, Object^)
	{
		safe_cast<Storyboard^>(sender)->Stop();
		done();
		element->Clip = nullptr;
	});
	board->Begin();
}

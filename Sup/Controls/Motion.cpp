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
	DiscreteDoubleKeyFrame^ Hold(double at, double value)
	{
		auto frame = ref new DiscreteDoubleKeyFrame();
		frame->KeyTime = KeyTimeHelper::FromTimeSpan(Motion::Seconds(at));
		frame->Value = value;
		return frame;
	}

	EasingDoubleKeyFrame^ Ease(double at, double value, double exponent, EasingMode mode = EasingMode::EaseOut)
	{
		auto ease = ref new ExponentialEase();
		ease->EasingMode = mode;
		ease->Exponent = exponent;
		auto frame = ref new EasingDoubleKeyFrame();
		frame->KeyTime = KeyTimeHelper::FromTimeSpan(Motion::Seconds(at));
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

void Motion::AddFlyIn(Storyboard^ board, DependencyObject^ target, String^ property, double delay)
{
	const double kOffset = 900;  // past the screen's width, in landscape too
	auto a = ref new DoubleAnimationUsingKeyFrames();
	a->KeyFrames->Append(Hold(0, kOffset));
	a->KeyFrames->Append(Hold(delay, kOffset));
	a->KeyFrames->Append(Ease(delay + 0.8, 0, 7));
	Add(board, target, property, a);
}

void Motion::AddFade(Storyboard^ board, DependencyObject^ target, double from, double to, double delay, double duration)
{
	auto a = ref new DoubleAnimationUsingKeyFrames();
	a->KeyFrames->Append(Hold(0, from));
	a->KeyFrames->Append(Hold(delay, from));
	auto line = ref new LinearDoubleKeyFrame();
	line->KeyTime = KeyTimeHelper::FromTimeSpan(Seconds(delay + duration));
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

//
// DesignProbePage.xaml.cpp
//

#include "pch.h"
#include "Pages\DesignProbePage.xaml.h"
#include "Pages\DesignProbeSheetPage.xaml.h"
#include "App.xaml.h"
#include "Controls\BarRoom.h"
#include "Controls\Motion.h"
#include "Controls\Overlay.h"

using namespace Sup::Pages;
using namespace Sup::Controls;

using namespace Platform;
using namespace Platform::Collections;
using namespace Windows::Foundation;
using namespace Windows::Graphics::Display;
using namespace Windows::Phone::UI::Input;
using namespace Windows::UI;
using namespace Windows::UI::Xaml;
using namespace Windows::UI::ViewManagement;
using namespace Windows::UI::Xaml::Controls;
using namespace Windows::UI::Xaml::Input;
using namespace Windows::UI::Xaml::Media;
using namespace Windows::UI::Xaml::Media::Animation;

namespace
{
	enum Tab { kD1, kD2, kD3, kD4, kD5, kD6 };

	const wchar_t *const kD1Modes[] = { L"off", L"ViewChanged", L"ViewChanging" };
	const double kD2Ks[] = { 1.0, 1.4, 1.8 };
	const double kD1Photo = 240;  // the photo's height, DIP
	const double kD3Slop = 5;     // DIP before a bubble moves (spec §6.3)
	const double kD3Reply = 60;   // DIP: a reply when let go past it
	const double kD3Most = 90;
	const double kD4Quote = 48;   // the quote line's height
	const double kD4Move = 0.25;  // s
	const double kD5In = 0.35;    // s, the slide's in (spec §5)
	const double kD5Out = 0.25;

	const wchar_t kSentence[] = L"Lorem ipsum dolor sit amet, consectetur adipiscing elit. ";

	String^ Message(int number)
	{
		std::wstring text = L"#" + std::to_wstring(number) + L" ";
		for (int i = 0, n = number % 4 + 1; i < n; ++i)
		{
			text += kSentence;
		}
		return ref new String(text.c_str());
	}

	Vector<String^>^ Messages()
	{
		auto items = ref new Vector<String^>();
		for (int i = 200; i > 0; --i)  // newest first: the list is upside down
		{
			items->Append(Message(i));
		}
		return items;
	}

	AppBarButton^ MakeButton(String^ label, Symbol symbol, std::function<void()> click)
	{
		auto button = ref new AppBarButton();
		button->Label = label;
		auto icon = ref new SymbolIcon();
		icon->Symbol = symbol;
		button->Icon = icon;
		button->Click += ref new RoutedEventHandler([click](Object^, RoutedEventArgs^)
		{
			click();
		});
		return button;
	}

	// To the debugger's Output window: what a property reads around a board's
	// end (the phone showed other than the code said, 2026-11-13).
	void Log(const wchar_t *what, double a, double b)
	{
		OutputDebugStringW((std::wstring(L"probe: ") + what + L" " + std::to_wstring(a) + L" " + std::to_wstring(b) + L'\n').c_str());
	}

	Brush^ D6Background(int which)
	{
		switch (which % 3)
		{
		case 0:
			return safe_cast<Brush^>(Application::Current->Resources->Lookup(L"PhoneBackgroundBrush"));
		case 1:
			return ref new SolidColorBrush(ColorHelper::FromArgb(0xFF, 0x80, 0x80, 0x80));
		default:
		{
			// A stand-in for a photo: Sup's accent into a warm yellow.
			auto picture = ref new LinearGradientBrush();
			picture->StartPoint = Point(0, 0);
			picture->EndPoint = Point(1, 1);
			auto from = ref new GradientStop();
			from->Color = ColorHelper::FromArgb(0xFF, 0x08, 0x64, 0x58);
			from->Offset = 0;
			auto to = ref new GradientStop();
			to->Color = ColorHelper::FromArgb(0xFF, 0xE0, 0xA0, 0x30);
			to->Offset = 1;
			picture->GradientStops->Append(from);
			picture->GradientStops->Append(to);
			return picture;
		}
		}
	}
}

DesignProbePage::DesignProbePage()
	: _d1Mode(1), _d1Events(0), _d2K(1), _d3Started(0), _d3Replies(0), _d3Completed(0), _d3Lost(0), _d3Counted(false),
	_d3Scrolled(0), _d3Swiping(false),
	_d4Shown(0), _d4Cancelled(0), _d4Slow(false), _d5Tap(0), _d5Waiting(false), _d6Back(0), _frames(0), _attached(false)
{
	InitializeComponent();
	NavigationCacheMode = Navigation::NavigationCacheMode::Disabled;
	FillD1();
	ShowD2();
	D3List->ItemsSource = Messages();
	D4List->ItemsSource = Messages();
	auto flip = ref new TypedEventHandler<ListViewBase^, ContainerContentChangingEventArgs^>(this, &DesignProbePage::OnFlip);
	D3List->ContainerContentChanging += flip;
	D4List->ContainerContentChanging += flip;
	FillD5();

	WeakReference weak(this);
	Loaded += ref new RoutedEventHandler([weak](Object^, RoutedEventArgs^)
	{
		if (DesignProbePage^ self = weak.Resolve<DesignProbePage>())
		{
			self->Attach();
		}
	});
	Unloaded += ref new RoutedEventHandler([weak](Object^, RoutedEventArgs^)
	{
		if (DesignProbePage^ self = weak.Resolve<DesignProbePage>())
		{
			self->Detach();
		}
	});
	Tabs->SelectionChanged += ref new SelectionChangedEventHandler([weak](Object^, SelectionChangedEventArgs^)
	{
		if (DesignProbePage^ self = weak.Resolve<DesignProbePage>())
		{
			self->ShowAppBar();
		}
	});
}

void DesignProbePage::Attach()
{
	if (_attached)
	{
		return;
	}
	_attached = true;
	WeakReference weak(this);
	_backToken = HardwareButtons::BackPressed += ref new EventHandler<BackPressedEventArgs^>([weak](Object^, BackPressedEventArgs^ args)
	{
		if (Sup::Controls::Overlay::Any())
		{
			return;  // a layer is up (Controls/Overlay): its Back
		}
		DesignProbePage^ self = weak.Resolve<DesignProbePage>();
		if (self != nullptr && self->Frame != nullptr && self->Frame->CanGoBack)
		{
			args->Handled = true;
			self->Frame->GoBack();
		}
	});
	_renderToken = CompositionTarget::Rendering += ref new EventHandler<Object^>([weak](Object^, Object^)
	{
		if (DesignProbePage^ self = weak.Resolve<DesignProbePage>())
		{
			++self->_frames;
			if (self->_d5Waiting)
			{
				self->_d5Waiting = false;
				self->D5Info->Text = L"tap to first frame: " + static_cast<int>(GetTickCount64() - self->_d5Tap).ToString() + L" ms";
			}
		}
	});
	_fpsTimer = ref new DispatcherTimer();
	_fpsTimer->Interval = Motion::Seconds(1);
	_fpsTimer->Tick += ref new EventHandler<Object^>([weak](Object^, Object^)
	{
		if (DesignProbePage^ self = weak.Resolve<DesignProbePage>())
		{
			self->FpsText->Text = L"frames/s: " + self->_frames.ToString();
			self->_frames = 0;
			self->ShowD1Info();
			self->_d1Events = 0;
		}
	});
	_fpsTimer->Start();
	_d1ChangedToken = D1Scroller->ViewChanged += ref new EventHandler<ScrollViewerViewChangedEventArgs^>(
		[weak](Object^, ScrollViewerViewChangedEventArgs^)
	{
		DesignProbePage^ self = weak.Resolve<DesignProbePage>();
		if (self != nullptr && self->_d1Mode == 1)
		{
			++self->_d1Events;
			self->MoveD1Photo(self->D1Scroller->VerticalOffset);
		}
	});
	_d1ChangingToken = D1Scroller->ViewChanging += ref new EventHandler<ScrollViewerViewChangingEventArgs^>(
		[weak](Object^, ScrollViewerViewChangingEventArgs^ e)
	{
		DesignProbePage^ self = weak.Resolve<DesignProbePage>();
		if (self != nullptr && self->_d1Mode == 2)
		{
			++self->_d1Events;
			self->MoveD1Photo(e->NextView->VerticalOffset);
		}
	});
	// The list's ScrollViewer exists once its template is applied.
	_d3Scroller = dynamic_cast<ScrollViewer^>(Motion::TemplatePart(D3List, L"ScrollViewer"));
	if (_d3Scroller != nullptr)
	{
		_d3ViewToken = _d3Scroller->ViewChanged += ref new EventHandler<ScrollViewerViewChangedEventArgs^>(
			[weak](Object^, ScrollViewerViewChangedEventArgs^)
		{
			DesignProbePage^ self = weak.Resolve<DesignProbePage>();
			if (self != nullptr && self->_d3Swiping)
			{
				++self->_d3Scrolled;
				self->ShowD3Info();
			}
		});
	}
	_d3UpToken = Window::Current->CoreWindow->PointerReleased +=
		ref new TypedEventHandler<Windows::UI::Core::CoreWindow^, Windows::UI::Core::PointerEventArgs^>(
		[weak](Windows::UI::Core::CoreWindow^, Windows::UI::Core::PointerEventArgs^)
	{
		if (DesignProbePage^ self = weak.Resolve<DesignProbePage>())
		{
			self->OnD3Up();
		}
	});
	InputPane^ pane = InputPane::GetForCurrentView();
	_d4ShowingToken = pane->Showing += ref new TypedEventHandler<InputPane^, InputPaneVisibilityEventArgs^>(
		[weak](InputPane^, InputPaneVisibilityEventArgs^ args)
	{
		if (DesignProbePage^ self = weak.Resolve<DesignProbePage>())
		{
			args->EnsuredFocusedElementInView = true;  // the page makes its own room
			self->OnD4Keyboard(true, args->OccludedRect);
		}
	});
	_d4HidingToken = pane->Hiding += ref new TypedEventHandler<InputPane^, InputPaneVisibilityEventArgs^>(
		[weak](InputPane^, InputPaneVisibilityEventArgs^ args)
	{
		if (DesignProbePage^ self = weak.Resolve<DesignProbePage>())
		{
			args->EnsuredFocusedElementInView = true;
			self->OnD4Keyboard(false, Rect());
		}
	});
	ShowD3Info();
	ShowD6();
	ShowAppBar();
}

void DesignProbePage::Detach()
{
	if (!_attached)
	{
		return;
	}
	_attached = false;
	HardwareButtons::BackPressed -= _backToken;
	CompositionTarget::Rendering -= _renderToken;
	_fpsTimer->Stop();
	_fpsTimer = nullptr;
	D1Scroller->ViewChanged -= _d1ChangedToken;
	D1Scroller->ViewChanging -= _d1ChangingToken;
	if (_d1Load != nullptr)
	{
		_d1Load->Stop();
		_d1Load = nullptr;
	}
	if (_d3Scroller != nullptr)
	{
		_d3Scroller->ViewChanged -= _d3ViewToken;
		_d3Scroller = nullptr;
	}
	Window::Current->CoreWindow->PointerReleased -= _d3UpToken;
	_d3Active = nullptr;
	InputPane^ pane = InputPane::GetForCurrentView();
	pane->Showing -= _d4ShowingToken;
	pane->Hiding -= _d4HidingToken;
	if (_d4Board != nullptr)
	{
		_d4Board->Stop();
		_d4Board = nullptr;
	}
	if (_d5Board != nullptr)
	{
		_d5Board->Stop();
		_d5Board = nullptr;
	}
	D5Layer->Visibility = Windows::UI::Xaml::Visibility::Collapsed;
}

void DesignProbePage::ShowAppBar()
{
	// One bar for good, its commands changed: a Page.BottomAppBar replaced
	// while the page comes on screen hides the app bar (MainPage.xaml.h).
	auto bar = dynamic_cast<CommandBar^>(BottomAppBar);
	if (bar == nullptr)
	{
		bar = ref new CommandBar();
		BottomAppBar = bar;
	}
	bar->PrimaryCommands->Clear();
	bar->ClosedDisplayMode = AppBarClosedDisplayMode::Compact;
	WeakReference weak(this);
	switch (Tabs->SelectedIndex)
	{
	case kD1:
		bar->PrimaryCommands->Append(MakeButton(L"mode", Symbol::Switch, [weak]()
		{
			if (DesignProbePage^ self = weak.Resolve<DesignProbePage>())
			{
				self->_d1Mode = (self->_d1Mode + 1) % 3;
				self->MoveD1Photo(self->D1Scroller->VerticalOffset);
				self->ShowD1Info();
			}
		}));
		bar->PrimaryCommands->Append(MakeButton(L"load", Symbol::Clock, [weak]()
		{
			DesignProbePage^ self = weak.Resolve<DesignProbePage>();
			if (self == nullptr)
			{
				return;
			}
			if (self->_d1Load != nullptr)
			{
				self->_d1Load->Stop();
				self->_d1Load = nullptr;
			}
			else
			{
				// The worst case for a UI-thread parallax: the thread busy half of
				// every frame, as a page loading pictures while it scrolls.
				self->_d1Load = ref new DispatcherTimer();
				self->_d1Load->Interval = Motion::Seconds(0.016);
				self->_d1Load->Tick += ref new EventHandler<Object^>([](Object^, Object^)
				{
					const ULONGLONG until = GetTickCount64() + 8;
					while (GetTickCount64() < until)
					{
					}
				});
				self->_d1Load->Start();
			}
			self->ShowD1Info();
		}));
		break;
	case kD4:
		bar->PrimaryCommands->Append(MakeButton(L"slow", Symbol::Clock, [weak]()
		{
			if (DesignProbePage^ self = weak.Resolve<DesignProbePage>())
			{
				self->_d4Slow = !self->_d4Slow;
				self->ShowD4Info(L"");
			}
		}));
		break;
	case kD6:
		bar->PrimaryCommands->Append(MakeButton(L"background", Symbol::Pictures, [weak]()
		{
			if (DesignProbePage^ self = weak.Resolve<DesignProbePage>())
			{
				++self->_d6Back;
				self->ShowD6();
			}
		}));
		break;
	default:
		break;
	}
}

void DesignProbePage::FillD1()
{
	auto mid = safe_cast<Brush^>(Application::Current->Resources->Lookup(L"PhoneMidBrush"));
	for (int i = 0; i < 60; ++i)
	{
		auto row = ref new StackPanel();
		row->Margin = Thickness(19.2, 9.6, 19.2, 0);
		auto caption = ref new TextBlock();
		caption->Text = L"caption " + i.ToString();
		caption->FontSize = 14.933;
		caption->Foreground = mid;
		auto value = ref new TextBlock();
		value->Text = L"+7 900 000-00-" + (i < 10 ? L"0" : L"") + i.ToString();
		value->FontSize = 18.14;
		row->Children->Append(caption);
		row->Children->Append(value);
		D1Rows->Children->Append(row);
	}
}

void DesignProbePage::MoveD1Photo(double offset)
{
	auto move = safe_cast<TranslateTransform^>(D1Photo->RenderTransform);
	if (_d1Mode == 0)
	{
		move->Y = 0;
		D1Photo->Opacity = 1;
		return;
	}
	// Past the photo's height it is gone under the rows: nothing to move.
	const double at = offset < 0 ? 0 : (offset > kD1Photo ? kD1Photo : offset);
	move->Y = at * 0.5;
	D1Photo->Opacity = 1 - 0.4 * at / kD1Photo;
}

void DesignProbePage::ShowD1Info()
{
	String^ load = _d1Load != nullptr ? L"\nunder load" : L"\nno load";
	D1Info->Text = ref new String(kD1Modes[_d1Mode]) + load + L"\nevents/s: " + _d1Events.ToString();
}

void DesignProbePage::OnD2K(Object^ sender, RoutedEventArgs^ e)
{
	(void) sender;
	(void) e;
	_d2K = (_d2K + 1) % 3;
	ShowD2();
}

void DesignProbePage::ShowD2()
{
	D2KButton->Content = L"k = " + kD2Ks[_d2K].ToString();
}

void DesignProbePage::OnD2Open(Object^ sender, RoutedEventArgs^ e)
{
	(void) sender;
	(void) e;
	Windows::UI::Xaml::Controls::Frame^ frame = Frame;
	String^ k = kD2Ks[_d2K].ToString();  // Pages/DesignProbeSheetPage.xaml.h
	Sup::App::Seamless([frame, k]() { frame->Navigate(DesignProbeSheetPage::typeid, k); });
}

void DesignProbePage::OnFlip(ListViewBase^ sender, ContainerContentChangingEventArgs^ args)
{
	(void) sender;
	// Each container upright again in the upside-down list; its own transform:
	// one object in a style setter would be shared by every container.
	Primitives::SelectorItem^ container = args->ItemContainer;
	if (dynamic_cast<ScaleTransform^>(container->RenderTransform) == nullptr)
	{
		auto flip = ref new ScaleTransform();
		flip->ScaleY = -1;
		container->RenderTransform = flip;
	}
	if (args->InRecycleQueue)
	{
		return;
	}
	// D3: a container comes back with its bubble where the last swipe left
	// it if that swipe never ended for us - upright and in place again.
	if (sender == D3List)
	{
		if (auto row = dynamic_cast<Panel^>(container->ContentTemplateRoot))
		{
			auto bubble = safe_cast<Border^>(row->Children->GetAt(1));
			if (auto board = dynamic_cast<Storyboard^>(bubble->Tag))
			{
				board->Stop();
				bubble->Tag = nullptr;
			}
			safe_cast<TranslateTransform^>(bubble->RenderTransform)->X = 0;
			row->Children->GetAt(0)->Opacity = 0;
		}
	}
	// Even numbers on the left, odd on the right, as two people talking.
	String^ text = dynamic_cast<String^>(args->Item);
	const int number = text != nullptr && text->Length() > 1 ? _wtoi(text->Data() + 1) : 0;
	container->HorizontalContentAlignment = number % 2 == 0
		? Windows::UI::Xaml::HorizontalAlignment::Left : Windows::UI::Xaml::HorizontalAlignment::Right;
}

void DesignProbePage::OnD3Started(Object^ sender, ManipulationStartedRoutedEventArgs^ e)
{
	(void) e;
	_d3Swiping = true;
	_d3Active = safe_cast<Border^>(sender);
	_d3Counted = false;
	++_d3Started;
	Log(L"D3 start: x, tag", safe_cast<TranslateTransform^>(_d3Active->RenderTransform)->X, _d3Active->Tag != nullptr);
	TraceD3(L'S');
}

void DesignProbePage::TraceD3(wchar_t what)
{
	// The last events, oldest first; a run of deltas is one 'd'.
	if (what == L'd' && !_d3Trace.empty() && _d3Trace.back() == L'd')
	{
		return;
	}
	_d3Trace += what;
	if (_d3Trace.size() > 28)
	{
		_d3Trace.erase(0, _d3Trace.size() - 28);
	}
	ShowD3Info();
}

void DesignProbePage::OnD3Delta(Object^ sender, ManipulationDeltaRoutedEventArgs^ e)
{
	auto bubble = safe_cast<Border^>(sender);
	TraceD3(L'd');
	if (auto board = dynamic_cast<Storyboard^>(bubble->Tag))
	{
		board->Stop();  // caught on its way back: the finger has it again
		bubble->Tag = nullptr;
	}
	const double moved = e->Cumulative.Translation.X;
	const double x = moved < kD3Slop ? 0 : (moved > kD3Most ? kD3Most : moved);
	safe_cast<TranslateTransform^>(bubble->RenderTransform)->X = x;
	auto row = safe_cast<Panel^>(VisualTreeHelper::GetParent(bubble));
	row->Children->GetAt(0)->Opacity = x >= kD3Reply ? 1 : x / kD3Reply;
}

void DesignProbePage::OnD3Completed(Object^ sender, ManipulationCompletedRoutedEventArgs^ e)
{
	(void) e;
	++_d3Completed;
	TraceD3(L'C');
	ReturnD3(safe_cast<Border^>(sender));
}

void DesignProbePage::OnD3Lost(Object^ sender, PointerRoutedEventArgs^ e)
{
	(void) e;
	// The list's scroll took the finger (ManipulationMode System): this
	// manipulation may never complete for us.
	++_d3Lost;
	TraceD3(L'L');
	ReturnD3(safe_cast<Border^>(sender));
}

void DesignProbePage::OnD3Up()
{
	// The finger off the glass, as the window saw it - whatever the bubble
	// was told: the first fix's events alone still left a fast flick's bubble
	// where it was (the phone, 2026-11-13).
	TraceD3(L'U');
	if (_d3Active != nullptr)
	{
		ReturnD3(_d3Active);
	}
}

void DesignProbePage::ReturnD3(Border^ bubble)
{
	_d3Swiping = false;
	if (bubble == _d3Active)
	{
		_d3Active = nullptr;
	}
	auto move = safe_cast<TranslateTransform^>(bubble->RenderTransform);
	UIElement^ sign = safe_cast<Panel^>(VisualTreeHelper::GetParent(bubble))->Children->GetAt(0);
	const double x = move->X;
	if (x >= kD3Reply && !_d3Counted)
	{
		_d3Counted = true;  // once per swipe, whichever event ends it
		++_d3Replies;
	}
	if (x == 0 || bubble->Tag != nullptr)
	{
		ShowD3Info();
		return;  // in place, or already on its way
	}
	TraceD3(L'R');
	// The end values now, as local ones, under the board: on the phone a value
	// written at the board's end - before its Stop or after - did not show
	// (2026-11-13), so the end writes nothing.
	const double shown = sign->Opacity;
	move->X = 0;
	sign->Opacity = 0;
	Log(L"D3 return: from, local now", x, move->X);
	auto board = ref new Storyboard();
	bubble->Tag = board;
	Motion::AddSlide(board, bubble, L"(UIElement.RenderTransform).(TranslateTransform.X)", x, 0, 0, 0.3);
	Motion::AddFade(board, sign, shown, 0, 0, 0.3);
	WeakReference weak(this);
	board->Completed += ref new EventHandler<Object^>([weak, board, bubble, move, sign](Object^, Object^)
	{
		if (bubble->Tag != board)
		{
			return;  // stopped: a finger or a recycled container has it now
		}
		bubble->Tag = nullptr;
		const double held = move->X;
		board->Stop();
		Log(L"D3 end: held, stopped", held, move->X);
		if (DesignProbePage^ self = weak.Resolve<DesignProbePage>())
		{
			self->TraceD3(L'E');
		}
	});
	board->Begin();
}

void DesignProbePage::ShowD3Info()
{
	D3Info->Text = L"swipes: " + _d3Started.ToString() + L"\nreplies: " + _d3Replies.ToString() +
		L"\ncompleted: " + _d3Completed.ToString() + L", lost: " + _d3Lost.ToString() +
		L"\nscrolled while swiping: " + _d3Scrolled.ToString() +
		L"\n" + ref new String(_d3Trace.c_str()) +
		L"\nS start d moves C done L lost\nU finger up R back E in place";
}

void DesignProbePage::OnD4Quote(Object^ sender, RoutedEventArgs^ e)
{
	(void) sender;
	(void) e;
	if (_d4Board != nullptr || D4QuoteRow->Visibility == Windows::UI::Xaml::Visibility::Visible)
	{
		return;
	}
	// The height at once (one layout pass, on the UI thread), the eye's move
	// after it on transforms: the list jumped up by the line and is put back
	// down, the quote's body sits under the input line, outside the row's clip.
	D4QuoteClip->Rect = Rect(0, 0, static_cast<float>(D4Root->ActualWidth), static_cast<float>(kD4Quote));
	D4QuoteRow->Visibility = Windows::UI::Xaml::Visibility::Visible;
	// Their local values stay 0, the end's: the board holds them at the line's
	// height from its first frame (see ReturnD3).
	auto body = safe_cast<TranslateTransform^>(D4QuoteBody->RenderTransform);
	auto list = safe_cast<CompositeTransform^>(D4List->RenderTransform);
	Log(L"D4 quote: body, list", body->Y, list->TranslateY);
	_d4Board = ref new Storyboard();
	const double seconds = kD4Move * (_d4Slow ? 4 : 1);
	++_d4Shown;
	Motion::AddSlide(_d4Board, D4QuoteBody, L"(UIElement.RenderTransform).(TranslateTransform.Y)", kD4Quote, 0, 0, seconds);
	Motion::AddSlide(_d4Board, D4List, L"(UIElement.RenderTransform).(CompositeTransform.TranslateY)", kD4Quote, 0, 0, seconds);
	const ULONGLONG start = GetTickCount64();
	WeakReference weak(this);
	Storyboard^ board = _d4Board;
	_d4Board->Completed += ref new EventHandler<Object^>([weak, board, body, list, start](Object^, Object^)
	{
		const double held = body->Y;
		board->Stop();
		Log(L"D4 quote end: held, stopped", held, body->Y);
		if (DesignProbePage^ self = weak.Resolve<DesignProbePage>())
		{
			self->_d4Board = nullptr;
			self->ShowD4Info(L"quote in: " + static_cast<int>(GetTickCount64() - start).ToString() + L" ms");
		}
	});
	_d4Board->Begin();
}

void DesignProbePage::OnD4Cancel(Object^ sender, RoutedEventArgs^ e)
{
	(void) sender;
	(void) e;
	if (_d4Board != nullptr)
	{
		return;
	}
	// The way back: the body down under the input line, the list down over
	// the row, then the row gone and the list's move undone in one layout.
	// The text typed stays (spec §6.3).
	auto body = safe_cast<TranslateTransform^>(D4QuoteBody->RenderTransform);
	auto list = safe_cast<CompositeTransform^>(D4List->RenderTransform);
	Log(L"D4 cancel: body, list", body->Y, list->TranslateY);
	_d4Board = ref new Storyboard();
	const double seconds = kD4Move * (_d4Slow ? 4 : 1);
	++_d4Cancelled;
	ShowD4Info(L"quote out");
	Motion::AddSlideAway(_d4Board, D4QuoteBody, L"(UIElement.RenderTransform).(TranslateTransform.Y)", 0, kD4Quote, 0, seconds);
	Motion::AddSlideAway(_d4Board, D4List, L"(UIElement.RenderTransform).(CompositeTransform.TranslateY)", 0, kD4Quote, 0, seconds);
	WeakReference weak(this);
	Storyboard^ board = _d4Board;
	_d4Board->Completed += ref new EventHandler<Object^>([weak, board, body, list](Object^, Object^)
	{
		board->Stop();  // back to the local 0, with the row gone
		Log(L"D4 cancel end: body, list", body->Y, list->TranslateY);
		if (DesignProbePage^ self = weak.Resolve<DesignProbePage>())
		{
			self->D4QuoteRow->Visibility = Windows::UI::Xaml::Visibility::Collapsed;
			self->_d4Board = nullptr;
		}
	});
	_d4Board->Begin();
}

void DesignProbePage::ShowD4Info(String^ last)
{
	String^ slow = _d4Slow ? L"\nslow (x4)" : L"";
	D4Info->Text = last + L"\nshown " + _d4Shown.ToString() + L", taken away " + _d4Cancelled.ToString() + slow;
}

void DesignProbePage::OnD4Keyboard(bool shown, Rect occluded)
{
	// As the chat (ChatPage::OnKeyboard): the probe ends at the keyboard's
	// top, which stands above the app bar and the navigation bar.
	const Rect window = Window::Current->Bounds;
	D4Root->Margin = Thickness(0, 0, 0,
		shown ? (std::max)(0.0, window.Y + window.Height - occluded.Y - BarRoom::Of(this)) : 0);
}

void DesignProbePage::FillD5()
{
	for (int i = 0; i < 3; ++i)
	{
		D5Grid->ColumnDefinitions->Append(ref new ColumnDefinition());
	}
	for (int i = 0; i < 4; ++i)
	{
		auto row = ref new RowDefinition();
		row->Height = GridLength(1, GridUnitType::Auto);
		D5Grid->RowDefinitions->Append(row);
	}
	for (int i = 0; i < 12; ++i)
	{
		// Thumbnails decoded small, as the media strip will have them.
		auto source = ref new Windows::UI::Xaml::Media::Imaging::BitmapImage();
		source->DecodePixelWidth = 128;
		source->UriSource = ref new Uri(L"ms-appx:///Assets/SplashScreen.png");
		auto thumb = ref new Image();
		thumb->Source = source;
		thumb->Stretch = Stretch::UniformToFill;
		thumb->Height = 96;
		thumb->Margin = Thickness(0, 0, 4.8, 4.8);
		thumb->Tapped += ref new TappedEventHandler(this, &DesignProbePage::OnD5Tapped);
		Grid::SetColumn(thumb, i % 3);
		Grid::SetRow(thumb, i / 3);
		D5Grid->Children->Append(thumb);
	}
}

void DesignProbePage::OnD5Tapped(Object^ sender, TappedRoutedEventArgs^ e)
{
	(void) e;
	if (_d5Board != nullptr)
	{
		return;
	}
	_d5Thumb = safe_cast<Image^>(sender);
	_d5Tap = GetTickCount64();
	_d5Waiting = true;
	// The big one: its own decode of the file, a square of the page's width
	// in the middle of the page.
	auto source = ref new Windows::UI::Xaml::Media::Imaging::BitmapImage();
	source->UriSource = ref new Uri(L"ms-appx:///Assets/SplashScreen.png");
	D5Big->Source = source;
	const double width = Root->ActualWidth;
	D5Big->Width = width;
	D5Big->Height = width;
	Canvas::SetTop(D5Big, (Root->ActualHeight - width) / 2);
	D5Shade->Width = width;
	D5Shade->Height = Root->ActualHeight;
	D5Layer->Visibility = Windows::UI::Xaml::Visibility::Visible;
	D5Board(true);
}

void DesignProbePage::OnD5Back(Object^ sender, TappedRoutedEventArgs^ e)
{
	(void) sender;
	(void) e;
	if (_d5Board == nullptr && _d5Thumb != nullptr)
	{
		D5Board(false);
	}
}

void DesignProbePage::D5Board(bool grow)
{
	// From the thumbnail's square to the page's: the big one scaled down onto
	// the thumbnail (origin at its top left), then up to 1, or back.
	const Point at = _d5Thumb->TransformToVisual(Root)->TransformPoint(Point(0, 0));
	const double width = Root->ActualWidth;
	const double scale = _d5Thumb->ActualWidth / width;
	const double dx = at.X;
	const double dy = at.Y - Canvas::GetTop(D5Big);
	const double seconds = grow ? kD5In : kD5Out;
	_d5Board = ref new Storyboard();
	typedef void (*Add)(Storyboard^, DependencyObject^, String^, double, double, double, double);
	Add add = grow ? &Motion::AddSlide : &Motion::AddSlideAway;
	add(_d5Board, D5Big, L"(UIElement.RenderTransform).(CompositeTransform.ScaleX)", grow ? scale : 1, grow ? 1 : scale, 0, seconds);
	add(_d5Board, D5Big, L"(UIElement.RenderTransform).(CompositeTransform.ScaleY)", grow ? scale : 1, grow ? 1 : scale, 0, seconds);
	add(_d5Board, D5Big, L"(UIElement.RenderTransform).(CompositeTransform.TranslateX)", grow ? dx : 0, grow ? 0 : dx, 0, seconds);
	add(_d5Board, D5Big, L"(UIElement.RenderTransform).(CompositeTransform.TranslateY)", grow ? dy : 0, grow ? 0 : dy, 0, seconds);
	Motion::AddFade(_d5Board, D5Shade, grow ? 0 : 1, grow ? 1 : 0, 0, seconds);
	WeakReference weak(this);
	Storyboard^ board = _d5Board;
	_d5Board->Completed += ref new EventHandler<Object^>([weak, board, grow](Object^, Object^)
	{
		DesignProbePage^ self = weak.Resolve<DesignProbePage>();
		if (self == nullptr || self->_d5Board != board)
		{
			return;
		}
		board->Stop();  // first: see ReturnD3
		auto move = safe_cast<CompositeTransform^>(self->D5Big->RenderTransform);
		move->ScaleX = 1;
		move->ScaleY = 1;
		move->TranslateX = 0;
		move->TranslateY = 0;
		self->D5Shade->Opacity = grow ? 1 : 0;
		self->_d5Board = nullptr;
		if (!grow)
		{
			self->D5Layer->Visibility = Windows::UI::Xaml::Visibility::Collapsed;
			self->D5Big->Source = nullptr;
			self->_d5Thumb = nullptr;
		}
	});
	_d5Board->Begin();
}

void DesignProbePage::ShowD6()
{
	D6Back->Background = D6Background(_d6Back);
	// MRT's Scale, not ResolutionScale (C4973 on the phone): the shadow's PNG is .scale-240 only.
	String^ scale = Windows::ApplicationModel::Resources::Core::ResourceContext::GetForCurrentView()
		->QualifierValues->Lookup(L"Scale");
	D6Info->Text = L"raw pixels per DIP: " + DisplayInformation::GetForCurrentView()->RawPixelsPerViewPixel.ToString() +
		L"\nMRT scale: " + scale +
		L"\n1: NineGrid 9.167 DIP; 2: 21.25 DIP; last: 51 (as px)";
}

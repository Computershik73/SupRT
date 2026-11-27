//
// MessageListView.xaml.cpp
//

#include "pch.h"
#include "Views\MessageListView.xaml.h"
#include "Controls\Messages\MessageMedia.h"
#include "Controls\Motion.h"
#include "Services\AppHost.h"

#include <algorithm>
#include <cmath>

using namespace Sup::Views;
using namespace Sup::Services;
using namespace Sup::ViewModels;

using namespace Platform;
using namespace Windows::Foundation;
using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Controls;
using namespace Windows::UI::Xaml::Media;

namespace
{
	// At most this far from the bottom (DIP) counts as "at the bottom".
	const double kAtBottom = 1.0;
}

MessageListView::MessageListView()
	: _subscription(0), _heldAt(0), _selecting(false), _far(false), _newBelow(0), _headGrew(false), _dayTop(0), _dayTs(0), _nearbyAt(0)
{
	InitializeComponent();
	// The one message list of the app (ChatPage is kept): set for good, before any row is made.
	{
		WeakReference list(this);
		Sup::Controls::MessageBubble::Made = [list](Sup::Controls::MessageBubble^ bubble)
		{
			MessageListView^ self = list.Resolve<MessageListView>();
			DependencyObject^ node = bubble;
			while (node != nullptr && dynamic_cast<ListViewItem^>(node) == nullptr)
			{
				node = VisualTreeHelper::GetParent(node);
			}
			auto container = dynamic_cast<ListViewItem^>(node);
			if (self != nullptr && container != nullptr)
			{
				self->OnRow(container, dynamic_cast<MessageItem^>(bubble->Item), bubble);
			}
		};
	}
	List->ItemsSource = AppHost::Current().Messages().Items();
	List->ContainerContentChanging +=
		ref new TypedEventHandler<ListViewBase^, ContainerContentChangingEventArgs^>(this, &MessageListView::OnChanging);
	WeakReference weak(this);
	List->SelectionChanged += ref new SelectionChangedEventHandler([weak](Object^, SelectionChangedEventArgs^)
	{
		MessageListView^ self = weak.Resolve<MessageListView>();
		if (self != nullptr && self->SelectionChanged)
		{
			self->SelectionChanged();
		}
	});
	Loaded += ref new RoutedEventHandler([weak](Object^, RoutedEventArgs^)
	{
		if (MessageListView^ self = weak.Resolve<MessageListView>())
		{
			self->Attach();
		}
	});
	Unloaded += ref new RoutedEventHandler([weak](Object^, RoutedEventArgs^)
	{
		if (MessageListView^ self = weak.Resolve<MessageListView>())
		{
			self->Detach();
		}
	});
}

void MessageListView::Attach()
{
	if (_subscription != 0)
	{
		return;
	}
	WeakReference weak(this);
	_subscription = AppHost::Current().Messages().Subscribe([weak]()
	{
		if (MessageListView^ self = weak.Resolve<MessageListView>())
		{
			self->ShowLoading();
			// Rows came or went without a scroll: the day, once they are laid out.
			self->Dispatcher->RunAsync(Windows::UI::Core::CoreDispatcherPriority::Low,
				ref new Windows::UI::Core::DispatchedHandler([weak]()
			{
				if (MessageListView^ again = weak.Resolve<MessageListView>())
				{
					again->ShowDay();
					again->TellNearby(true);
					// The first, short page is drawn: the next behind it - what is
					// stored only; the phone is asked when the user scrolls there.
					if (!AppHost::Current().Messages().AtStart())
					{
						again->LoadOlderIfNear();
					}
				}
			}));
		}
	});
	_scroller = dynamic_cast<ScrollViewer^>(Sup::Controls::Motion::TemplatePart(List, L"ScrollViewer"));
	if (_scroller != nullptr)
	{
		_viewToken = _scroller->ViewChanged += ref new EventHandler<ScrollViewerViewChangedEventArgs^>(
			[weak](Object^, ScrollViewerViewChangedEventArgs^)
		{
			if (MessageListView^ self = weak.Resolve<MessageListView>())
			{
				self->OnViewChanged();
			}
		});
	}
	_panel = dynamic_cast<FrameworkElement^>(List->ItemsPanelRoot);
	if (_panel != nullptr)
	{
		_panelToken = _panel->SizeChanged += ref new SizeChangedEventHandler([weak](Object^, SizeChangedEventArgs^ e)
		{
			if (MessageListView^ self = weak.Resolve<MessageListView>())
			{
				self->OnPanelSized(e->PreviousSize.Height, e->NewSize.Height);
			}
		});
	}
	_hold = ref new Sup::Controls::HoldGesture(List, [weak](UIElement^ source, Point)
	{
		if (MessageListView^ self = weak.Resolve<MessageListView>())
		{
			self->OnHeld(source);
		}
	});
	// The platform's Holding too: if a phone does deliver it, whichever of the
	// two comes first opens the menu (OnHeld drops the second).
	_holding = ref new Windows::UI::Xaml::Input::HoldingEventHandler([weak](Object^, Windows::UI::Xaml::Input::HoldingRoutedEventArgs^ e)
	{
		MessageListView^ self = weak.Resolve<MessageListView>();
		if (self != nullptr && e->HoldingState == Windows::UI::Input::HoldingState::Started)
		{
			self->OnHeld(dynamic_cast<UIElement^>(e->OriginalSource));
		}
	});
	List->AddHandler(UIElement::HoldingEvent, _holding, true);
	// A quote's tap: to the quoted message, read into the window if need be
	// (spec M §6.3), lit a moment.
	Sup::Controls::MessageBubble::DayTapped = [weak](int64_t ts)
	{
		MessageListView^ self = weak.Resolve<MessageListView>();
		if (self != nullptr && self->DayTapped && !self->_selecting)
		{
			self->DayTapped(ts);
		}
	};
	Sup::Controls::MessageBubble::QuoteTapped = [weak](int64_t id)
	{
		AppHost::Current().Messages().RevealOlder(id, [weak](MessageItem^ item)
		{
			MessageListView^ self = weak.Resolve<MessageListView>();
			if (self != nullptr && item != nullptr)
			{
				self->Reveal(item);
			}
		});
	};
	AppHost::Current().Messages().Arrived = [weak](MessageItem^ item)
	{
		if (MessageListView^ self = weak.Resolve<MessageListView>())
		{
			self->OnArrived(item);
		}
	};
	// A bubble swiped right: the page's reply.
	Sup::Controls::MessageBubble::Swiped = [weak](MessageItem^ item)
	{
		MessageListView^ self = weak.Resolve<MessageListView>();
		if (self != nullptr && self->Swiped)
		{
			self->Swiped(item);
		}
	};
	OnViewChanged();  // the mode for where the list stands now (probe S1: not only after a scroll)
	ShowLoading();
}

void MessageListView::Detach()
{
	if (_subscription == 0)
	{
		return;
	}
	AppHost::Current().Messages().Unsubscribe(_subscription);
	_subscription = 0;
	if (_scroller != nullptr)
	{
		_scroller->ViewChanged -= _viewToken;
		_scroller = nullptr;
	}
	if (_panel != nullptr)
	{
		_panel->SizeChanged -= _panelToken;
		_panel = nullptr;
	}
	if (_hold != nullptr)
	{
		_hold->Detach();
		_hold = nullptr;
	}
	List->RemoveHandler(UIElement::HoldingEvent, _holding);
	_holding = nullptr;
	Sup::Controls::MessageBubble::QuoteTapped = nullptr;
	Sup::Controls::MessageBubble::DayTapped = nullptr;
	Sup::Controls::MessageBubble::Swiped = nullptr;
	AppHost::Current().Messages().Arrived = nullptr;
	_entering.clear();
}

void MessageListView::OnArrived(MessageItem^ item)
{
	if (_scroller == nullptr || item->IsDivider())
	{
		return;
	}
	if (_scroller->VerticalOffset <= kAtBottom)
	{
		_entering.push_back(item);  // OnRow moves it in
		return;
	}
	_headGrew = true;  // OnPanelSized keeps what is read in its place
	if (!item->FromMe)
	{
		SetFar(_far, _newBelow + 1);
	}
}

void MessageListView::OnPanelSized(double was, double now)
{
	// The head grew by a message while the list was away from it: on by as much.
	if (_headGrew && now > was && _scroller != nullptr)
	{
		_scroller->ChangeView(nullptr, ref new Platform::Box<double>(_scroller->VerticalOffset + now - was), nullptr, true);
	}
	_headGrew = false;
}

void MessageListView::SetFar(bool away, int newBelow)
{
	if (!away && _scroller != nullptr && _scroller->VerticalOffset <= kAtBottom)
	{
		newBelow = 0;  // at the bottom: all of it is seen
	}
	if (away == _far && newBelow == _newBelow)
	{
		return;
	}
	_far = away;
	_newBelow = newBelow;
	if (DownChanged)
	{
		DownChanged();
	}
}

void MessageListView::SetTyping(String^ text)
{
	TypingLine->Visibility = text != nullptr ? Windows::UI::Xaml::Visibility::Visible : Windows::UI::Xaml::Visibility::Collapsed;
	if (text != nullptr)
	{
		TypingLine->Text = text;
	}
}

void MessageListView::OnChanging(ListViewBase^ sender, ContainerContentChangingEventArgs^ args)
{
	(void) sender;
	OnRow(args->ItemContainer, args->InRecycleQueue ? nullptr : dynamic_cast<MessageItem^>(args->Item),
		dynamic_cast<UIElement^>(args->ItemContainer->ContentTemplateRoot));
}

void MessageListView::OnRow(Primitives::SelectorItem^ container, MessageItem^ item, UIElement^ bubble)
{
	// Each container flipped back upright, with a transform of its own.
	if (dynamic_cast<ScaleTransform^>(container->RenderTransform) == nullptr)
	{
		auto flip = ref new ScaleTransform();
		flip->ScaleY = -1;
		container->RenderTransform = flip;
	}
	if (item == nullptr || bubble == nullptr || _entering.empty())
	{
		return;
	}
	std::vector<MessageItem^>::iterator at = std::find(_entering.begin(), _entering.end(), item);
	if (at == _entering.end())
	{
		return;
	}
	_entering.erase(at);
	// The content is upright on the screen (both flips): +Y is down. Ours comes
	// up from the input line, someone else's rises 64 (the artifact's "rise",
	// 40 px); the board's end is the local 0 (spec M §8.3).
	auto shift = dynamic_cast<TranslateTransform^>(bubble->RenderTransform);
	if (shift == nullptr)
	{
		shift = ref new TranslateTransform();
		bubble->RenderTransform = shift;
	}
	shift->Y = 0;
	auto board = ref new Windows::UI::Xaml::Media::Animation::Storyboard();
	Sup::Controls::Motion::AddSlide(board, bubble, L"(UIElement.RenderTransform).(TranslateTransform.Y)", 64, 0, 0,
		item->FromMe ? 0.25 : 0.35);
	board->Completed += ref new EventHandler<Object^>([](Object^ sender, Object^)
	{
		safe_cast<Windows::UI::Xaml::Media::Animation::Storyboard^>(sender)->Stop();
	});
	board->Begin();
}

void MessageListView::OnViewChanged()
{
	if (_scroller == nullptr)
	{
		return;
	}
	const double offset = _scroller->VerticalOffset;
	Sup::Controls::MessageBubble::Scrolled();
	ShowDay();
	TellNearby(false);
	SetFar(offset > _scroller->ViewportHeight, _newBelow);
	AppHost::Current().Messages().SetAtBottom(offset <= kAtBottom);
	LoadOlderIfNear();
}

void MessageListView::TellNearby(bool force)
{
	if (_scroller == nullptr)
	{
		return;
	}
	const double offset = _scroller->VerticalOffset, screen = _scroller->ViewportHeight;
	if (!force && std::abs(offset - _nearbyAt) < screen / 2)
	{
		return;
	}
	_nearbyAt = offset;
	// Rows stand one on another from the list's head (the screen's bottom):
	// two screens before what is shown, three after it.
	const double from = offset - 2 * screen, to = offset + 3 * screen;
	double at = 0;
	const unsigned size = List->Items->Size;
	for (unsigned i = 0; i < size; ++i)
	{
		auto row = dynamic_cast<ListViewItem^>(List->ContainerFromIndex(i));
		if (row == nullptr)
		{
			continue;
		}
		const double height = row->ActualHeight;
		if (auto bubble = dynamic_cast<Sup::Controls::MessageBubble^>(row->ContentTemplateRoot))
		{
			bubble->SetNearby(at + height >= from && at <= to);
		}
		at += height;
	}
}

void MessageListView::LoadOlderIfNear()
{
	// Two screens from the far end (the top): the next page.
	if (_scroller != nullptr && _scroller->ScrollableHeight > 0
		&& _scroller->VerticalOffset >= _scroller->ScrollableHeight - 2 * _scroller->ViewportHeight)
	{
		AppHost::Current().Messages().LoadOlder();
	}
}

void MessageListView::OnHeld(UIElement^ source)
{
	if (_selecting)
	{
		return;  // a hold while selecting is a tap on a check box's row
	}
	const ULONGLONG now = GetTickCount64();
	if (now - _heldAt < 1500)
	{
		return;  // the other recognizer's hold of the same press
	}
	_heldAt = now;
	DependencyObject^ node = source;
	while (node != nullptr && dynamic_cast<ListViewItem^>(node) == nullptr)
	{
		node = VisualTreeHelper::GetParent(node);
	}
	auto container = dynamic_cast<ListViewItem^>(node);
	if (container == nullptr || !Held)
	{
		return;
	}
	auto item = dynamic_cast<MessageItem^>(List->ItemFromContainer(container));
	// The bubble itself, not its row: the menu stands at it.
	auto row = dynamic_cast<Sup::Controls::MessageBubble^>(container->ContentTemplateRoot);
	FrameworkElement^ bubble = row != nullptr ? row->BubblePart() : nullptr;
	if (item != nullptr && !item->IsDivider() && bubble != nullptr)
	{
		Held(item, bubble);
	}
}

void MessageListView::ShowLoading()
{
	// Indeterminate only while shown: made so once and then shown, the bar stood
	// still as a grey strip over the oldest message (the phone, 2026-11-14).
	const bool loading = AppHost::Current().Messages().IsLoading();
	Loading->IsIndeterminate = loading;
	Loading->Visibility = loading ? Windows::UI::Xaml::Visibility::Visible : Windows::UI::Xaml::Visibility::Collapsed;
}

void MessageListView::ShowDay()
{
	auto items = List->Items;
	const int size = static_cast<int>(items->Size);
	// From the row it stood for last (a plain panel tells no "last in sight").
	int top = (std::min)(_dayTop, size - 1);
	auto row = top >= 0 ? dynamic_cast<FrameworkElement^>(List->ContainerFromIndex(top)) : nullptr;
	if (row == nullptr)
	{
		if (size == 0)
		{
			SetBand(false);
		}
		return;  // not made yet (a scroll under way): the band as it is
	}
	// Its row's top on the screen (both flips: the row's own origin is its
	// screen top). The index lags behind a scroll: on to the row that crosses
	// the list's top, older or newer.
	double rowTop = row->TransformToVisual(this)->TransformPoint(Point(0, 0)).Y;
	while (rowTop >= 0 && top + 1 < size)
	{
		auto older = dynamic_cast<FrameworkElement^>(List->ContainerFromIndex(top + 1));
		if (older == nullptr)
		{
			return;  // not made yet
		}
		++top;
		row = older;
		rowTop -= row->ActualHeight;
	}
	while (rowTop + row->ActualHeight <= 0 && top > 0)
	{
		auto newer = dynamic_cast<FrameworkElement^>(List->ContainerFromIndex(top - 1));
		if (newer == nullptr)
		{
			return;
		}
		rowTop += row->ActualHeight;
		--top;
		row = newer;
	}
	_dayTop = top;
	// At or under the list's top now: the chat's first row, its own title in
	// sight and nothing older - no band.
	String^ day = nullptr;
	if (rowTop < 0)
	{
		// The unread line has no day of its own: the message's over it.
		for (int i = top; i < size && day == nullptr; ++i)
		{
			auto item = dynamic_cast<MessageItem^>(items->GetAt(i));
			day = item != nullptr ? item->Day() : nullptr;
			_dayTs = day != nullptr ? item->Row().ts : 0;
		}
	}
	if (day == nullptr)
	{
		SetBand(false);
		return;
	}
	if (top < 0)
	{
		return;
	}
	if (DayText->Text != day)
	{
		DayText->Text = day;
	}
	// The next day's title, under this row: within the band's height of the
	// top, it pushes the band up.
	const double band = DayBand->ActualHeight;
	double push = 0;
	double at = rowTop + row->ActualHeight;
	for (int i = top - 1; i >= 0 && at < band; --i)
	{
		auto item = dynamic_cast<MessageItem^>(items->GetAt(i));
		auto next = dynamic_cast<FrameworkElement^>(List->ContainerFromIndex(i));
		if (item == nullptr || next == nullptr)
		{
			break;
		}
		if (item->DayTitle != nullptr && item->AlbumRole() != sup::data::AlbumRole::Member)
		{
			push = at - band;
			break;
		}
		at += next->ActualHeight;
	}
	DayShift->Y = push;
	SetBand(true);
}

void MessageListView::SetBand(bool shown)
{
	// Tapped only while it shows: hidden, the top row under it takes the finger.
	DayBand->Opacity = shown ? 1 : 0;
	DayBand->IsHitTestVisible = shown;
	if (!shown)
	{
		_dayTs = 0;
	}
}

void MessageListView::OnDayBandTapped(Object^ sender, Windows::UI::Xaml::Input::TappedRoutedEventArgs^ e)
{
	(void) sender;
	e->Handled = true;
	if (_dayTs != 0 && DayTapped && !_selecting)
	{
		DayTapped(_dayTs);
	}
}

void MessageListView::RevealAtTop(MessageItem^ item)
{
	List->ScrollIntoView(item, ScrollIntoViewAlignment::Default);
	WeakReference weak(this);
	Dispatcher->RunAsync(Windows::UI::Core::CoreDispatcherPriority::Low, ref new Windows::UI::Core::DispatchedHandler([weak, item]()
	{
		MessageListView^ self = weak.Resolve<MessageListView>();
		if (self == nullptr || self->_scroller == nullptr)
		{
			return;
		}
		auto row = dynamic_cast<FrameworkElement^>(self->List->ContainerFromItem(item));
		if (row == nullptr)
		{
			return;
		}
		// The row's screen top (both flips: its own origin is its screen top); a
		// larger offset moves the rows down the screen, so off by just that.
		const double rowTop = row->TransformToVisual(self)->TransformPoint(Point(0, 0)).Y;
		const double offset = (std::max)(0.0, (std::min)(self->_scroller->ScrollableHeight, self->_scroller->VerticalOffset - rowTop));
		self->_scroller->ChangeView(nullptr, offset, nullptr, true);
		// The band once the jump is laid out: from ViewChanged alone it kept the
		// day it showed before (the phone, 2026-11-27).
		self->Dispatcher->RunAsync(Windows::UI::Core::CoreDispatcherPriority::Low, ref new Windows::UI::Core::DispatchedHandler([weak]()
		{
			if (MessageListView^ again = weak.Resolve<MessageListView>())
			{
				again->ShowDay();
			}
		}));
	}));
}

void MessageListView::ScrollToBottom()
{
	SetFar(false, 0);
	// Offset 0 is the bottom, "typing..." included: ScrollIntoView of the newest
	// message stopped at the list's header, off the bottom by the header's height.
	if (_scroller != nullptr)
	{
		// From away, the way back is the list sliding up into place (the header
		// says why not ChangeView's own); the end is the local 0 (spec M §8.3).
		if (_scroller->VerticalOffset > kAtBottom)
		{
			auto board = ref new Windows::UI::Xaml::Media::Animation::Storyboard();
			Sup::Controls::Motion::AddSlide(board, Root, L"(UIElement.RenderTransform).(TranslateTransform.Y)", 160, 0, 0, 0.3);
			Sup::Controls::Motion::AddFade(board, Root, 0, 1, 0, 0.15);
			board->Completed += ref new EventHandler<Object^>([](Object^ sender, Object^)
			{
				safe_cast<Windows::UI::Xaml::Media::Animation::Storyboard^>(sender)->Stop();
			});
			board->Begin();
		}
		_scroller->ChangeView(nullptr, ref new Platform::Box<double>(0.0), nullptr, true);
	}
	else if (List->Items->Size > 0)
	{
		List->ScrollIntoView(List->Items->GetAt(0), ScrollIntoViewAlignment::Leading);
	}
}

void MessageListView::Reveal(MessageItem^ item)
{
	List->ScrollIntoView(item, ScrollIntoViewAlignment::Default);
	// The container exists once the list has laid out after the scroll.
	WeakReference weak(this);
	Dispatcher->RunAsync(Windows::UI::Core::CoreDispatcherPriority::Low, ref new Windows::UI::Core::DispatchedHandler([weak, item]()
	{
		MessageListView^ self = weak.Resolve<MessageListView>();
		FrameworkElement^ bubble = self != nullptr ? self->BubbleOf(item) : nullptr;
		if (bubble == nullptr)
		{
			return;
		}
		auto flash = ref new Windows::UI::Xaml::Media::Animation::DoubleAnimationUsingKeyFrames();
		const double keys[][2] = { { 0, 1 }, { 150, 0.35 }, { 450, 1 }, { 750, 0.35 }, { 1500, 1 } };
		for (size_t i = 0; i < sizeof keys / sizeof keys[0]; ++i)
		{
			auto key = ref new Windows::UI::Xaml::Media::Animation::LinearDoubleKeyFrame();
			Windows::Foundation::TimeSpan at;
			at.Duration = static_cast<int64_t>(keys[i][0]) * 10000;
			key->KeyTime = Windows::UI::Xaml::Media::Animation::KeyTimeHelper::FromTimeSpan(at);
			key->Value = keys[i][1];
			flash->KeyFrames->Append(key);
		}
		auto board = ref new Windows::UI::Xaml::Media::Animation::Storyboard();
		Windows::UI::Xaml::Media::Animation::Storyboard::SetTarget(flash, bubble);
		Windows::UI::Xaml::Media::Animation::Storyboard::SetTargetProperty(flash, L"Opacity");
		board->Children->Append(flash);
		board->Begin();
	}));
}

FrameworkElement^ MessageListView::BubbleOf(MessageItem^ item)
{
	auto container = dynamic_cast<ListViewItem^>(List->ContainerFromItem(item));
	return container != nullptr ? dynamic_cast<FrameworkElement^>(container->ContentTemplateRoot) : nullptr;
}

void MessageListView::SetSelecting(bool on)
{
	if (on == _selecting)
	{
		return;
	}
	_selecting = on;
	Sup::Controls::SetBubblesSelecting(on);
	List->SelectionMode = on ? ListViewSelectionMode::Multiple : ListViewSelectionMode::None;
	// The bubbles on screen take the narrower (or wider) row now; the others as they come.
	for (unsigned i = 0; i < List->Items->Size; ++i)
	{
		auto container = dynamic_cast<ListViewItem^>(List->ContainerFromIndex(i));
		auto bubble = container != nullptr ? dynamic_cast<Sup::Controls::MessageBubble^>(container->ContentTemplateRoot) : nullptr;
		if (bubble != nullptr)
		{
			bubble->Refresh();
		}
	}
}

std::vector<MessageItem^> MessageListView::Selected()
{
	std::vector<MessageItem^> selected;
	if (!_selecting)
	{
		return selected;
	}
	// The list is newest first: walked from its end, oldest first.
	auto items = List->Items;
	auto chosen = List->SelectedItems;
	for (unsigned i = items->Size; i-- > 0;)
	{
		auto item = dynamic_cast<MessageItem^>(items->GetAt(i));
		unsigned at;
		if (item != nullptr && !item->IsDivider() && chosen->IndexOf(item, &at))
		{
			selected.push_back(item);
		}
	}
	return selected;
}

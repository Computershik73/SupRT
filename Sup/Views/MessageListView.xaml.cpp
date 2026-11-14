//
// MessageListView.xaml.cpp
//

#include "pch.h"
#include "Views\MessageListView.xaml.h"
#include "Controls\Messages\MessageMedia.h"
#include "Controls\Motion.h"
#include "Services\AppHost.h"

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
	: _subscription(0), _heldAt(0), _selecting(false)
{
	InitializeComponent();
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
	// A quote's tap: to the quoted message, when the window has it.
	Sup::Controls::MessageBubble::QuoteTapped = [weak](int64_t id)
	{
		MessageListView^ self = weak.Resolve<MessageListView>();
		MessageItem^ item = AppHost::Current().Messages().Find(id);
		if (self != nullptr && item != nullptr)
		{
			self->List->ScrollIntoView(item);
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
	if (_hold != nullptr)
	{
		_hold->Detach();
		_hold = nullptr;
	}
	List->RemoveHandler(UIElement::HoldingEvent, _holding);
	_holding = nullptr;
	Sup::Controls::MessageBubble::QuoteTapped = nullptr;
	Sup::Controls::MessageBubble::Swiped = nullptr;
}

void MessageListView::OnChanging(ListViewBase^ sender, ContainerContentChangingEventArgs^ args)
{
	(void) sender;
	// Each container flipped back upright, with a transform of its own.
	auto container = args->ItemContainer;
	if (dynamic_cast<ScaleTransform^>(container->RenderTransform) == nullptr)
	{
		auto flip = ref new ScaleTransform();
		flip->ScaleY = -1;
		container->RenderTransform = flip;
	}
}

void MessageListView::OnViewChanged()
{
	auto panel = dynamic_cast<ItemsStackPanel^>(List->ItemsPanelRoot);
	if (_scroller == nullptr || panel == nullptr)
	{
		return;
	}
	const double offset = _scroller->VerticalOffset;
	panel->ItemsUpdatingScrollMode = offset <= kAtBottom ? ItemsUpdatingScrollMode::KeepScrollOffset
		: ItemsUpdatingScrollMode::KeepItemsInView;
	// Two screens from the far end (the top): the next page.
	if (_scroller->ScrollableHeight > 0 && offset >= _scroller->ScrollableHeight - 2 * _scroller->ViewportHeight)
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
	Loading->Visibility = AppHost::Current().Messages().IsLoading() ? Windows::UI::Xaml::Visibility::Visible
		: Windows::UI::Xaml::Visibility::Collapsed;
}

void MessageListView::ScrollToBottom()
{
	if (List->Items->Size > 0)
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

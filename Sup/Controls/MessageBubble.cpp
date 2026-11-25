//
// MessageBubble.cpp
//

#include "pch.h"
#include "Controls\MessageBubble.h"
#include "Pages\ChatInfoPage.xaml.h"
#include "Controls\Messages\AlbumMessageView.h"
#include "Controls\Messages\AudioMessageView.h"
#include "Controls\Messages\ContactMessageView.h"
#include "Controls\Messages\DocumentMessageView.h"
#include "Controls\Messages\ImageMessageView.h"
#include "Controls\Messages\LargeEmojiMessageView.h"
#include "Controls\Messages\LocationMessageView.h"
#include "Controls\Messages\MessageMedia.h"
#include "Controls\Messages\QuotedMessageView.h"
#include "Controls\Messages\RevokedMessageView.h"
#include "Controls\Messages\StickerMessageView.h"
#include "Controls\Messages\TextMessageView.h"
#include "Controls\Messages\UnreadDividerView.h"
#include "Controls\Messages\UnsupportedMessageView.h"
#include "Services\AppHost.h"
#include "Data\utf.h"

#include <algorithm>
#include <cmath>

#include "Controls\Motion.h"

using namespace Sup::Controls;
using namespace Sup::ViewModels;
using sup::data::MessageKind;

using namespace Platform;
using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Controls;
using namespace Windows::UI::Xaml::Data;
using namespace Windows::UI::Xaml::Media;
using namespace Windows::UI::Xaml::Shapes;

DependencyProperty^ MessageBubble::s_itemProperty = nullptr;
std::function<void(int64_t)> MessageBubble::QuoteTapped;
std::function<void(int64_t)> MessageBubble::DayTapped;
std::function<void(MessageItem^)> MessageBubble::Swiped;
std::function<void(MessageBubble^)> MessageBubble::Made;

namespace
{
	Brush^ Resource(const wchar_t *key)
	{
		return safe_cast<Brush^>(Application::Current->Resources->Lookup(ref new String(key)));
	}

	Windows::UI::Xaml::Visibility Shown(bool shown)
	{
		return shown ? Windows::UI::Xaml::Visibility::Visible : Windows::UI::Xaml::Visibility::Collapsed;
	}

	// The gap between the text's last word and the footer laid over it: the
	// artifact's 8 px x 1.6.
	const double kFooterGap = 12.8;
	// The swipe (spec M §6.3, probe D3): a reply past 60, no further than 90,
	// back in 300 ms. 12 before it moves, taken off the way - and only when the
	// finger went sideways by then, not along a scroll's arc (kSwipeSlant: its
	// way down or up at most that much of its way right). A scroll's drift threw
	// the bubble under the finger right and back, the wider the bubble the
	// likelier (the phone, 2026-11-14: "the list jerks", most with media).
	const double kSwipeSlop = 12, kSwipeReply = 60, kSwipeMost = 90, kSwipeBack = 0.3, kSwipeSlant = 0.6;
	// The bubble a finger swipes, for the window's "finger up"; UI thread only.
	Platform::WeakReference s_swiping;
	ULONGLONG s_swipedTick = 0;  // when a bubble last moved under a finger
	bool s_fingerHooked = false;

}

void MessageBubble::Register()
{
	if (s_itemProperty != nullptr)
	{
		return;
	}
	s_itemProperty = DependencyProperty::Register(L"Item", Object::typeid, MessageBubble::typeid,
		ref new PropertyMetadata(nullptr, ref new PropertyChangedCallback(&MessageBubble::OnItemChanged)));
}

MessageBubble::MessageBubble()
	: _avatarGeneration(0), _signLeft(0), _pressY(0), _pressOnSlider(false), _strayed(0), _swipeArmed(false), _swipeDead(false), _swipeBuzzed(false),
	  _nearby(false), _swipeRun(0)
{
	DefaultStyleKey = L"Sup.Controls.MessageBubble";
}

Object^ MessageBubble::Item::get()
{
	return GetValue(s_itemProperty);
}

void MessageBubble::Item::set(Object^ value)
{
	SetValue(s_itemProperty, value);
}

void MessageBubble::OnApplyTemplate()
{
	Control::OnApplyTemplate();
	_root = dynamic_cast<Grid^>(GetTemplateChild(L"PART_Root"));
	_bubble = dynamic_cast<Grid^>(GetTemplateChild(L"PART_Bubble"));
	_day = dynamic_cast<TextBlock^>(GetTemplateChild(L"PART_Day"));
	_shift = dynamic_cast<TranslateTransform^>(GetTemplateChild(L"PART_Shift"));
	_sign = dynamic_cast<FrameworkElement^>(GetTemplateChild(L"PART_Sign"));
	_signShift = dynamic_cast<TranslateTransform^>(GetTemplateChild(L"PART_SignShift"));
	WeakReference weakSelf(this);
	_day->Tapped += ref new Windows::UI::Xaml::Input::TappedEventHandler([weakSelf](Object^, Windows::UI::Xaml::Input::TappedRoutedEventArgs^ e)
	{
		MessageBubble^ self = weakSelf.Resolve<MessageBubble>();
		if (self != nullptr && self->_item != nullptr && DayTapped && !JustSwiped())
		{
			e->Handled = true;
			DayTapped(self->_item->Row().ts);
		}
	});
	_bubble->ManipulationStarted += ref new Windows::UI::Xaml::Input::ManipulationStartedEventHandler(this, &MessageBubble::OnSwipeStarted);
	_bubble->ManipulationDelta += ref new Windows::UI::Xaml::Input::ManipulationDeltaEventHandler(this, &MessageBubble::OnSwipeDelta);
	_bubble->ManipulationCompleted += ref new Windows::UI::Xaml::Input::ManipulationCompletedEventHandler(this, &MessageBubble::OnSwipeCompleted);
	_bubble->PointerCaptureLost += ref new Windows::UI::Xaml::Input::PointerEventHandler(this, &MessageBubble::OnSwipeLost);
	_bubble->PointerCanceled += ref new Windows::UI::Xaml::Input::PointerEventHandler(this, &MessageBubble::OnSwipeLost);
	// The finger's way up and down, which a sideways manipulation does not tell;
	// handled presses too: a picture's button takes its own.
	_bubble->AddHandler(UIElement::PointerPressedEvent,
		ref new Windows::UI::Xaml::Input::PointerEventHandler(this, &MessageBubble::OnPressed), true);
	_bubble->AddHandler(UIElement::PointerMovedEvent,
		ref new Windows::UI::Xaml::Input::PointerEventHandler(this, &MessageBubble::OnMoved), true);
	_tail = dynamic_cast<Polygon^>(GetTemplateChild(L"PART_Tail"));
	_tailTransform = dynamic_cast<CompositeTransform^>(GetTemplateChild(L"PART_TailTransform"));
	_background = dynamic_cast<Rectangle^>(GetTemplateChild(L"PART_Background"));
	_author = dynamic_cast<TextBlock^>(GetTemplateChild(L"PART_Author"));
	_authorLine = dynamic_cast<UIElement^>(GetTemplateChild(L"PART_AuthorLine"));
	_avatarBox = dynamic_cast<FrameworkElement^>(GetTemplateChild(L"PART_AvatarBox"));
	if (auto avatarTap = dynamic_cast<Windows::UI::Xaml::Controls::Primitives::ButtonBase^>(_avatarBox))
	{
		avatarTap->Click += ref new RoutedEventHandler(this, &MessageBubble::OnAvatarClick);
	}
	_bubbleTap = dynamic_cast<UIElement^>(GetTemplateChild(L"PART_BubbleTap"));
	SwipeWithBubble(_bubbleTap);  // a swipe begun on the bubble's own press is the bubble's
	_avatar = dynamic_cast<Image^>(GetTemplateChild(L"PART_Avatar"));
	_avatarPath = "-";  // nothing shown yet
	_content = dynamic_cast<Border^>(GetTemplateChild(L"PART_Content"));
	_inside = ref new Grid();
	auto quoteRow = ref new RowDefinition();
	quoteRow->Height = GridLength(0, GridUnitType::Auto);
	auto viewRow = ref new RowDefinition();
	viewRow->Height = GridLength(0, GridUnitType::Auto);
	_inside->RowDefinitions->Append(quoteRow);
	_inside->RowDefinitions->Append(viewRow);
	_content->Child = _inside;
	_view = nullptr;
	_quote = nullptr;
	_footer = dynamic_cast<MessageFooter^>(GetTemplateChild(L"PART_Footer"));
	_reactions = dynamic_cast<TextBlock^>(GetTemplateChild(L"PART_Reactions"));
	_incoming = Resource(L"WaIncomingBrush");
	_outgoing = Resource(L"PhoneAccentBrush");
	_divider = Resource(L"WaDividerBrush");
	if (Made)
	{
		Made(this);
	}
	Show();
}

void MessageBubble::OnItemChanged(DependencyObject^ target, DependencyPropertyChangedEventArgs^ e)
{
	auto self = safe_cast<MessageBubble^>(target);
	self->SwipeReset();  // a recycled row comes upright and in place
	self->Listen(dynamic_cast<MessageItem^>(e->NewValue));
	self->Show();
}

void MessageBubble::Listen(MessageItem^ item)
{
	if (_item != nullptr)
	{
		_item->PropertyChanged -= _token;
	}
	_item = item;
	if (_item != nullptr)
	{
		WeakReference weak(this);
		_token = _item->PropertyChanged += ref new PropertyChangedEventHandler([weak](Object^, PropertyChangedEventArgs^ e)
		{
			MessageBubble^ self = weak.Resolve<MessageBubble>();
			if (self == nullptr)
			{
				return;
			}
			// A transfer moved: only the view's bar (it ticks many times a second).
			if (e->PropertyName == L"Progress")
			{
				self->ShowProgress();
				return;
			}
			self->Show();  // "" or a preview came (the footer may go onto it)
		});
	}
}

Control^ MessageBubble::ViewFor(MessageKind kind)
{
	// A photo and a video share a view, as a voice message and an audio file.
	MessageKind as = kind == MessageKind::Video ? MessageKind::Image : kind == MessageKind::Voice ? MessageKind::Audio : kind;
	Control^ &view = _views[static_cast<int>(as)];
	if (view == nullptr)
	{
		switch (as)
		{
		case MessageKind::LargeEmoji: view = ref new LargeEmojiMessageView(); break;
		case MessageKind::Divider: view = ref new UnreadDividerView(); break;
		case MessageKind::Image: view = ref new ImageMessageView(); break;
		case MessageKind::Audio: view = ref new AudioMessageView(); break;
		case MessageKind::Document: view = ref new DocumentMessageView(); break;
		case MessageKind::Contact: view = ref new ContactMessageView(); break;
		case MessageKind::Location: view = ref new LocationMessageView(); break;
		case MessageKind::Sticker: view = ref new StickerMessageView(); break;
		case MessageKind::Revoked: view = ref new RevokedMessageView(); break;
		case MessageKind::Unsupported: view = ref new UnsupportedMessageView(); break;
		default: view = ref new TextMessageView(); break;
		}
		Grid::SetRow(view, 1);
	}
	return Swap(view);
}

Control^ MessageBubble::Swap(Control^ view)
{
	if (_view != view)
	{
		if (_view != nullptr)
		{
			unsigned at;
			if (_inside->Children->IndexOf(_view, &at))
			{
				_inside->Children->RemoveAt(at);
			}
		}
		_inside->Children->Append(view);
		_view = view;
	}
	return view;
}

void MessageBubble::ShowQuote(MessageItem^ item)
{
	const bool shown = item->HasQuote && !item->IsDivider();
	if (!shown)
	{
		if (_quote != nullptr)
		{
			_quote->Visibility = Windows::UI::Xaml::Visibility::Collapsed;
		}
		return;
	}
	if (_quote == nullptr)
	{
		_quote = ref new QuotedMessageView();
		_quote->Margin = Thickness(0, 0, 0, 4.8);  // to the content
		_inside->Children->Append(_quote);
	}
	_quote->Visibility = Windows::UI::Xaml::Visibility::Visible;
	safe_cast<QuotedMessageView^>(_quote)->Show(item);
}

void MessageBubble::ShowProgress()
{
	if (auto image = dynamic_cast<ImageMessageView^>(_view))
	{
		image->ShowProgress();
	}
	else if (auto audio = dynamic_cast<AudioMessageView^>(_view))
	{
		audio->ShowProgress();
	}
	else if (auto document = dynamic_cast<DocumentMessageView^>(_view))
	{
		document->ShowProgress();
	}
	else if (auto mosaic = dynamic_cast<AlbumMessageView^>(_view))
	{
		mosaic->ShowProgress();
	}
}

void MessageBubble::ShowDivider(MessageItem^ item)
{
	// The artifact's ".sysl": the whole width, centred, 4 px -> 6.4 above and
	// below; no background, tail, author or footer.
	Grid::SetColumn(_bubble, 0);
	Grid::SetColumnSpan(_bubble, 5);
	_bubble->HorizontalAlignment = Windows::UI::Xaml::HorizontalAlignment::Stretch;
	// As far from the bubble over it as the next bubble stands from it: that
	// one's own gap above is a run's (a call ends a run), 14.4; the unread line
	// goes through runs, so it keeps a little of its own under it. Under a day's
	// title, the title's gap.
	const bool call = item->KindOf() == MessageKind::Call;
	_bubble->Margin = Thickness(0, item->DayTitle != nullptr ? 4.8 : call ? 14.4 : 9.6, 0, call ? 0 : 4.8);
	_bubble->MinWidth = 0;
	_background->Fill = nullptr;
	_tail->Visibility = Windows::UI::Xaml::Visibility::Collapsed;
	_author->Visibility = Windows::UI::Xaml::Visibility::Collapsed;
	_authorLine->Visibility = Windows::UI::Xaml::Visibility::Collapsed;
	_avatarBox->Visibility = Windows::UI::Xaml::Visibility::Collapsed;
	_footer->Visibility = Windows::UI::Xaml::Visibility::Collapsed;
	_reactions->Visibility = Windows::UI::Xaml::Visibility::Collapsed;
	_content->Margin = Thickness(19.2, 0, 19.2, 0);
	ShowQuote(item);
	auto view = safe_cast<UnreadDividerView^>(ViewFor(MessageKind::Divider));
	if (item->KindOf() == MessageKind::Call)
	{
		view->Show(item->Text, item->Row().callVideo ? L"ms-appx:///Assets/Wa/call-video.png"
			: L"ms-appx:///Assets/Wa/title-phone.png");
		return;
	}
	view->Show(Sup::Services::AppHost::Current().Localizer().GetPlural(L"UnreadDividerPlural", item->UnreadCount), nullptr);
}

void MessageBubble::OnSwipeStarted(Object^ sender, Windows::UI::Xaml::Input::ManipulationStartedRoutedEventArgs^ e)
{
	(void) sender;
	(void) e;
	_swipeArmed = false;
	_swipeBuzzed = false;
	// A button's swipe comes here whatever the bubble's own mode: none while selecting.
	_swipeDead = _bubble->ManipulationMode == Windows::UI::Xaml::Input::ManipulationModes::System || _pressOnSlider;
	// A transform of its own for every swipe: on some bubbles the one a board had
	// moved before no longer showed what was written to it - the sign went, the
	// bubble stood (the phone, 2026-11-14; spec M §8.3 is of the same kind).
	if (_swipeBoard != nullptr)
	{
		_swipeBoard->Stop();
		_swipeBoard = nullptr;
	}
	_shift = ref new TranslateTransform();
	_bubble->RenderTransform = _shift;
	s_swiping = WeakReference(this);
	if (!s_fingerHooked)
	{
		// Once for the app: the window's "finger up" ends whichever bubble moves.
		s_fingerHooked = true;
		Window::Current->CoreWindow->PointerReleased += ref new Windows::Foundation::TypedEventHandler<
			Windows::UI::Core::CoreWindow^, Windows::UI::Core::PointerEventArgs^>(
			[](Windows::UI::Core::CoreWindow^, Windows::UI::Core::PointerEventArgs^) { MessageBubble::OnFingerUp(); });
	}
	// The sign at the bubble's left edge, level with its middle, where the
	// bubble uncovers it - by its transform: a margin was a layout pass as the
	// swipe began, and the row's middle is not the bubble's (its gap, its tail).
	const Windows::Foundation::Point at = _background->TransformToVisual(_root)->TransformPoint(Windows::Foundation::Point(0, 0));
	_signLeft = at.X - _shift->X;
	_signShift->X = _signLeft;
	_signShift->Y = at.Y + (_background->ActualHeight - _sign->ActualHeight) / 2;
}

void MessageBubble::OnSwipeDelta(Object^ sender, Windows::UI::Xaml::Input::ManipulationDeltaRoutedEventArgs^ e)
{
	(void) sender;
	if (_swipeBoard != nullptr)
	{
		_swipeBoard->Stop();  // caught on its way back: the finger has it again
		_swipeBoard = nullptr;
	}
	if (_swipeDead)
	{
		return;  // this finger scrolls
	}
	const double moved = e->Cumulative.Translation.X - kSwipeSlop;
	if (!_swipeArmed && moved >= 0)
	{
		if (_strayed > e->Cumulative.Translation.X * kSwipeSlant)
		{
			_swipeDead = true;
			return;
		}
		_swipeArmed = true;
	}
	const double x = moved < 0 ? 0 : (moved > kSwipeMost ? kSwipeMost : moved);
	_shift->X = x;
	if (x > 0)
	{
		s_swipedTick = GetTickCount64();
	}
	if (x >= kSwipeReply && !_swipeBuzzed)
	{
		_swipeBuzzed = true;
		Motion::Buzz(20);  // far enough: let go and it is a reply
	}
	// In the middle of the room the bubble left, once that is wider than the sign.
	_signShift->X = _signLeft + (std::max)(0.0, (x - _sign->ActualWidth) / 2);
	_sign->Opacity = x >= kSwipeReply ? 1 : x / kSwipeReply;
}

void MessageBubble::OnSwipeCompleted(Object^ sender, Windows::UI::Xaml::Input::ManipulationCompletedRoutedEventArgs^ e)
{
	(void) sender;
	(void) e;
	SwipeBack();
}

void MessageBubble::OnSwipeLost(Object^ sender, Windows::UI::Xaml::Input::PointerRoutedEventArgs^ e)
{
	(void) sender;
	(void) e;
	SwipeBack();  // the list's scroll took the finger: this swipe may never complete
}

void MessageBubble::OnPressed(Object^ sender, Windows::UI::Xaml::Input::PointerRoutedEventArgs^ e)
{
	(void) sender;
	_pressY = e->GetCurrentPoint(nullptr)->Position.Y;  // the window's: the row is flipped
	_strayed = 0;
	// On a voice note's bar the finger seeks: a sideways move is the bar's.
	_pressOnSlider = false;
	for (DependencyObject^ at = dynamic_cast<DependencyObject^>(e->OriginalSource); at != nullptr && at != _bubble;
		at = Windows::UI::Xaml::Media::VisualTreeHelper::GetParent(at))
	{
		if (dynamic_cast<Windows::UI::Xaml::Controls::Slider^>(at) != nullptr)
		{
			_pressOnSlider = true;
			break;
		}
	}
}

void MessageBubble::OnMoved(Object^ sender, Windows::UI::Xaml::Input::PointerRoutedEventArgs^ e)
{
	(void) sender;
	_strayed = (std::max)(_strayed, std::abs(static_cast<double>(e->GetCurrentPoint(nullptr)->Position.Y) - _pressY));
}

void MessageBubble::SetNearby(bool nearby)
{
	if (nearby == _nearby)
	{
		return;
	}
	_nearby = nearby;
	if (auto image = dynamic_cast<ImageMessageView^>(_view))
	{
		image->SetNearby(nearby);
	}
	else if (auto mosaic = dynamic_cast<AlbumMessageView^>(_view))
	{
		mosaic->SetNearby(nearby);
	}
}

bool MessageBubble::JustSwiped()
{
	return GetTickCount64() - s_swipedTick < 600;
}

void MessageBubble::Scrolled()
{
	// The list moves under a finger that has not yet shown it swipes: it scrolls.
	MessageBubble^ bubble = s_swiping.Resolve<MessageBubble>();
	if (bubble != nullptr && !bubble->_swipeArmed)
	{
		bubble->_swipeDead = true;
		bubble->SwipeBack();
	}
}

void MessageBubble::OnFingerUp()
{
	if (MessageBubble^ bubble = s_swiping.Resolve<MessageBubble>())
	{
		bubble->SwipeBack();
	}
}

void MessageBubble::SwipeBack()
{
	if (s_swiping.Resolve<MessageBubble>() == this)
	{
		s_swiping = WeakReference();
	}
	const double x = _shift != nullptr ? _shift->X : 0;
	if (x == 0 || _swipeBoard != nullptr)
	{
		return;  // in place, or already on its way
	}
	if (x >= kSwipeReply && !_swipeDead && _item != nullptr && Swiped)
	{
		Swiped(_item);
	}
	// The end values now, as local ones, under the board (spec M §8.3: a value
	// written at a board's end did not show on the phone); the end only stops it.
	const double shown = _sign->Opacity;
	_shift->X = 0;
	_sign->Opacity = 0;
	auto board = ref new Animation::Storyboard();
	Motion::AddSlide(board, _bubble, L"(UIElement.RenderTransform).(TranslateTransform.X)", x, 0, 0, kSwipeBack);
	Motion::AddFade(board, _sign, shown, 0, 0, kSwipeBack);
	const unsigned run = ++_swipeRun;
	WeakReference weak(this);
	board->Completed += ref new Windows::Foundation::EventHandler<Object^>([weak, run](Object^, Object^)
	{
		MessageBubble^ self = weak.Resolve<MessageBubble>();
		if (self == nullptr || self->_swipeRun != run || self->_swipeBoard == nullptr)
		{
			return;  // stopped: a finger or a recycled row has it now
		}
		self->_swipeBoard->Stop();
		self->_swipeBoard = nullptr;
	});
	_swipeBoard = board;
	board->Begin();
}

void MessageBubble::SwipeReset()
{
	++_swipeRun;
	if (_swipeBoard != nullptr)
	{
		_swipeBoard->Stop();
		_swipeBoard = nullptr;
	}
	if (_shift != nullptr)
	{
		_shift->X = 0;
		_sign->Opacity = 0;
	}
}

void MessageBubble::Show()
{
	MessageItem^ item = _item;
	if (item == nullptr || _bubble == nullptr)
	{
		return;  // no template yet: OnApplyTemplate shows it
	}
	// Check boxes shown: no side columns, the row's shift kept free (MessageMedia.h).
	const bool selecting = BubblesSelecting();
	// Select mode: the parts take no touch (the bubble's press holds them all),
	// the row's check box does.
	_bubbleTap->IsHitTestVisible = !selecting;
	_avatarBox->IsHitTestVisible = !selecting;
	_root->ColumnDefinitions->GetAt(0)->Width = GridLength(selecting ? 0 : 19.2);
	_root->ColumnDefinitions->GetAt(4)->Width = GridLength(selecting ? 0 : 19.2);
	_root->Margin = Thickness(0, 0, selecting ? kSelectShift : 0, 0);
	// An album's member: its holder shows it (MessageModel::PlaceAlbums).
	_root->Visibility = Shown(item->AlbumRole() != sup::data::AlbumRole::Member);
	if (item->AlbumRole() == sup::data::AlbumRole::Member)
	{
		return;
	}
	_day->Visibility = Shown(item->DayTitle != nullptr);
	if (item->DayTitle != nullptr)
	{
		_day->Text = item->DayTitle;
	}
	if (item->IsDivider())
	{
		// A line across the feed ("N unread", a call) is no message: it does not tilt.
		_bubbleTap->IsHitTestVisible = false;
		_bubble->ManipulationMode = Windows::UI::Xaml::Input::ManipulationModes::System;
		ShowDivider(item);
		return;
	}
	const sup::data::BubbleLayout layout = item->Layout();
	const MessageKind kind = item->KindOf();
	const bool swipes = !selecting && kind != MessageKind::Revoked && kind != MessageKind::Unsupported;
	_bubble->ManipulationMode = swipes ? Windows::UI::Xaml::Input::ManipulationModes::TranslateX
		| Windows::UI::Xaml::Input::ManipulationModes::TranslateRailsX | Windows::UI::Xaml::Input::ManipulationModes::System
		: Windows::UI::Xaml::Input::ManipulationModes::System;
	const bool bare = kind == MessageKind::LargeEmoji || kind == MessageKind::Sticker;  // no bubble around it
	const bool album = item->AlbumRole() == sup::data::AlbumRole::Head;
	// A photo or a video with a caption is a bubble: the picture in it, the
	// caption under the picture as a text, the footer in its zone (three lines
	// on the picture's shade cut a long caption off). Without one it is a tile,
	// the footer on it.
	const bool onPicture = album || ((kind == MessageKind::Image || kind == MessageKind::Video) && item->Text->IsEmpty());

	// MessageBubbleContainer.Render: incoming in columns 1-2, ours in 2-3.
	Grid::SetColumn(_bubble, layout.outgoing ? 2 : 1);
	Grid::SetColumnSpan(_bubble, 2);
	_bubble->HorizontalAlignment = layout.outgoing ? Windows::UI::Xaml::HorizontalAlignment::Right
		: Windows::UI::Xaml::HorizontalAlignment::Left;
	// SupRT: a group's incoming bubbles stand right of their authors' pictures.
	const bool pictured = item->IsGroup() && !layout.outgoing && !bare;
	// Under its day's title the title's own gap is the gap (a run's on top of it was a hole).
	_bubble->Margin = Thickness(pictured ? 38.4 : 0, item->DayTitle != nullptr ? 4.8 : layout.marginTop, 0, layout.marginBottom);
	ShowAvatar(item, layout.avatar && !bare);
	// Short messages in a run end level: a word and a word plus a letter are the same bubble.
	_bubble->MinWidth = bare ? 0 : 128;

	Brush^ fill = layout.outgoing ? _outgoing : _incoming;
	_background->Fill = bare ? nullptr : fill;

	// UpdateTail: incoming above at the left, ours below at the right, turned.
	// A picture's tile has none (modern Metro: a flap under a photo).
	const bool tailed = layout.tail && !bare && !onPicture;
	_tail->Visibility = Shown(tailed);
	if (tailed)
	{
		_tail->Fill = fill;
		Grid::SetRow(_tail, layout.tailBelow ? 4 : 0);
		_tail->HorizontalAlignment = layout.outgoing ? Windows::UI::Xaml::HorizontalAlignment::Right
			: Windows::UI::Xaml::HorizontalAlignment::Left;
		// Ours turned round to the bottom right; a group's incoming mirrored down
		// at the bottom left, by the author's picture (SupRT).
		_tailTransform->Rotation = layout.outgoing ? 180 : 0;
		_tailTransform->ScaleY = !layout.outgoing && layout.tailBelow ? -1 : 1;
		_tailTransform->TranslateY = layout.tailBelow ? -1 : 1;
	}

	const bool header = layout.header && !item->Author->IsEmpty();
	// The author in the accent's text colour: it reads on both bubble colours
	// of both themes (the metadata's white at .6 did not on the light one).
	_author->Foreground = Resource(L"WaAccentTextBrush");
	_author->Visibility = Shown(header);
	_authorLine->Visibility = Shown(header);
	if (header)
	{
		_author->Text = item->Author;
	}

	// Modern Metro: the artifact's padding 5 / 7 px -> 8 / 11.2, none above
	// under an author; audio as it was (voice notes stay as they are, spec M
	// §2: 6 x 0.8); a document's bottom is its info line, level with the footer.
	const double top = header ? 4.8 : layout.contentTop;  // 4.8 under the author's line (SupRT)
	const bool audio = kind == MessageKind::Audio || kind == MessageKind::Voice;
	// Tiles and bands have no padding (M3): photos, videos, albums, documents,
	// contacts, places - an author's line keeps its own above them.
	const bool tile = album || kind == MessageKind::Image || kind == MessageKind::Video || kind == MessageKind::Document
		|| kind == MessageKind::Contact || kind == MessageKind::Location;
	_content->Margin = tile ? Thickness(0, header ? 4.8 : 0, 0, 0)
		: audio ? Thickness(4.8, header ? 0 : 4.8, 4.8, 4.8)
		: Thickness(11.2, top, 11.2, 1.6);
	ShowQuote(item);

	// Every bubble has a footer (Data/bubblelayout.h), in a zone of its own under
	// the content, at the bubble's bottom edge (Messages.xaml says why); on a
	// picture it lies on the picture's shade, and the caption keeps its room.
	_footer->Visibility = Windows::UI::Xaml::Visibility::Visible;
	_footer->Show(item, onPicture);
	Grid::SetRow(_footer, onPicture ? 2 : 3);
	_footer->Margin = onPicture ? Thickness(0, 0, 9.6, 6.4) : Thickness(11.2, 3.2, 9.6, 4.8);
	const Windows::Foundation::Size room = onPicture ? Windows::Foundation::Size(static_cast<float>(_footer->Width() + kFooterGap),
		_footer->DesiredSize.Height) : Windows::Foundation::Size(0, 0);  // Width() measured it

	if (album)
	{
		if (_album == nullptr)
		{
			_album = ref new AlbumMessageView();
			Grid::SetRow(_album, 1);
		}
		auto mosaic = safe_cast<AlbumMessageView^>(Swap(_album));
		mosaic->SetNearby(_nearby);
		mosaic->Show(item, true);
		_reactions->Visibility = Shown(!item->Reactions->IsEmpty());
		_reactions->Text = item->Reactions;
		return;
	}
	Control^ view = ViewFor(kind);
	switch (kind)
	{
	case MessageKind::LargeEmoji:
		safe_cast<LargeEmojiMessageView^>(view)->Show(item, room);
		break;
	case MessageKind::Image:
	case MessageKind::Video:
		{
			// Modern Metro: the footer on the picture, at its bottom right over
			// the caption's shade (the artifact's ".im span"); the caption keeps
			// the footer's room at its end.
			auto image = safe_cast<ImageMessageView^>(view);
			image->SetNearby(_nearby);
			image->Show(item, room);
		}
		break;
	case MessageKind::Audio:
	case MessageKind::Voice:
		{
			safe_cast<AudioMessageView^>(view)->Show(item);
		}
		break;
	case MessageKind::Document:
		safe_cast<DocumentMessageView^>(view)->Show(item);
		break;
	case MessageKind::Contact:
		safe_cast<ContactMessageView^>(view)->Show(item);
		break;
	case MessageKind::Location:
		safe_cast<LocationMessageView^>(view)->Show(item, room.Width);
		break;
	case MessageKind::Sticker:
		safe_cast<StickerMessageView^>(view)->Show(item);
		break;
	case MessageKind::Revoked:
		safe_cast<RevokedMessageView^>(view)->Show(item, room, header);
		break;
	case MessageKind::Unsupported:
		safe_cast<UnsupportedMessageView^>(view)->Show(item, room, header);
		break;
	default:
		safe_cast<TextMessageView^>(view)->Show(item, room, header);
		break;
	}

	const bool reactions = !item->Reactions->IsEmpty();
	_reactions->Visibility = Shown(reactions);
	if (reactions)
	{
		_reactions->Text = item->Reactions;
		_reactions->HorizontalAlignment = layout.outgoing ? Windows::UI::Xaml::HorizontalAlignment::Right
			: Windows::UI::Xaml::HorizontalAlignment::Left;
	}
}

// The author's picture is a part of its own (bubble parts design §3): their
// info, as a group's participant row opens it.
void MessageBubble::OnAvatarClick(Object^ sender, RoutedEventArgs^ e)
{
	(void) sender;
	(void) e;
	if (_item == nullptr || JustSwiped() || _item->Row().senderJid.empty())
	{
		return;
	}
	auto frame = dynamic_cast<Windows::UI::Xaml::Controls::Frame^>(Windows::UI::Xaml::Window::Current->Content);
	if (frame == nullptr)
	{
		return;
	}
	Sup::Pages::ChatInfoPage::ComingWith(nullptr);
	Sup::Pages::ChatInfoPage::Forget();
	frame->Navigate(Sup::Pages::ChatInfoPage::typeid, ref new Platform::String(sup::data::utf16(_item->Row().senderJid).c_str()));
}

// SupRT: the author's picture beside a group's incoming run - theirs from
// sup.db, asked of the core once when not known yet (FetchAvatar: once per
// session there), WhatsApp's default person meanwhile.
void MessageBubble::ShowAvatar(MessageItem^ item, bool shown)
{
	_avatarBox->Visibility = Shown(shown);
	if (!shown)
	{
		return;
	}
	const sup::data::MessageRow &row = item->Row();
	if (!row.senderAvatarKnown && !row.senderJid.empty())
	{
		Sup::Services::AppHost::Current().Client().FetchAvatar(row.senderJid);
	}
	if (row.senderAvatar == _avatarPath)
	{
		return;
	}
	_avatarPath = row.senderAvatar;
	const unsigned generation = ++_avatarGeneration;
	String^ uri = !row.senderAvatar.empty() ? LocalUri(row.senderAvatar) : nullptr;
	if (uri == nullptr)
	{
		auto fallback = ref new Windows::UI::Xaml::Media::Imaging::BitmapImage();
		fallback->UriSource = ref new Windows::Foundation::Uri(L"ms-appx:///Assets/Wa/default-contact-icon.png");
		_avatar->Source = fallback;
		return;
	}
	_avatar->Source = nullptr;
	WeakReference weak(this);
	const double scale = Windows::Graphics::Display::DisplayInformation::GetForCurrentView()->RawPixelsPerViewPixel;
	DecodePicture(uri, static_cast<int>(32 * scale + 0.5), [weak, generation](Windows::UI::Xaml::Media::ImageSource^ image)
	{
		MessageBubble^ self = weak.Resolve<MessageBubble>();
		if (self != nullptr && self->_avatarGeneration == generation)
		{
			self->_avatar->Source = image;
		}
	});
}

//
// MessageBubble.cpp
//

#include "pch.h"
#include "Controls\MessageBubble.h"
#include "Controls\Messages\LargeEmojiMessageView.h"
#include "Controls\Messages\TextMessageView.h"
#include "Controls\Messages\UnreadDividerView.h"
#include "Services\AppHost.h"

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

	// The gap between the text's last word and the footer laid over it.
	const double kFooterGap = 4.8;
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
	_bubble = dynamic_cast<Grid^>(GetTemplateChild(L"PART_Bubble"));
	_tail = dynamic_cast<Polygon^>(GetTemplateChild(L"PART_Tail"));
	_tailTransform = dynamic_cast<CompositeTransform^>(GetTemplateChild(L"PART_TailTransform"));
	_background = dynamic_cast<Rectangle^>(GetTemplateChild(L"PART_Background"));
	_author = dynamic_cast<TextBlock^>(GetTemplateChild(L"PART_Author"));
	_content = dynamic_cast<Border^>(GetTemplateChild(L"PART_Content"));
	_footer = dynamic_cast<MessageFooter^>(GetTemplateChild(L"PART_Footer"));
	_reactions = dynamic_cast<TextBlock^>(GetTemplateChild(L"PART_Reactions"));
	_incoming = Resource(L"PhoneAccentBrush");
	_outgoing = Resource(L"WaDarkAccentBrush");
	_divider = Resource(L"WaDividerBrush");
	Show();
}

void MessageBubble::OnItemChanged(DependencyObject^ target, DependencyPropertyChangedEventArgs^ e)
{
	auto self = safe_cast<MessageBubble^>(target);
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
			// A preview or a transfer moved: only the view's part (task 11's views).
			if (e->PropertyName == L"Thumb" || e->PropertyName == L"Progress")
			{
				return;
			}
			self->Show();
		});
	}
}

Control^ MessageBubble::ViewFor(MessageKind kind)
{
	// The kinds without a view of their own yet show their text.
	MessageKind as = kind;
	if (as != MessageKind::LargeEmoji && as != MessageKind::Divider)
	{
		as = MessageKind::Text;
	}
	Control^ &view = _views[static_cast<int>(as)];
	if (view == nullptr)
	{
		switch (as)
		{
		case MessageKind::LargeEmoji: view = ref new LargeEmojiMessageView(); break;
		case MessageKind::Divider: view = ref new UnreadDividerView(); break;
		default: view = ref new TextMessageView(); break;
		}
	}
	if (_content->Child != view)
	{
		_content->Child = view;
	}
	return view;
}

void MessageBubble::ShowDivider(MessageItem^ item)
{
	// UnreadDividerViewModel: the whole width, 12 above and below, its text
	// 24,12 in from the band's edges; no tail, author or footer.
	Grid::SetColumn(_bubble, 0);
	Grid::SetColumnSpan(_bubble, 5);
	_bubble->HorizontalAlignment = Windows::UI::Xaml::HorizontalAlignment::Stretch;
	_bubble->Margin = Thickness(0, 9.6, 0, 9.6);
	_background->Fill = _divider;
	_tail->Visibility = Windows::UI::Xaml::Visibility::Collapsed;
	_author->Visibility = Windows::UI::Xaml::Visibility::Collapsed;
	_footer->Visibility = Windows::UI::Xaml::Visibility::Collapsed;
	_reactions->Visibility = Windows::UI::Xaml::Visibility::Collapsed;
	_content->Margin = Thickness(19.2, 9.6, 19.2, 9.6);
	auto view = safe_cast<UnreadDividerView^>(ViewFor(MessageKind::Divider));
	view->Show(Sup::Services::AppHost::Current().Localizer().GetPlural(L"UnreadDividerPlural", item->UnreadCount));
}

void MessageBubble::Show()
{
	MessageItem^ item = _item;
	if (item == nullptr || _bubble == nullptr)
	{
		return;  // no template yet: OnApplyTemplate shows it
	}
	if (item->IsDivider())
	{
		ShowDivider(item);
		return;
	}
	const sup::data::BubbleLayout layout = item->Layout();
	const MessageKind kind = item->KindOf();
	const bool bare = kind == MessageKind::LargeEmoji;  // no bubble around it

	// MessageBubbleContainer.Render: incoming in columns 1-2, ours in 2-3.
	Grid::SetColumn(_bubble, layout.outgoing ? 2 : 1);
	Grid::SetColumnSpan(_bubble, 2);
	_bubble->HorizontalAlignment = layout.outgoing ? Windows::UI::Xaml::HorizontalAlignment::Right
		: Windows::UI::Xaml::HorizontalAlignment::Left;
	_bubble->Margin = Thickness(0, layout.marginTop, 0, layout.marginBottom);

	Brush^ fill = layout.outgoing ? _outgoing : _incoming;
	_background->Fill = bare ? nullptr : fill;

	// UpdateTail: incoming above at the left, ours below at the right, turned.
	_tail->Visibility = Shown(layout.tail && !bare);
	if (layout.tail && !bare)
	{
		_tail->Fill = fill;
		Grid::SetRow(_tail, layout.outgoing ? 3 : 0);
		_tail->HorizontalAlignment = layout.outgoing ? Windows::UI::Xaml::HorizontalAlignment::Right
			: Windows::UI::Xaml::HorizontalAlignment::Left;
		_tailTransform->Rotation = layout.outgoing ? 180 : 0;
		_tailTransform->TranslateY = layout.outgoing ? -1 : 1;
	}

	const bool header = layout.header && !item->Author->IsEmpty();
	_author->Visibility = Shown(header);
	if (header)
	{
		_author->Text = item->Author;
	}

	// ViewPanelMargin: 12 x 0.8 around, none above under an author.
	_content->Margin = Thickness(9.6, header ? 0 : layout.contentTop, 9.6, 9.6);

	_footer->Visibility = Windows::UI::Xaml::Visibility::Visible;
	_footer->Show(item);
	const Windows::Foundation::Size room(static_cast<float>(_footer->Width() + kFooterGap),
		_footer->DesiredSize.Height);  // Width() measured it

	Control^ view = ViewFor(kind);
	if (kind == MessageKind::LargeEmoji)
	{
		safe_cast<LargeEmojiMessageView^>(view)->Show(item, room);
	}
	else
	{
		safe_cast<TextMessageView^>(view)->Show(item, room, header);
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

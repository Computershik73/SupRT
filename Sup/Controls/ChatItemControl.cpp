//
// ChatItemControl.cpp
//

#include "pch.h"
#include "Controls\ChatItemControl.h"

using namespace Sup::Controls;
using namespace Sup::ViewModels;

using namespace Platform;
using namespace Windows::Foundation;
using namespace Windows::UI;
using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Controls;
using namespace Windows::UI::Xaml::Data;
using namespace Windows::UI::Xaml::Media;
using namespace Windows::UI::Xaml::Shapes;

DependencyProperty^ ChatItemControl::s_itemProperty = nullptr;

namespace
{
	// Segoe UI Symbol (the glyphs of SymbolIcon's Contact, People).
	const wchar_t *const kContactGlyph = L"\xE13D";
	const wchar_t *const kGroupGlyph = L"\xE125";

	// sup::data::MsgStatus.
	const int kError = 0, kPending = 1, kServerAck = 2, kRead = 4;

	Brush^ Resource(const wchar_t *key)
	{
		return safe_cast<Brush^>(Application::Current->Resources->Lookup(ref new String(key)));
	}

	// A polyline in the tick's 20 x 14.4 box (WhatsApp's 25 x 18 times 0.8).
	PathFigure^ Line(std::initializer_list<Point> points)
	{
		auto figure = ref new PathFigure();
		auto it = points.begin();
		figure->StartPoint = *it;
		auto segment = ref new PolyLineSegment();
		for (++it; it != points.end(); ++it)
		{
			segment->Points->Append(*it);
		}
		figure->Segments->Append(segment);
		figure->IsClosed = false;
		return figure;
	}

	Geometry^ TickGeometry(int status)
	{
		auto geometry = ref new PathGeometry();
		if (status == kPending)
		{
			// A clock: its face and two hands.
			auto group = ref new GeometryGroup();
			auto face = ref new EllipseGeometry();
			face->Center = Point(10, 7.2f);
			face->RadiusX = 5.6;
			face->RadiusY = 5.6;
			group->Children->Append(face);
			geometry->Figures->Append(Line({ Point(10, 4), Point(10, 7.2f), Point(12.4f, 8.6f) }));
			group->Children->Append(geometry);
			return group;
		}
		if (status == kServerAck)
		{
			geometry->Figures->Append(Line({ Point(4, 7.5f), Point(7.5f, 11), Point(15, 3) }));
			return geometry;
		}
		// Delivered, read, played: two, the second's short stroke under the first.
		geometry->Figures->Append(Line({ Point(1, 7.5f), Point(4.5f, 11), Point(12, 3) }));
		geometry->Figures->Append(Line({ Point(7.6f, 9.1f), Point(9.5f, 11), Point(17, 3) }));
		return geometry;
	}
}

void ChatItemControl::Register()
{
	if (s_itemProperty != nullptr)
	{
		return;
	}
	s_itemProperty = DependencyProperty::Register(L"Item", Object::typeid, ChatItemControl::typeid,
		ref new PropertyMetadata(nullptr, ref new PropertyChangedCallback(&ChatItemControl::OnItemChanged)));
}

ChatItemControl::ChatItemControl()
	: _tickStatus(-1)
{
	DefaultStyleKey = L"Sup.Controls.ChatItemControl";
}

Object^ ChatItemControl::Item::get()
{
	return GetValue(s_itemProperty);
}

void ChatItemControl::Item::set(Object^ value)
{
	SetValue(s_itemProperty, value);
}

void ChatItemControl::OnApplyTemplate()
{
	Control::OnApplyTemplate();
	_avatar = dynamic_cast<TextBlock^>(GetTemplateChild(L"PART_Avatar"));
	_title = dynamic_cast<TextBlock^>(GetTemplateChild(L"PART_Title"));
	_time = dynamic_cast<TextBlock^>(GetTemplateChild(L"PART_Time"));
	_sender = dynamic_cast<TextBlock^>(GetTemplateChild(L"PART_Sender"));
	_tick = dynamic_cast<Path^>(GetTemplateChild(L"PART_Tick"));
	_error = dynamic_cast<TextBlock^>(GetTemplateChild(L"PART_Error"));
	_preview = dynamic_cast<TextBlock^>(GetTemplateChild(L"PART_Preview"));
	_muted = dynamic_cast<TextBlock^>(GetTemplateChild(L"PART_Muted"));
	_pinned = dynamic_cast<TextBlock^>(GetTemplateChild(L"PART_Pinned"));
	_unread = dynamic_cast<TextBlock^>(GetTemplateChild(L"PART_Unread"));
	_tickStatus = -1;
	Show();
}

void ChatItemControl::OnItemChanged(DependencyObject^ target, DependencyPropertyChangedEventArgs^ e)
{
	auto self = safe_cast<ChatItemControl^>(target);
	self->Listen(dynamic_cast<ChatItem^>(e->NewValue));
	self->Show();
}

void ChatItemControl::Listen(ChatItem^ item)
{
	if (_item != nullptr)
	{
		_item->PropertyChanged -= _token;
	}
	_item = item;
	if (_item != nullptr)
	{
		WeakReference weak(this);
		_token = _item->PropertyChanged += ref new PropertyChangedEventHandler([weak](Object^, PropertyChangedEventArgs^)
		{
			if (ChatItemControl^ self = weak.Resolve<ChatItemControl>())
			{
				self->Show();
			}
		});
	}
}

void ChatItemControl::Show()
{
	ChatItem^ item = _item;
	if (item == nullptr || _title == nullptr)
	{
		return;  // no template yet: OnApplyTemplate shows it
	}
	_avatar->Text = ref new String(item->IsGroup ? kGroupGlyph : kContactGlyph);
	_title->Text = item->Title;
	_time->Text = item->Time;

	// WhatsApp's SubtitleBrush: the accent while something is unread (and the
	// chat is not muted), else subtle.
	Brush^ subtitle = item->HasUnread && !item->Muted ? Resource(L"SupAccentBrush") : Resource(L"PhoneMidBrush");
	_sender->Text = item->Sender;
	_sender->Foreground = subtitle;
	_sender->Visibility = item->Sender->IsEmpty() ? Windows::UI::Xaml::Visibility::Collapsed : Windows::UI::Xaml::Visibility::Visible;
	ShowTicks(item);
	_preview->Text = item->Preview;
	_preview->Foreground = subtitle;
	_muted->Visibility = item->Muted ? Windows::UI::Xaml::Visibility::Visible : Windows::UI::Xaml::Visibility::Collapsed;
	_pinned->Visibility = item->Pinned ? Windows::UI::Xaml::Visibility::Visible : Windows::UI::Xaml::Visibility::Collapsed;
	_unread->Text = item->Unread > 0 ? item->Unread.ToString() : L"";
	_unread->Foreground = subtitle;
	_unread->Visibility = item->Unread > 0 ? Windows::UI::Xaml::Visibility::Visible : Windows::UI::Xaml::Visibility::Collapsed;
}

void ChatItemControl::ShowTicks(ChatItem^ item)
{
	// Ours only, and not on a message deleted for everyone (its text says so).
	const bool ours = item->HasTicks;
	const int status = item->LastStatus;
	_error->Visibility = ours && status == kError ? Windows::UI::Xaml::Visibility::Visible : Windows::UI::Xaml::Visibility::Collapsed;
	if (!ours || status == kError)
	{
		_tick->Visibility = Windows::UI::Xaml::Visibility::Collapsed;
		return;
	}
	_tick->Visibility = Windows::UI::Xaml::Visibility::Visible;
	const int shape = status >= kRead ? kRead - 1 : status;  // read and played: delivered's shape
	if (shape != _tickStatus || _tickStatus < 0)
	{
		_tick->Data = TickGeometry(shape);
		_tickStatus = shape;
	}
	_tick->Stroke = ref new SolidColorBrush(status >= kRead ? ColorHelper::FromArgb(0xFF, 0x34, 0xB7, 0xF1)
		: ColorHelper::FromArgb(0x99, 0xFF, 0xFF, 0xFF));
}

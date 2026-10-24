//
// ChatListPanel.xaml.cpp
//

#include "pch.h"
#include "Views\ChatListPanel.xaml.h"
#include "Services\AppHost.h"
#include "Controls\Motion.h"
#include "Data\utf.h"
#include "Pages\ChatPage.xaml.h"

using namespace Sup::Views;
using namespace Sup::Services;

using namespace Platform;
using namespace Windows::Foundation;
using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Controls;
using namespace Windows::UI::Xaml::Media::Animation;

ChatListPanel::ChatListPanel()
	: _subscription(0), _languageSubscription(0), _introPending(false), _introDelay(0)
{
	InitializeComponent();
	List->ItemsSource = AppHost::Current().Chats().Items();
	WeakReference weak(this);
	Loaded += ref new RoutedEventHandler([weak](Object^, RoutedEventArgs^)
	{
		ChatListPanel^ self = weak.Resolve<ChatListPanel>();
		if (self == nullptr || self->_subscription != 0)
		{
			return;
		}
		self->_subscription = AppHost::Current().Chats().Subscribe([weak]()
		{
			if (ChatListPanel^ panel = weak.Resolve<ChatListPanel>())
			{
				panel->ShowEmpty();
				panel->TryIntro();
			}
		});
		self->_languageSubscription = AppHost::Current().Localizer().Subscribe([weak]()
		{
			if (ChatListPanel^ panel = weak.Resolve<ChatListPanel>())
			{
				panel->ShowEmpty();
			}
		});
		self->ShowEmpty();
		self->TryIntro();
	});
	Unloaded += ref new RoutedEventHandler([weak](Object^, RoutedEventArgs^)
	{
		if (ChatListPanel^ self = weak.Resolve<ChatListPanel>())
		{
			AppHost::Current().Chats().Unsubscribe(self->_subscription);
			AppHost::Current().Localizer().Unsubscribe(self->_languageSubscription);
			self->_subscription = self->_languageSubscription = 0;
			if (self->_introPending)
			{
				// Gone before its rows came: no feather, and nothing left hidden.
				self->_introPending = false;
				self->List->Opacity = 1;
				self->Empty->Opacity = 1;
			}
		}
	});
}

void ChatListPanel::Intro(double delay)
{
	_introDelay = delay;
	_introPending = true;
	List->Opacity = 0;
	Empty->Opacity = 0;
	TryIntro();
}

void ChatListPanel::TryIntro()
{
	if (_introPending && _introDelay >= 0 && AppHost::Current().Chats().IsLoaded())
	{
		RunIntro();
	}
}

void ChatListPanel::RunIntro()
{
	_introPending = false;
	// The model's rows into containers now, to know which are on screen.
	UpdateLayout();
	const double kStep = 0.04;  // between two rows, as the phone's feather
	auto board = ref new Storyboard();
	std::vector<UIElement^> targets;
	double delay = _introDelay;
	if (Empty->Visibility == Windows::UI::Xaml::Visibility::Visible)
	{
		Sup::Controls::Motion::AddTurnstileIn(board, Empty, delay, this);
		targets.push_back(Empty);
	}
	const double height = List->ActualHeight;
	for (unsigned i = 0; i < List->Items->Size; ++i)
	{
		auto container = dynamic_cast<ListViewItem^>(List->ContainerFromIndex(i));
		if (container == nullptr || container->ContentTemplateRoot == nullptr)
		{
			break;
		}
		const Point at = container->TransformToVisual(List)->TransformPoint(Point(0, 0));
		if (at.Y >= height)
		{
			break;  // the rest is below the screen: no one sees it come
		}
		// The row, not its container: the container's template has its own
		// press animations.
		auto row = safe_cast<FrameworkElement^>(container->ContentTemplateRoot);
		Sup::Controls::Motion::AddTurnstileIn(board, row, delay, this);
		targets.push_back(row);
		delay += kStep;
	}
	List->Opacity = 1;
	Empty->Opacity = 1;
	Sup::Controls::Motion::BeginTurnstile(board, targets);
}

void ChatListPanel::ShowEmpty()
{
	ViewModels::ChatListModel &chats = AppHost::Current().Chats();
	const bool empty = chats.IsLoaded() && chats.Items()->Size == 0;
	Empty->Visibility = empty ? Windows::UI::Xaml::Visibility::Visible : Windows::UI::Xaml::Visibility::Collapsed;
	if (empty)
	{
		// ContactsPage.UpdateChatListHelpText: string.Format(StartNewChatHelpText, "➕").
		std::wstring text = AppHost::Current().Localizer().Get(L"StartNewChatHelpText")->Data();
		const size_t at = text.find(L"{0}");
		if (at != std::wstring::npos)
		{
			text.replace(at, 3, L"\x2795");
		}
		EmptyText->Text = ref new String(text.c_str());
	}
}

void ChatListPanel::OnRowClick(Object^ sender, ItemClickEventArgs^ e)
{
	(void) sender;
	auto chat = dynamic_cast<ViewModels::ChatItem^>(e->ClickedItem);
	auto frame = dynamic_cast<Frame^>(Window::Current->Content);
	if (chat != nullptr && frame != nullptr)
	{
		frame->Navigate(Sup::Pages::ChatPage::typeid, chat->Jid);
	}
}

void ChatListPanel::OnRowHolding(Object^ sender, Windows::UI::Xaml::Input::HoldingRoutedEventArgs^ e)
{
	if (e->HoldingState != Windows::UI::Input::HoldingState::Started)
	{
		return;
	}
	auto row = safe_cast<Sup::Controls::ChatItemControl^>(sender);
	auto chat = dynamic_cast<ViewModels::ChatItem^>(row->Item);
	if (chat == nullptr)
	{
		return;
	}
	Localizer &loc = AppHost::Current().Localizer();
	auto menu = ref new Windows::UI::Xaml::Controls::MenuFlyout();
	auto add = [&menu, &loc](const wchar_t *key, bool enabled) -> Windows::UI::Xaml::Controls::MenuFlyoutItem^
	{
		auto item = ref new Windows::UI::Xaml::Controls::MenuFlyoutItem();
		item->Text = loc.GetLower(ref new String(key));
		item->IsEnabled = enabled;
		menu->Items->Append(item);
		return item;
	};
	// ConversationToContextMenuConverter 2.16, in its order.
	auto read = add(chat->HasUnread ? L"MarkAsRead" : L"MarkAsUnread", chat->HasUnread);
	if (chat->HasUnread)
	{
		String^ jid = chat->Jid;
		read->Click += ref new RoutedEventHandler([jid](Object^, RoutedEventArgs^)
		{
			AppHost::Current().Client().MarkRead(sup::data::utf8(jid->Data(), jid->Length()));
		});
	}
	add(L"Archive", false);
	add(L"Delete", false);
	add(chat->IsGroup ? L"GroupInfo" : L"ViewContactDetails", false);
	if (chat->IsGroup)
	{
		add(L"LeaveGroup", false);
	}
	menu->ShowAt(row);
	e->Handled = true;
}

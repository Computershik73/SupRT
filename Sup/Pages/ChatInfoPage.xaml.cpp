//
// ChatInfoPage.xaml.cpp
//

#include "pch.h"
#include "Pages\ChatInfoPage.xaml.h"
#include "App.xaml.h"
#include "Pages\ChatPage.xaml.h"
#include "Pages\RecipientPickerPage.xaml.h"
#include "Data\phonematch.h"
#include "Data\utf.h"
#include "Services\AppHost.h"
#include "Services\MediaActions.h"
#include "ViewModels\ContactItem.h"

using namespace Sup::Pages;
using namespace Sup::Services;
using namespace Sup::ViewModels;

using namespace Platform;
using namespace Platform::Collections;
using namespace Windows::Foundation;
using namespace Windows::Phone::UI::Input;
using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Controls;
using namespace Windows::UI::Xaml::Navigation;

namespace
{
	String^ Str(const std::string &s)
	{
		const std::wstring w = sup::data::utf16(s);
		return ref new String(w.c_str(), static_cast<unsigned>(w.size()));
	}

	Windows::UI::Xaml::Visibility Shown(bool shown)
	{
		return shown ? Windows::UI::Xaml::Visibility::Visible : Windows::UI::Xaml::Visibility::Collapsed;
	}

	const int kMaxMembers = 1024;  // WhatsApp's limit now (2.16 asked its settings)
}

ChatInfoPage::ChatInfoPage()
	: _subscription(0), _languageSubscription(0)
{
	InitializeComponent();
	NavigationCacheMode = Navigation::NavigationCacheMode::Disabled;
	Photo->SetZoomHost(ZoomHost, Content);
}

void ChatInfoPage::OnNavigatedTo(NavigationEventArgs^ e)
{
	Page::OnNavigatedTo(e);
	String^ jid = dynamic_cast<String^>(e->Parameter);
	_jid = jid != nullptr ? sup::data::utf8(jid->Data(), jid->Length()) : std::string();
	AppHost &host = AppHost::Current();
	_model.reset(new InfoModel(host.Client(), host.Reader()));
	WeakReference weak(this);
	_subscription = _model->Subscribe([weak]()
	{
		if (ChatInfoPage^ self = weak.Resolve<ChatInfoPage>())
		{
			self->Show();
		}
	});
	_languageSubscription = host.Localizer().Subscribe([weak]()
	{
		if (ChatInfoPage^ self = weak.Resolve<ChatInfoPage>())
		{
			self->ShowTexts();
			self->Show();
		}
	});
	_backToken = HardwareButtons::BackPressed += ref new EventHandler<BackPressedEventArgs^>([weak](Object^, BackPressedEventArgs^ args)
	{
		ChatInfoPage^ self = weak.Resolve<ChatInfoPage>();
		if (self == nullptr)
		{
			return;
		}
		if (self->Photo->Unzoom())
		{
			args->Handled = true;
		}
		else if (self->Frame != nullptr && self->Frame->CanGoBack)
		{
			args->Handled = true;
			self->Frame->GoBack();
		}
	});
	// No viewer of Sup's own yet: the phone's app for a photo or a video.
	MediaView->Opened = [](MediaItem^ item)
	{
		MediaActions::Open(item->Row());
	};
	String^ chat = Str(_jid);
	MediaView->AudioOpened = [chat](MediaItem^ item)
	{
		ChatPage::ShowMessage(chat, item->Id());
	};
	_model->Open(_jid);
	MediaView->Open(Str(_jid));
	ShowTexts();
	Show();
}

void ChatInfoPage::OnNavigatedFrom(NavigationEventArgs^ e)
{
	Page::OnNavigatedFrom(e);
	AppHost &host = AppHost::Current();
	if (_model != nullptr)
	{
		_model->Unsubscribe(_subscription);
		_model->Close();
	}
	host.Localizer().Unsubscribe(_languageSubscription);
	HardwareButtons::BackPressed -= _backToken;
	_subscription = _languageSubscription = 0;
	MediaView->Close();
	Photo->Unzoom();
}

void ChatInfoPage::ShowTexts()
{
	Localizer &loc = AppHost::Current().Localizer();
	const bool group = _model != nullptr && _model->IsGroup();
	ProfileTab->Header = loc.GetLower(group ? L"Info" : L"ProfileTitle");
	MediaTab->Header = loc.GetLower(L"Media");
	SubjectTitle->Text = loc.GetLower(L"GroupInfoSubject");
	MembersTitle->Text = loc.GetLower(L"GroupInfoParticipants");
	ReadOnlyText->Text = loc.Get(L"ReadOnlyGroupInfoHelpText");
}

void ChatInfoPage::Show()
{
	if (_model == nullptr)
	{
		return;
	}
	AppHost &host = AppHost::Current();
	Localizer &loc = host.Localizer();
	const sup::wire::Profile &profile = _model->Profile();
	const bool group = _model->IsGroup();
	Loading->Visibility = Shown(!_model->Loaded());
	GroupPart->Visibility = Shown(group);
	PersonPart->Visibility = Shown(!group);
	MembersHeader->Visibility = Shown(group);
	About->Text = Str(profile.about);
	About->Visibility = Shown(!profile.about.empty());

	// 2.16's "groups in common": its rows here as a menu, a tap opens the chat.
	WeakReference weak(this);
	Header->Show(*_model, [weak]()
	{
		ChatInfoPage^ self = weak.Resolve<ChatInfoPage>();
		if (self == nullptr || self->_model == nullptr)
		{
			return;
		}
		auto menu = ref new MenuFlyout();
		const std::vector<sup::data::ChatRow> &common = self->_model->CommonGroups();
		for (size_t i = 0; i < common.size(); ++i)
		{
			auto item = ref new MenuFlyoutItem();
			item->Text = Str(common[i].title);
			String^ jid = Str(common[i].jid);
			item->Click += ref new RoutedEventHandler([jid](Object^, RoutedEventArgs^) { App::ShowChat(jid); });
			menu->Items->Append(item);
		}
		if (menu->Items->Size > 0)
		{
			menu->ShowAt(self->Header);
		}
	});

	std::string title;
	if (group)
	{
		const sup::data::GroupInfo &g = _model->Group();
		title = !g.subject.empty() ? g.subject : sup::data::phoneTitle(_jid);
		Photo->SetPhoto(Str(g.avatarPath), Str(profile.photo), true);
		Subject->Text = Str(title);
		MembersCount->Text = loc.Format(L"NthOutOfTotal", ref new String(std::to_wstring(g.members.size()).c_str()),
			ref new String(std::to_wstring(kMaxMembers).c_str()));
		auto items = ref new Vector<Object^>();
		for (size_t i = 0; i < g.members.size(); ++i)
		{
			const sup::data::MemberRow &m = g.members[i];
			// 2.16: the address book's name, else the number with "~push name" in the corner.
			String^ name = m.me ? loc.Get(L"You") : Str(!m.bookName.empty() ? m.bookName : sup::data::phoneTitle(m.jid));
			String^ lower = !m.me && m.bookName.empty() && !m.notify.empty() ? Str("~" + m.notify) : L"";
			items->Append(ref new ContactItem(Str(m.jid), name, m.role > 0 ? loc.Get(L"GroupAdmin") : L"", lower));
		}
		Members->ItemsSource = items;
		Created->Text = profile.since > 0 ? loc.Format(L"TimeCreated", host.Format().LastSeen(profile.since)) : L"";
		ReadOnlyBar->Visibility = Shown(g.chatId != 0 && !g.member);
	}
	else
	{
		const sup::data::ContactInfo &c = _model->Contact();
		title = !c.name.empty() ? c.name : !c.notify.empty() ? c.notify : sup::data::phoneTitle(_jid);
		Photo->SetPhoto(Str(c.avatarPath), Str(profile.photo), false);
		Number->Text = Str(sup::data::phoneTitle(_jid));
		Members->ItemsSource = nullptr;
		Created->Text = L"";
		ReadOnlyBar->Visibility = Shown(false);
	}
	PageTitle->SmallTitle = loc.Upper(Str(title));
	ShowBar();
}

bool ChatInfoPage::WeAreAdmin() const
{
	const std::vector<sup::data::MemberRow> &members = _model->Group().members;
	for (size_t i = 0; i < members.size(); ++i)
	{
		if (members[i].me)
		{
			return members[i].role > 0;
		}
	}
	return false;
}

namespace
{
	void Tell(String^ text)
	{
		auto dialog = ref new Windows::UI::Popups::MessageDialog(text);
		concurrency::create_task(dialog->ShowAsync()).then([](concurrency::task<Windows::UI::Popups::IUICommand^> t)
		{
			try
			{
				t.get();
			}
			catch (Exception^)
			{
			}
		});
	}
}

void ChatInfoPage::Act(int action, const std::string &value, const std::string &member, String^ failKey, String^ name)
{
	std::vector<std::string> members;
	if (!member.empty())
	{
		members.push_back(member);
	}
	AppHost::Current().Client().GroupAction(_jid, action, value, members, [failKey, name](const sup::wire::Reply &reply)
	{
		if (!reply.ok())
		{
			Localizer &loc = AppHost::Current().Localizer();
			Tell(failKey != nullptr ? loc.Format(failKey, name != nullptr ? name : L"") : Str(reply.error));
		}
	});
}

// 2.16's GroupInfoPage bar for a group we are in: add; the subject, exit.
void ChatInfoPage::ShowBar()
{
	const bool group = _model != nullptr && _model->IsGroup();
	const bool member = group && _model->Group().chatId != 0 && _model->Group().member;
	Bar->Visibility = Shown(member);
	if (!member || Bar->PrimaryCommands->Size > 0)
	{
		return;
	}
	Localizer &loc = AppHost::Current().Localizer();
	WeakReference weak(this);
	auto add = ref new AppBarButton();
	auto icon = ref new BitmapIcon();
	icon->UriSource = ref new Uri(L"ms-appx:///Assets/Wa/add.png");
	add->Icon = icon;
	add->Label = loc.GetLower(L"GroupAddParticipantAppBarButton");
	add->Click += ref new RoutedEventHandler([weak](Object^, RoutedEventArgs^)
	{
		RecipientPickerPage::Start(L"GroupAddParticipant", false, [weak](String^ jid, String^ title)
		{
			ChatInfoPage^ self = weak.Resolve<ChatInfoPage>();
			auto frame = dynamic_cast<Windows::UI::Xaml::Controls::Frame^>(Window::Current->Content);
			if (frame != nullptr && frame->CanGoBack)
			{
				frame->GoBack();  // the picker goes; the info page shows the new member by Changed
			}
			if (self != nullptr)
			{
				self->Act(sup::wire::GroupAction::Add, std::string(), sup::data::utf8(jid->Data(), jid->Length()),
					L"GroupAddParticipantFailGeneric", title);
			}
		});
	});
	Bar->PrimaryCommands->Append(add);

	auto subject = ref new AppBarButton();
	subject->Label = loc.GetLower(L"GroupInfoSubjectFull");
	subject->Click += ref new RoutedEventHandler([weak](Object^, RoutedEventArgs^)
	{
		ChatInfoPage^ self = weak.Resolve<ChatInfoPage>();
		if (self == nullptr)
		{
			return;
		}
		Localizer &loc = AppHost::Current().Localizer();
		auto box = ref new TextBox();
		box->Text = self->Subject->Text;
		box->MaxLength = 100;
		auto dialog = ref new ContentDialog();
		dialog->Title = loc.Get(L"GroupInfoSubjectFull");
		dialog->Content = box;
		dialog->PrimaryButtonText = loc.Get(L"Done");
		dialog->SecondaryButtonText = loc.Get(L"Cancel");
		concurrency::create_task(dialog->ShowAsync()).then([weak, box](concurrency::task<ContentDialogResult> t)
		{
			try
			{
				ChatInfoPage^ self = weak.Resolve<ChatInfoPage>();
				if (t.get() == ContentDialogResult::Primary && self != nullptr && !box->Text->IsEmpty())
				{
					self->Act(sup::wire::GroupAction::Subject, sup::data::utf8(box->Text->Data(), box->Text->Length()),
						std::string(), nullptr, nullptr);
				}
			}
			catch (Exception^)
			{
			}
		}, concurrency::task_continuation_context::use_current());
	});
	Bar->SecondaryCommands->Append(subject);

	auto leave = ref new AppBarButton();
	leave->Label = loc.GetLower(L"LeaveGroup");
	leave->Click += ref new RoutedEventHandler([weak](Object^, RoutedEventArgs^)
	{
		ChatInfoPage^ self = weak.Resolve<ChatInfoPage>();
		if (self == nullptr)
		{
			return;
		}
		Localizer &loc = AppHost::Current().Localizer();
		auto dialog = ref new ContentDialog();
		auto body = ref new TextBlock();
		body->Text = loc.Format(L"ConfirmLeaveGroup", self->Subject->Text);
		body->TextWrapping = TextWrapping::Wrap;
		dialog->Content = body;
		dialog->PrimaryButtonText = loc.GetLower(L"LeaveGroup");
		dialog->SecondaryButtonText = loc.Get(L"Cancel");
		concurrency::create_task(dialog->ShowAsync()).then([weak](concurrency::task<ContentDialogResult> t)
		{
			try
			{
				ChatInfoPage^ self = weak.Resolve<ChatInfoPage>();
				if (t.get() == ContentDialogResult::Primary && self != nullptr)
				{
					self->Act(sup::wire::GroupAction::Leave, std::string(), std::string(), nullptr, nullptr);
				}
			}
			catch (Exception^)
			{
			}
		}, concurrency::task_continuation_context::use_current());
	});
	Bar->SecondaryCommands->Append(leave);
}


void ChatInfoPage::OnMessageClick(Object^ sender, RoutedEventArgs^ e)
{
	(void) sender;
	(void) e;
	App::ShowChat(Str(_jid));
}

// 2.16's GroupParticipantViewModel menu, the parts Sup can do: message them,
// their info. Ours has none.
void ChatInfoPage::OnMemberClick(Object^ sender, ItemClickEventArgs^ e)
{
	(void) sender;
	ContactItem^ item = dynamic_cast<ContactItem^>(e->ClickedItem);
	if (item == nullptr || item->Jid == Str(sup::data::bareJid(AppHost::Current().Client().CurrentState().me)))
	{
		return;
	}
	Localizer &loc = AppHost::Current().Localizer();
	String^ jid = item->Jid;
	auto menu = ref new MenuFlyout();
	auto message = ref new MenuFlyoutItem();
	message->Text = loc.Format(L"OpenSender", item->Name);
	message->Click += ref new RoutedEventHandler([jid](Object^, RoutedEventArgs^) { App::ShowChat(jid); });
	menu->Items->Append(message);
	auto info = ref new MenuFlyoutItem();
	info->Text = loc.Get(L"ViewContactDetails");
	WeakReference weak(this);
	info->Click += ref new RoutedEventHandler([weak, jid](Object^, RoutedEventArgs^)
	{
		ChatInfoPage^ self = weak.Resolve<ChatInfoPage>();
		if (self != nullptr && self->Frame != nullptr)
		{
			self->Frame->Navigate(ChatInfoPage::typeid, jid);
		}
	});
	menu->Items->Append(info);
	// An admin's: 2.16's make / dismiss admin and remove.
	if (_model != nullptr && _model->IsGroup() && _model->Group().member && WeAreAdmin())
	{
		const std::string member = sup::data::utf8(jid->Data(), jid->Length());
		String^ name = item->Name;
		const bool admin = !item->UpperRight->IsEmpty();
		auto role = ref new MenuFlyoutItem();
		role->Text = loc.Get(admin ? L"DismissGroupAdmin" : L"MakeGroupAdmin");
		role->Click += ref new RoutedEventHandler([weak, member, name, admin](Object^, RoutedEventArgs^)
		{
			if (ChatInfoPage^ self = weak.Resolve<ChatInfoPage>())
			{
				self->Act(admin ? sup::wire::GroupAction::Demote : sup::wire::GroupAction::Promote, std::string(), member,
					admin ? L"GroupDismissParticipantFail" : L"GroupPromoteParticipantFailGeneric", name);
			}
		});
		menu->Items->Append(role);
		auto remove = ref new MenuFlyoutItem();
		remove->Text = loc.Format(L"RemoveFromGroup", name);
		remove->Click += ref new RoutedEventHandler([weak, member, name](Object^, RoutedEventArgs^)
		{
			if (ChatInfoPage^ self = weak.Resolve<ChatInfoPage>())
			{
				self->Act(sup::wire::GroupAction::Remove, std::string(), member, L"GroupRemoveParticipantFailGeneric", name);
			}
		});
		menu->Items->Append(remove);
	}
	auto container = dynamic_cast<FrameworkElement^>(Members->ContainerFromItem(item));
	menu->ShowAt(container != nullptr ? container : static_cast<FrameworkElement^>(Members));
}

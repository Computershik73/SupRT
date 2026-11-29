//
// NewGroupPage.xaml.cpp
//

#include "pch.h"
#include "Pages\NewGroupPage.xaml.h"
#include "App.xaml.h"
#include "Controls\Motion.h"
#include "Data\phonematch.h"
#include "Data\utf.h"
#include "Services\AppHost.h"
#include "ViewModels\ContactGroups.h"
#include "ViewModels\ContactItem.h"

using namespace Sup::Pages;
using namespace Sup::Services;
using namespace Sup::ViewModels;

using namespace Platform;
using namespace Windows::Foundation;
using namespace Windows::Phone::UI::Input;
using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Controls;
using namespace Windows::UI::Xaml::Media::Animation;
using namespace Windows::UI::Xaml::Navigation;

namespace
{
	// The setup wizard's step change (SetupPage.xaml.cpp).
	const double kLeaveSeconds = 0.12;
	const double kLeaveShift = 40;
	const double kStepSeconds = 0.35;
	const double kStepShift = 60;

	std::string Utf8(String^ s)
	{
		return sup::data::utf8(s->Data(), s->Length());
	}

	std::string Trimmed(String^ s)
	{
		std::wstring w(s->Data(), s->Length());
		const size_t first = w.find_first_not_of(L" \t\r\n");
		if (first == std::wstring::npos)
		{
			return std::string();
		}
		w = w.substr(first, w.find_last_not_of(L" \t\r\n") - first + 1);
		return sup::data::utf8(w.c_str(), w.size());
	}

	Windows::UI::Xaml::Visibility Shown(bool on)
	{
		return on ? Windows::UI::Xaml::Visibility::Visible : Windows::UI::Xaml::Visibility::Collapsed;
	}
}

NewGroupPage::NewGroupPage()
	: _busy(false), _naming(false), _moving(false)
{
	InitializeComponent();
	NavigationCacheMode = Navigation::NavigationCacheMode::Disabled;
	AppHost &host = AppHost::Current();
	Localizer &loc = host.Localizer();
	PageTitle->LargeTitle = loc.GetLower(L"CreateGroupTitle");
	PickedLabel->Text = loc.GetLower(L"SupSelected");
	PeopleLabel->Text = loc.GetLower(L"SupPeopleHeader");
	SubjectLabel->Text = loc.GetLower(L"GroupInfoSubject");
	MembersLabel->Text = loc.GetLower(L"GroupInfoParticipants");
	// WhatsApp's people in letter groups (the main page's people tab), never ourselves.
	auto people = ref new Platform::Collections::Vector<Object^>();
	const std::string me = sup::data::bareJid(host.Client().CurrentState().me);
	auto all = host.Contacts().Items();
	for (unsigned i = 0; i < all->Size; ++i)
	{
		ContactItem^ person = dynamic_cast<ContactItem^>(all->GetAt(i));
		if (person != nullptr && Utf8(person->Jid) != me)
		{
			people->Append(person);
		}
	}
	auto source = ref new Windows::UI::Xaml::Data::CollectionViewSource();
	source->IsSourceGrouped = true;
	source->ItemsPath = ref new PropertyPath(L"Items");
	source->Source = ContactGroups::Group(people, [](Object^ item) { return safe_cast<ContactItem^>(item)->Name; });
	People->ItemsSource = source->View;
}

void NewGroupPage::OnNavigatedTo(NavigationEventArgs^ e)
{
	Page::OnNavigatedTo(e);
	WeakReference weak(this);
	_backToken = HardwareButtons::BackPressed += ref new EventHandler<BackPressedEventArgs^>([weak](Object^, BackPressedEventArgs^ args)
	{
		NewGroupPage^ self = weak.Resolve<NewGroupPage>();
		if (self != nullptr && self->Frame != nullptr && self->Frame->CanGoBack)
		{
			args->Handled = true;
			if (self->_naming && !self->_busy)
			{
				self->Step(false);  // back to the people, ticks kept
			}
			else if (!self->_moving)
			{
				self->Frame->GoBack();
			}
		}
	});
}

void NewGroupPage::OnNavigatedFrom(NavigationEventArgs^ e)
{
	Page::OnNavigatedFrom(e);
	HardwareButtons::BackPressed -= _backToken;
}

void NewGroupPage::OnChanged(Object^ sender, TextChangedEventArgs^ e)
{
	(void) sender;
	(void) e;
	UpdateCreate();
}

void NewGroupPage::OnSelectionChanged(Object^ sender, SelectionChangedEventArgs^ e)
{
	(void) sender;
	(void) e;
	ShowPicked();
	UpdateCreate();
}

void NewGroupPage::ShowPicked()
{
	auto picked = ref new Platform::Collections::Vector<Object^>();
	for (unsigned i = 0; i < People->SelectedItems->Size; ++i)
	{
		picked->Append(People->SelectedItems->GetAt(i));
	}
	PickedTiles->ItemsSource = picked;
	MemberTiles->ItemsSource = picked;
	PickedPart->Visibility = Shown(picked->Size > 0);
	PickedCount->Text = picked->Size.ToString();
	MembersCount->Text = picked->Size.ToString();
}

void NewGroupPage::OnTileClick(Object^ sender, ItemClickEventArgs^ e)
{
	(void) sender;
	unsigned at = 0;
	if (!_busy && People->SelectedItems->IndexOf(e->ClickedItem, &at))
	{
		People->SelectedItems->RemoveAt(at);  // SelectionChanged shows the tiles again
	}
}

void NewGroupPage::OnTilesSized(Object^ sender, SizeChangedEventArgs^ e)
{
	// Three squares a row as the main page's pinned (ChatListPanel::OnPinnedSizeChanged):
	// each one's own 9.6 to the right, the grid's 9.6 after the last.
	auto grid = safe_cast<GridView^>(sender);
	auto panel = dynamic_cast<ItemsWrapGrid^>(grid->ItemsPanelRoot);
	if (panel == nullptr || e->NewSize.Width <= 0)
	{
		return;
	}
	const double side = (e->NewSize.Width - 4 * 9.6) / 3;
	panel->ItemWidth = side + 9.6;
	panel->ItemHeight = side + 9.6;
}

void NewGroupPage::Step(bool naming)
{
	if (_moving || naming == _naming)
	{
		return;
	}
	_naming = naming;
	NextButton->Visibility = Shown(!naming);
	CreateButton->Visibility = Shown(naming);
	FrameworkElement^ from = naming ? safe_cast<FrameworkElement^>(People) : safe_cast<FrameworkElement^>(NameStep);
	FrameworkElement^ to = naming ? safe_cast<FrameworkElement^>(NameStep) : safe_cast<FrameworkElement^>(People);
	Focus(Windows::UI::Xaml::FocusState::Programmatic);  // the keyboard down, if up
	Leave(from, to, naming ? 1 : -1);
	UpdateCreate();
}

// The setup wizard's way (SetupPage::Leave, Enter): the old step slides away
// and fades, then the new one comes in from its side - not both at once.
void NewGroupPage::Leave(FrameworkElement^ from, FrameworkElement^ to, int direction)
{
	_moving = true;
	auto away = ref new Storyboard();
	Sup::Controls::Motion::AddFade(away, from, 1, 0, 0, kLeaveSeconds);
	Sup::Controls::Motion::AddSlideAway(away, from->RenderTransform, L"X", 0, -direction * kLeaveShift, 0, kLeaveSeconds);
	WeakReference weak(this);
	away->Completed += ref new EventHandler<Object^>([weak, from, to, direction](Object^ sender, Object^)
	{
		safe_cast<Storyboard^>(sender)->Stop();  // its own values back: opaque, in place
		from->Visibility = Windows::UI::Xaml::Visibility::Collapsed;
		to->Visibility = Windows::UI::Xaml::Visibility::Visible;
		auto in = ref new Storyboard();
		Sup::Controls::Motion::AddFade(in, to, 0, 1, 0, kStepSeconds / 2);
		Sup::Controls::Motion::AddSlide(in, to->RenderTransform, L"X", direction * kStepShift, 0, 0, kStepSeconds);
		in->Completed += ref new EventHandler<Object^>([weak](Object^ s, Object^)
		{
			safe_cast<Storyboard^>(s)->Stop();
			if (NewGroupPage^ self = weak.Resolve<NewGroupPage>())
			{
				self->_moving = false;
				if (self->_naming)
				{
					self->SubjectBox->Focus(Windows::UI::Xaml::FocusState::Programmatic);
				}
			}
		});
		Sup::Controls::Motion::Begin(in);
	});
	Sup::Controls::Motion::Begin(away);
}

void NewGroupPage::OnNextClick(Object^ sender, RoutedEventArgs^ e)
{
	(void) sender;
	(void) e;
	if (People->SelectedItems->Size > 0)
	{
		Step(true);
	}
}

void NewGroupPage::UpdateCreate()
{
	NextButton->IsEnabled = !_busy && People->SelectedItems->Size > 0;
	CreateButton->IsEnabled = !_busy && !Trimmed(SubjectBox->Text).empty() && People->SelectedItems->Size > 0;
}

void NewGroupPage::OnCreateClick(Object^ sender, RoutedEventArgs^ e)
{
	(void) sender;
	(void) e;
	const std::string subject = Trimmed(SubjectBox->Text);
	std::vector<std::string> members;
	for (unsigned i = 0; i < People->SelectedItems->Size; ++i)
	{
		ContactItem^ person = dynamic_cast<ContactItem^>(People->SelectedItems->GetAt(i));
		if (person != nullptr)
		{
			members.push_back(Utf8(person->Jid));
		}
	}
	if (subject.empty() || members.empty() || _busy)
	{
		return;
	}
	_busy = true;
	Busy->Visibility = Windows::UI::Xaml::Visibility::Visible;
	UpdateCreate();
	WeakReference weak(this);
	String^ shown = SubjectBox->Text;
	AppHost::Current().Client().CreateGroup(subject, members, [weak, shown](const sup::wire::Reply &reply)
	{
		NewGroupPage^ self = weak.Resolve<NewGroupPage>();
		if (reply.ok() && !reply.value.empty())
		{
			const std::wstring jid = sup::data::utf16(reply.value);
			App::ShowChat(ref new String(jid.c_str()));
			return;
		}
		if (self != nullptr)
		{
			self->_busy = false;
			self->Busy->Visibility = Windows::UI::Xaml::Visibility::Collapsed;
			self->UpdateCreate();
		}
		auto dialog = ref new Windows::UI::Popups::MessageDialog(AppHost::Current().Localizer().Format(L"GroupCreateFail", shown));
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
	});
}

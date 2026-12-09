//
// NewGroupPage.xaml.cpp
//

#include "pch.h"
#include "Pages\NewGroupPage.xaml.h"
#include "App.xaml.h"
#include "Controls\MainPageTitlePanel.h"
#include "Controls\Motion.h"
#include "Data\phonematch.h"
#include "Data\utf.h"
#include "Services\AppHost.h"
#include "Services\PickerContinuation.h"
#include "ViewModels\ContactGroups.h"
#include "ViewModels\ContactItem.h"
#include "Controls\Overlay.h"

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
	const double kPickedSeconds = 0.25;  // the pinned part's coming and going
	const double kStepShift = 60;

	// The icon CropPage made (SetPicture), and the page to show it on.
	std::string g_picture;
	WeakReference g_page;

	std::string Utf8(String^ s)
	{
		return sup::data::utf8(s->Data(), s->Length());
	}

	String^ Utf16(const std::string &s)
	{
		const std::wstring w = sup::data::utf16(s);
		return ref new String(w.c_str(), static_cast<unsigned>(w.size()));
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
	: _busy(false), _naming(false), _moving(false), _tileSide(0), _picked(ref new Platform::Collections::Vector<Object^>())
{
	InitializeComponent();
	NavigationCacheMode = Navigation::NavigationCacheMode::Required;  // the picker and CropPage come between
	TitleLine->SetNamed(false);  // the line alone, as on the main page
	TitleLine->SetRinged(false);
	_strip = ref new Sup::Controls::StepStrip();
	StepItem->Header = _strip->Panel();
	PickedTiles->ItemsSource = _picked;
	Members->ItemsSource = _picked;
	WeakReference weak(this);
	SizeChanged += ref new SizeChangedEventHandler([weak](Object^ sender, SizeChangedEventArgs^ e)
	{
		if (NewGroupPage^ self = weak.Resolve<NewGroupPage>())
		{
			self->OnSized(sender, e);
		}
	});
}

void NewGroupPage::OnTitleSized(Object^ sender, SizeChangedEventArgs^ e)
{
	(void) sender;
	// The line's room is the pivot's top margin, as MetroMainView's Title.
	Steps->Margin = Thickness(0, e->NewSize.Height, 0, 0);
}

void NewGroupPage::SetPicture(const std::string &path)
{
	g_picture = path;
	if (NewGroupPage^ page = g_page.Resolve<NewGroupPage>())
	{
		page->ShowPicture();
	}
}

void NewGroupPage::OnNavigatedTo(NavigationEventArgs^ e)
{
	Page::OnNavigatedTo(e);
	g_page = WeakReference(this);
	if (e->NavigationMode == NavigationMode::New)
	{
		Reset();  // a new group: the cached page starts over
	}
	ShowPicture();
	WeakReference weak(this);
	_backToken = HardwareButtons::BackPressed += ref new EventHandler<BackPressedEventArgs^>([weak](Object^, BackPressedEventArgs^ args)
	{
		if (Sup::Controls::Overlay::Any())
		{
			return;  // a layer is up (Controls/Overlay): its Back
		}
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

void NewGroupPage::Reset()
{
	AppHost &host = AppHost::Current();
	g_picture.clear();
	_busy = false;
	_naming = false;
	_moving = false;
	Busy->Visibility = Shown(false);
	SubjectBox->Text = L"";
	ShowTexts();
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
	People->ItemsSource = source->View;  // a new list: nothing ticked
	_picked->Clear();
	PickStep->Visibility = Shown(true);
	Members->Visibility = Shown(false);
	PreviousButton->Visibility = Shown(false);
	NextButton->Visibility = Shown(true);
	CreateButton->Visibility = Shown(false);
	ShowPicked();
	UpdateCreate();
}

void NewGroupPage::ShowTexts()
{
	Localizer &loc = AppHost::Current().Localizer();
	TitleLine->Status = loc.GetLower(L"CreateGroupTitle");
	PickedLabel->Text = loc.GetLower(L"SupSelected");
	PeopleLabel->Text = loc.GetLower(L"SupPeopleHeader");
	MembersLabel->Text = loc.GetLower(L"GroupInfoParticipants");
	ShowHeader();
}

// The strip at rest: the step's name, "group info" greyed after "pick people".
void NewGroupPage::ShowHeader()
{
	Localizer &loc = AppHost::Current().Localizer();
	std::vector<String^> names;
	if (!_naming)
	{
		names.push_back(loc.GetLower(L"SupGroupPickPeople"));
	}
	names.push_back(loc.GetLower(L"GroupInfo"));
	_strip->Show(names);
}

void NewGroupPage::ShowPicture()
{
	if (g_picture.empty())
	{
		Picture->Source = nullptr;
		return;
	}
	auto image = ref new Windows::UI::Xaml::Media::Imaging::BitmapImage();
	image->DecodePixelWidth = 240;
	image->UriSource = ref new Uri(Utf16(g_picture));
	Picture->Source = image;
}

void NewGroupPage::OnPictureClick(Object^ sender, RoutedEventArgs^ e)
{
	(void) sender;
	(void) e;
	if (!_busy)
	{
		PickerContinuation::Pick(L"", PickerContinuation::GroupPhoto);
	}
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
	// The kept vector changes item by item, so the tiles come and go with their motion.
	auto selected = People->SelectedItems;
	for (unsigned i = _picked->Size; i-- > 0;)
	{
		unsigned at = 0;
		if (!selected->IndexOf(_picked->GetAt(i), &at))
		{
			_picked->RemoveAt(i);
		}
	}
	for (unsigned i = 0; i < selected->Size; ++i)
	{
		unsigned at = 0;
		if (!_picked->IndexOf(selected->GetAt(i), &at))
		{
			_picked->Append(selected->GetAt(i));
		}
	}
	// "selected" and "people" only once one is ticked: shown, the list slides down
	// from under it (OnPickedSized); hidden, it goes and the list slides up.
	if (_picked->Size > 0)
	{
		if (_pickedBoard != nullptr)
		{
			_pickedBoard->Stop();  // going away: back as it was
			_pickedBoard = nullptr;
		}
		PickedPart->Visibility = Shown(true);
	}
	else if (PickedPart->Visibility == Windows::UI::Xaml::Visibility::Visible && _pickedBoard == nullptr)
	{
		auto board = ref new Storyboard();
		Sup::Controls::Motion::AddFade(board, PickedPart, 1, 0, 0, kPickedSeconds);
		Sup::Controls::Motion::AddSlide(board, People->RenderTransform, L"Y", 0, -PickedPart->ActualHeight, 0,
			kPickedSeconds);
		WeakReference weak(this);
		board->Completed += ref new EventHandler<Object^>([weak](Object^ sender, Object^)
		{
			NewGroupPage^ self = weak.Resolve<NewGroupPage>();
			if (self != nullptr && self->_pickedBoard == safe_cast<Storyboard^>(sender))  // not a bare sender: never equal
			{
				self->PickedPart->Visibility = Shown(false);  // the list goes up as the slide's end goes
				self->_pickedBoard->Stop();
				self->_pickedBoard = nullptr;
			}
		});
		_pickedBoard = board;
		Sup::Controls::Motion::Begin(board);
	}
	PickedCount->Text = _picked->Size.ToString();
	MembersCount->Text = _picked->Size.ToString();
}

// The pinned part's height changed (shown, a row of tiles more or less): the list
// under it slides from where it stood instead of jumping; shown, the part fades in.
void NewGroupPage::OnPickedSized(Object^ sender, SizeChangedEventArgs^ e)
{
	(void) sender;
	const double moved = e->NewSize.Height - e->PreviousSize.Height;
	if (moved == 0 || _pickedBoard != nullptr || PickedPart->Visibility != Windows::UI::Xaml::Visibility::Visible)
	{
		return;
	}
	auto board = ref new Storyboard();
	if (e->PreviousSize.Height == 0)
	{
		Sup::Controls::Motion::AddFade(board, PickedPart, 0, 1, 0, kPickedSeconds);
	}
	Sup::Controls::Motion::AddSlide(board, People->RenderTransform, L"Y", -moved, 0, 0, kPickedSeconds);
	board->Completed += ref new EventHandler<Object^>([](Object^ s, Object^)
	{
		safe_cast<Storyboard^>(s)->Stop();
	});
	Sup::Controls::Motion::Begin(board);
}

void NewGroupPage::OnTileClick(Object^ sender, ItemClickEventArgs^ e)
{
	(void) sender;
	unsigned at = 0;
	if (!_busy && People->SelectedItems->IndexOf(e->ClickedItem, &at))
	{
		People->SelectedItems->RemoveAt(at);  // SelectionChanged takes the tile off
	}
}

void NewGroupPage::OnSized(Object^ sender, SizeChangedEventArgs^ e)
{
	(void) sender;
	// Three squares a row as the main page's pinned: the list's 19.2 in, each tile's
	// own 9.6 to the right, the grid's 9.6 after the last.
	_tileSide = (e->NewSize.Width - 19.2 - 9.6 - 3 * 9.6) / 3;
	FitTiles();
}

void NewGroupPage::OnTilesPanelLoaded(Object^ sender, RoutedEventArgs^ e)
{
	(void) e;
	_tilesPanel = dynamic_cast<ItemsWrapGrid^>(sender);
	FitTiles();
}

void NewGroupPage::FitTiles()
{
	// Not from the grid's own size: hidden until one is ticked, it had none, and the tiles
	// were as wide as their names (the phone, 2026-11-29).
	if (_tilesPanel != nullptr && _tileSide > 0)
	{
		_tilesPanel->ItemWidth = _tileSide + 9.6;
		_tilesPanel->ItemHeight = _tileSide + 9.6;
	}
}

void NewGroupPage::Step(bool naming)
{
	if (_moving || naming == _naming)
	{
		return;
	}
	_naming = naming;
	PreviousButton->Visibility = Shown(naming);
	NextButton->Visibility = Shown(!naming);
	CreateButton->Visibility = Shown(naming);
	FrameworkElement^ from = naming ? safe_cast<FrameworkElement^>(PickStep) : safe_cast<FrameworkElement^>(Members);
	FrameworkElement^ to = naming ? safe_cast<FrameworkElement^>(Members) : safe_cast<FrameworkElement^>(PickStep);
	Focus(Windows::UI::Xaml::FocusState::Programmatic);  // the keyboard down, if up
	// The strip over the content's whole leave and enter, as the wizard's (SetupPage::MoveHeader).
	Localizer &loc = AppHost::Current().Localizer();
	std::vector<String^> both;
	both.push_back(loc.GetLower(L"SupGroupPickPeople"));
	both.push_back(loc.GetLower(L"GroupInfo"));
	std::vector<String^> rest(naming ? both.begin() + 1 : both.begin(), both.end());
	_strip->Move(both, naming ? 1 : -1, true, rest, kLeaveSeconds + kStepSeconds);
	Leave(from, to, naming ? 1 : -1);
	UpdateCreate();
}

// The setup wizard's way (SetupPage::Leave, Enter): the old step slides away and
// fades, then the new one comes in from its side and fades in; the strip moves
// by itself meanwhile (Step).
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
		NewGroupPage^ self = weak.Resolve<NewGroupPage>();
		if (self == nullptr)
		{
			return;
		}
		from->Visibility = Windows::UI::Xaml::Visibility::Collapsed;
		to->Visibility = Windows::UI::Xaml::Visibility::Visible;
		auto in = ref new Storyboard();
		Sup::Controls::Motion::AddFade(in, to, 0, 1, 0, kStepSeconds / 2);
		Sup::Controls::Motion::AddSlide(in, to->RenderTransform, L"X", direction * kStepShift, 0, 0, kStepSeconds);
		in->Completed += ref new EventHandler<Object^>([weak](Object^ s, Object^)
		{
			safe_cast<Storyboard^>(s)->Stop();
			if (NewGroupPage^ page = weak.Resolve<NewGroupPage>())
			{
				page->_moving = false;
				if (page->_naming && page->SubjectBox->Text->IsEmpty())
				{
					page->SubjectBox->Focus(Windows::UI::Xaml::FocusState::Programmatic);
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

void NewGroupPage::OnPreviousClick(Object^ sender, RoutedEventArgs^ e)
{
	(void) sender;
	(void) e;
	if (!_busy)
	{
		Step(false);
	}
}

void NewGroupPage::UpdateCreate()
{
	NextButton->IsEnabled = !_busy && People->SelectedItems->Size > 0;
	CreateButton->IsEnabled = !_busy && !Trimmed(SubjectBox->Text).empty() && People->SelectedItems->Size > 0;
	PreviousButton->IsEnabled = !_busy;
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
	Busy->Visibility = Shown(true);
	UpdateCreate();
	WeakReference weak(this);
	String^ shown = SubjectBox->Text;
	const std::string picture = g_picture;
	AppHost::Current().Client().CreateGroup(subject, members, [weak, shown, picture](const sup::wire::Reply &reply)
	{
		NewGroupPage^ self = weak.Resolve<NewGroupPage>();
		if (reply.ok() && !reply.value.empty())
		{
			if (!picture.empty())
			{
				// Its icon once it is (protocol 24); a refusal leaves the group without one.
				AppHost::Current().Client().GroupAction(reply.value, sup::wire::GroupAction::Picture, picture,
					std::vector<std::string>(), [](const sup::wire::Reply &) {});
			}
			g_picture.clear();
			App::ShowChat(Utf16(reply.value));
			return;
		}
		if (self != nullptr)
		{
			self->_busy = false;
			self->Busy->Visibility = Shown(false);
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

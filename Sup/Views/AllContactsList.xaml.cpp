//
// AllContactsList.xaml.cpp
//

#include "pch.h"
#include "Views\AllContactsList.xaml.h"
#include "Services\AppHost.h"
#include "ViewModels\ContactGroups.h"
#include "Views\JumpGrid.h"
#include "ViewModels\PhoneContacts.h"

#include <cmath>

using namespace Sup::Views;
using namespace Sup::Services;
using namespace Sup::ViewModels;

using namespace concurrency;
using namespace Platform;
using namespace Windows::Foundation;
using namespace Windows::Foundation::Collections;
using namespace Windows::Storage::Streams;
using namespace Windows::UI::Core;
using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Controls;
using namespace Windows::UI::Xaml::Data;
using namespace Windows::UI::Xaml::Media::Imaging;

namespace
{
	Windows::UI::Xaml::Visibility Shown(bool shown)
	{
		return shown ? Windows::UI::Xaml::Visibility::Visible : Windows::UI::Xaml::Visibility::Collapsed;
	}
}

AllContactsList::AllContactsList()
	: _answered(false), _languageSubscription(0), _loading(false), _decodeWidth(0), _attached(false)
{
	InitializeComponent();
	JumpGrid::Fit(Letters);
	People->ContainerContentChanging +=
		ref new TypedEventHandler<ListViewBase^, ContainerContentChangingEventArgs^>(this, &AllContactsList::OnRowChanging);
	WeakReference weak(this);
	Loaded += ref new RoutedEventHandler([weak](Object^, RoutedEventArgs^)
	{
		AllContactsList^ self = weak.Resolve<AllContactsList>();
		if (self == nullptr || self->_attached)
		{
			return;
		}
		self->_attached = true;
		self->_resumingToken = Application::Current->Resuming += ref new EventHandler<Object^>([weak](Object^, Object^)
		{
			AllContactsList^ list = weak.Resolve<AllContactsList>();
			if (list == nullptr)
			{
				return;
			}
			// Back from the background: the address book may have changed.
			list->Dispatcher->RunAsync(CoreDispatcherPriority::Normal, ref new DispatchedHandler([weak]()
			{
				AllContactsList^ again = weak.Resolve<AllContactsList>();
				if (again != nullptr && again->_gate.resumed(again->_onScreen && again->_onScreen()))
				{
					again->Load();
				}
			}));
		});
		self->_languageSubscription = AppHost::Current().Localizer().Subscribe([weak]()
		{
			// Another alphabet, another error text: the kept answer again.
			AllContactsList^ list = weak.Resolve<AllContactsList>();
			if (list != nullptr && list->_answered)
			{
				list->Show(list->_people, list->_error);
			}
		});
	});
	Unloaded += ref new RoutedEventHandler([weak](Object^, RoutedEventArgs^)
	{
		AllContactsList^ self = weak.Resolve<AllContactsList>();
		if (self != nullptr && self->_attached)
		{
			Application::Current->Resuming -= self->_resumingToken;
			AppHost::Current().Localizer().Unsubscribe(self->_languageSubscription);
			self->_languageSubscription = 0;
			self->_attached = false;
		}
	});
}

void AllContactsList::EnsureLoaded()
{
	if (_gate.shown())
	{
		Load();
	}
}

bool AllContactsList::HandleBack()
{
	if (Zoom->Visibility == Windows::UI::Xaml::Visibility::Visible && !Zoom->IsZoomedInViewActive)
	{
		Zoom->ToggleActiveView();
		return true;
	}
	return false;
}

void AllContactsList::Load()
{
	if (_loading)
	{
		return;
	}
	_loading = true;
	WeakReference weak(this);
	PhoneContacts::Load([weak](IVector<Object^>^ people, String^ error)
	{
		if (AllContactsList^ self = weak.Resolve<AllContactsList>())
		{
			self->_loading = false;
			self->_answered = true;
			self->_people = people;
			self->_error = error;
			self->Show(people, error);
		}
	});
}

void AllContactsList::Show(IVector<Object^>^ people, String^ error)
{
	Loading->Visibility = Windows::UI::Xaml::Visibility::Collapsed;
	const bool none = people != nullptr && people->Size == 0;
	Error->Visibility = Shown(people == nullptr || none);
	Zoom->Visibility = Shown(people != nullptr && !none);
	if (none)
	{
		// WhatsApp showed an empty list; a blank tab read as one still loading.
		Error->Text = AppHost::Current().Localizer().Get(L"SupMainNoPhoneContacts");
		return;
	}
	if (people == nullptr)
	{
		// ContactsPage.ExceptionReadingContacts: string.Format(ErrorReadingContacts, e.Message).
		std::wstring text = AppHost::Current().Localizer().Get(L"ErrorReadingContacts")->Data();
		const size_t at = text.find(L"{0}");
		if (at != std::wstring::npos)
		{
			text.replace(at, 3, error != nullptr ? error->Data() : L"");
		}
		Error->Text = ref new String(text.c_str());
		return;
	}
	auto source = safe_cast<CollectionViewSource^>(Resources->Lookup(L"Groups"));
	source->Source = ContactGroups::Group(people, [](Object^ item)
	{
		return safe_cast<PhoneContactItem^>(item)->Name;
	});
	Letters->ItemsSource = source->View->CollectionGroups;
}

void AllContactsList::OnRowChanging(ListViewBase^ sender, ContainerContentChangingEventArgs^ args)
{
	(void) sender;
	auto row = dynamic_cast<Grid^>(args->ItemContainer->ContentTemplateRoot);
	if (row == nullptr)
	{
		return;
	}
	auto picture = safe_cast<Image^>(safe_cast<Grid^>(row->Children->GetAt(0))->Children->GetAt(1));
	if (args->InRecycleQueue)
	{
		picture->Source = nullptr;
		picture->Tag = nullptr;
		return;
	}
	auto person = safe_cast<PhoneContactItem^>(args->Item);
	if (args->Phase == 0)
	{
		safe_cast<TextBlock^>(row->Children->GetAt(1))->Text = person->Name;
		picture->Source = nullptr;
		picture->Tag = person;
		if (person->Thumbnail != nullptr)
		{
			args->RegisterUpdateCallback(
				ref new TypedEventHandler<ListViewBase^, ContainerContentChangingEventArgs^>(this, &AllContactsList::OnRowChanging));
		}
		args->Handled = true;
		return;
	}
	// Phase 1: the contact's picture, at 49.6 DIP in the screen's pixels.
	if (_decodeWidth == 0)
	{
		const double scale = Windows::Graphics::Display::DisplayInformation::GetForCurrentView()->RawPixelsPerViewPixel;
		_decodeWidth = static_cast<int>(std::ceil(49.6 * scale));
	}
	const int width = _decodeWidth;
	create_task(person->Thumbnail->OpenReadAsync()).then([picture, person, width](IRandomAccessStreamWithContentType^ stream)
	{
		if (picture->Tag != person)
		{
			return create_task([]() {});  // the row shows someone else now
		}
		auto bitmap = ref new BitmapImage();
		bitmap->DecodePixelWidth = width;
		picture->Source = bitmap;
		return create_task(bitmap->SetSourceAsync(stream));
	}, task_continuation_context::use_current()).then([](task<void> t)
	{
		try
		{
			t.get();
		}
		catch (Exception^)
		{
			// No picture: the default stays under it.
		}
	});
	args->Handled = true;
}

//
// ChatMediaPage.xaml.cpp
//

#include "pch.h"
#include "Pages\ChatMediaPage.xaml.h"
#include "Controls\Messages\MessageMedia.h"
#include "Data\utf.h"
#include "Services\AppHost.h"
#include "Services\Forwarding.h"
#include "Services\MediaActions.h"

#include <algorithm>
#include <cstdlib>
#include <cwchar>

using namespace Sup::Pages;
using namespace Sup::Services;
using namespace Sup::ViewModels;

using namespace Platform;
using namespace Windows::Foundation;
using namespace Windows::Phone::UI::Input;
using namespace Windows::UI::ViewManagement;
using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Controls;
using namespace Windows::UI::Xaml::Data;
using namespace Windows::UI::Xaml::Input;
using namespace Windows::UI::Xaml::Media;
using namespace Windows::UI::Xaml::Navigation;

namespace
{
	String^ Str(const std::string &s)
	{
		const std::wstring w = sup::data::utf16(s);
		return ref new String(w.c_str(), static_cast<unsigned>(w.size()));
	}

	String^ Num(size_t n)
	{
		return ref new String(std::to_wstring(n).c_str());
	}

	Windows::UI::Xaml::Visibility Shown(bool on)
	{
		return on ? Windows::UI::Xaml::Visibility::Visible : Windows::UI::Xaml::Visibility::Collapsed;
	}

	// The screen's width in raw pixels.
	int ScreenPixels()
	{
		return static_cast<int>(Window::Current->Bounds.Width *
			Windows::Graphics::Display::DisplayInformation::GetForCurrentView()->RawPixelsPerViewPixel);
	}

	void SetStatusBar(bool shown)
	{
		StatusBar^ bar = StatusBar::GetForCurrentView();
		concurrency::create_task(shown ? bar->ShowAsync() : bar->HideAsync()).then([](concurrency::task<void> t)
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

ChatMediaPage::ChatMediaPage()
	: _currentId(0), _building(false), _modelSubscription(0), _thumbSubscription(0)
{
	InitializeComponent();
	NavigationCacheMode = Navigation::NavigationCacheMode::Disabled;
}

void ChatMediaPage::Show(String^ jid, int64_t msgId)
{
	auto frame = dynamic_cast<Windows::UI::Xaml::Controls::Frame^>(Window::Current->Content);
	if (frame != nullptr)
	{
		frame->Navigate(ChatMediaPage::typeid, jid + L"|" + msgId.ToString());
	}
}

void ChatMediaPage::OnNavigatedTo(NavigationEventArgs^ e)
{
	Page::OnNavigatedTo(e);
	String^ parameter = dynamic_cast<String^>(e->Parameter);
	const std::wstring p = parameter != nullptr ? std::wstring(parameter->Data(), parameter->Length()) : std::wstring();
	const size_t bar = p.rfind(L'|');
	if (bar != std::wstring::npos)
	{
		_jid = sup::data::utf8(p.c_str(), static_cast<unsigned>(bar));
		_currentId = _wtoi64(p.c_str() + bar + 1);
	}
	SetStatusBar(false);
	WeakReference weak(this);
	_backToken = HardwareButtons::BackPressed += ref new EventHandler<BackPressedEventArgs^>([weak](Object^, BackPressedEventArgs^ args)
	{
		ChatMediaPage^ self = weak.Resolve<ChatMediaPage>();
		if (self != nullptr && self->Frame != nullptr && self->Frame->CanGoBack)
		{
			args->Handled = true;
			self->Frame->GoBack();
		}
	});
	AppHost &host = AppHost::Current();
	// The core's preview for a page shown or next to it, as it comes (the
	// model hears it too, for the pages that come near later).
	_thumbSubscription = host.Client().SubscribeThumb([weak](int64_t id, const std::string &jpeg)
	{
		ChatMediaPage^ self = weak.Resolve<ChatMediaPage>();
		if (self == nullptr)
		{
			return;
		}
		const int at = self->Flip->SelectedIndex;
		for (size_t i = 0; i < self->_slots.size(); ++i)
		{
			MediaSlot &slot = self->_slots[i];
			if (slot.id == id && slot.asked < 1 && std::abs(static_cast<int>(i) - at) <= 1)
			{
				slot.asked = 1;
				Sup::Controls::DecodeJpeg(jpeg, ScreenPixels(), self->Shower(id, 1));
			}
		}
	});
	_model.reset(new MediaModel(host.Client(), host.Reader(), host.Format(), host.Localizer()));
	_modelSubscription = _model->Subscribe([weak]()
	{
		if (ChatMediaPage^ self = weak.Resolve<ChatMediaPage>())
		{
			self->Sync();
		}
	});
	_model->Open(_jid, true);
}

void ChatMediaPage::OnNavigatedFrom(NavigationEventArgs^ e)
{
	Page::OnNavigatedFrom(e);
	HardwareButtons::BackPressed -= _backToken;
	Listen(nullptr);
	AppHost::Current().Client().UnsubscribeThumb(_thumbSubscription);
	_thumbSubscription = 0;
	if (_model)
	{
		// Closed, not freed: this may run inside its own notification.
		_model->Unsubscribe(_modelSubscription);
		_model->Close();
	}
	// The pages we go back to do not all set the status bar themselves.
	SetStatusBar(true);
}

MediaItem^ ChatMediaPage::Current()
{
	return _model ? _model->Find(_currentId) : nullptr;
}

void ChatMediaPage::Sync()
{
	if (!_model->Loaded())
	{
		return;
	}
	auto items = _model->Items();
	bool same = items->Size == _slots.size();
	for (unsigned i = 0; same && i < items->Size; ++i)
	{
		same = safe_cast<MediaItem^>(items->GetAt(i))->Id() == _slots[i].id;
	}
	if (!same)
	{
		if (items->Size == 0)
		{
			// Nothing (left) to show. Later: the model is inside its notification.
			WeakReference weak(this);
			Dispatcher->RunAsync(Windows::UI::Core::CoreDispatcherPriority::Normal,
				ref new Windows::UI::Core::DispatchedHandler([weak]()
			{
				ChatMediaPage^ self = weak.Resolve<ChatMediaPage>();
				if (self != nullptr && self->Frame != nullptr && self->Frame->CanGoBack)
				{
					self->Frame->GoBack();
				}
			}));
			return;
		}
		// The one shown stays by its id; deleted - the one that took its place.
		// shortcut: a message older than the model's last 150 media opens at the
		// newest one; upgrade when readChatMedia can read around a message.
		int at = _model->IndexOf(_currentId);
		if (at < 0)
		{
			const int last = static_cast<int>(items->Size) - 1;
			at = Flip->SelectedIndex < 0 ? last : (std::min)(Flip->SelectedIndex, last);
		}
		_building = true;
		Flip->Items->Clear();
		_slots.clear();
		for (unsigned i = 0; i < items->Size; ++i)
		{
			MediaSlot slot;
			slot.id = safe_cast<MediaItem^>(items->GetAt(i))->Id();
			slot.asked = slot.shown = 0;
			slot.image = ref new Image();
			slot.image->Width = Flip->ActualWidth;
			slot.image->Height = Flip->ActualHeight;
			slot.scroll = ref new ScrollViewer();
			slot.scroll->ZoomMode = ZoomMode::Enabled;
			slot.scroll->MinZoomFactor = 1;
			slot.scroll->MaxZoomFactor = 4;
			slot.scroll->HorizontalScrollBarVisibility = ScrollBarVisibility::Hidden;
			slot.scroll->VerticalScrollBarVisibility = ScrollBarVisibility::Hidden;
			slot.scroll->Content = slot.image;
			auto page = ref new FlipViewItem();
			page->Content = slot.scroll;
			Flip->Items->Append(page);
			_slots.push_back(slot);
		}
		Flip->SelectedIndex = at;
		_building = false;
	}
	Select();
}

void ChatMediaPage::Select()
{
	const int at = Flip->SelectedIndex;
	if (_building || at < 0 || at >= static_cast<int>(_slots.size()))
	{
		return;
	}
	for (size_t i = 0; i < _slots.size(); ++i)
	{
		MediaSlot &slot = _slots[i];
		if (slot.id == _currentId && static_cast<int>(i) != at)
		{
			slot.scroll->ChangeView(nullptr, nullptr, 1.0f, true);  // left: unzoomed when one comes back
		}
		if (std::abs(static_cast<int>(i) - at) > 1 && slot.asked != 0)
		{
			slot.image->Source = nullptr;
			slot.asked = slot.shown = 0;
		}
	}
	_currentId = _slots[at].id;
	for (int i = (std::max)(0, at - 1); i <= at + 1 && i < static_cast<int>(_slots.size()); ++i)
	{
		Load(static_cast<size_t>(i), 1);
	}
	Load(static_cast<size_t>(at), 2);
	Listen(Current());
	ShowChrome();
}

std::function<void(ImageSource^)> ChatMediaPage::Shower(int64_t id, int level)
{
	WeakReference weak(this);
	return [weak, id, level](ImageSource^ image)
	{
		ChatMediaPage^ self = weak.Resolve<ChatMediaPage>();
		if (self == nullptr || image == nullptr)
		{
			return;
		}
		// A page dropped meanwhile asks for nothing (asked 0); a preview never replaces the file.
		for (size_t i = 0; i < self->_slots.size(); ++i)
		{
			MediaSlot &slot = self->_slots[i];
			if (slot.id == id && slot.asked >= level && slot.shown < level)
			{
				slot.image->Source = image;
				slot.shown = level;
			}
		}
	};
}

void ChatMediaPage::Load(size_t at, int level)
{
	MediaSlot &slot = _slots[at];
	MediaItem^ item = _model->Find(slot.id);
	if (item == nullptr)
	{
		return;
	}
	String^ file = !item->IsVideo && item->Downloaded() ? Sup::Controls::LocalUri(item->Row().path) : nullptr;
	if (file == nullptr)
	{
		level = 1;  // a video, or not on the phone: its preview is all there is
	}
	if (slot.asked >= level)
	{
		return;
	}
	const int width = ScreenPixels();
	if (level == 2)
	{
		Sup::Controls::DecodePicture(file, 2 * width, Shower(slot.id, 2));
	}
	else if (!item->Thumb().empty())
	{
		Sup::Controls::DecodeJpeg(item->Thumb(), width, Shower(slot.id, 1));
	}
	else if (file != nullptr)
	{
		// The core has no preview of a photo we sent (MediaCell's rule): its file, small.
		Sup::Controls::DecodePicture(file, width / 2, Shower(slot.id, 1));
	}
	else
	{
		_model->RequestThumb(item);  // the thumb subscription shows it
		return;
	}
	slot.asked = level;
}

void ChatMediaPage::Listen(MediaItem^ item)
{
	if (_listened == item)
	{
		return;
	}
	if (_listened != nullptr)
	{
		_listened->PropertyChanged -= _listenToken;
	}
	_listened = item;
	if (item == nullptr)
	{
		return;
	}
	WeakReference weak(this);
	_listenToken = item->PropertyChanged += ref new PropertyChangedEventHandler([weak](Object^, PropertyChangedEventArgs^ e)
	{
		ChatMediaPage^ self = weak.Resolve<ChatMediaPage>();
		if (self == nullptr)
		{
			return;
		}
		if (e->PropertyName->IsEmpty())
		{
			self->Select();  // its row changed: downloaded - the file now
		}
		else
		{
			self->ShowChrome();
		}
	});
}

void ChatMediaPage::ShowChrome()
{
	MediaItem^ item = Current();
	if (item == nullptr)
	{
		return;
	}
	AppHost &host = AppHost::Current();
	Localizer &loc = host.Localizer();
	const sup::data::MediaRow &row = item->Row();
	Index->Text = loc.Upper(loc.Format(L"NthOutOfTotal", Num(static_cast<size_t>(Flip->SelectedIndex) + 1), Num(_slots.size())));
	// A group's name, from the chat under this page (the viewer opens from it or from its info).
	const sup::data::ChatHeader &header = host.Messages().Header();
	const bool group = host.Messages().Jid() == _jid && header.kind == sup::data::ChatKind::Group;
	ChatName->Text = group ? loc.Upper(Str(header.title)) : L"";
	Caption->Text = Str(row.caption);
	Caption->Visibility = Shown(!row.caption.empty());
	Footer->Text = item->Footer;

	const bool moving = row.state == sup::data::MediaState::Loading || item->Progress >= 0;
	const bool here = item->Downloaded();
	Transfer->Visibility = Shown(moving && !here);
	Transfer->IsIndeterminate = item->Progress <= 0;
	Transfer->Value = item->Progress > 0 ? item->Progress * 100 : 0;
	const bool action = !here ? !moving : item->IsVideo;
	Action->Visibility = Shown(action);
	if (action)
	{
		ActionIcon->UriSource = ref new Uri(here ? L"ms-appx:///Assets/Wa/play.png" : L"ms-appx:///Assets/Wa/download.png");
	}
}

void ChatMediaPage::OnSelectionChanged(Object^ sender, SelectionChangedEventArgs^ e)
{
	(void) sender;
	(void) e;
	Select();
}

void ChatMediaPage::OnTapped(Object^ sender, TappedRoutedEventArgs^ e)
{
	(void) sender;
	(void) e;
	Overlay->Visibility = Shown(Overlay->Visibility != Windows::UI::Xaml::Visibility::Visible);
}

void ChatMediaPage::OnFlipSizeChanged(Object^ sender, SizeChangedEventArgs^ e)
{
	(void) sender;
	for (size_t i = 0; i < _slots.size(); ++i)
	{
		_slots[i].image->Width = e->NewSize.Width;
		_slots[i].image->Height = e->NewSize.Height;
	}
}

void ChatMediaPage::OnActionClick(Object^ sender, RoutedEventArgs^ e)
{
	(void) sender;
	(void) e;
	MediaItem^ item = Current();
	if (item == nullptr)
	{
		return;
	}
	if (item->Downloaded())
	{
		MediaActions::Open(item->Row());  // a video: the phone's player
	}
	else
	{
		_model->Download(item);
	}
}

void ChatMediaPage::OnMenuClick(Object^ sender, RoutedEventArgs^ e)
{
	(void) e;
	MediaItem^ item = Current();
	if (item == nullptr)
	{
		return;
	}
	Localizer &loc = AppHost::Current().Localizer();
	const sup::data::MediaRow row = item->Row();
	const bool here = item->Downloaded();
	auto menu = ref new MenuFlyout();
	auto add = [menu, &loc](const wchar_t *key, bool enabled, std::function<void()> run)
	{
		auto entry = ref new MenuFlyoutItem();
		entry->Text = loc.Get(ref new String(key));
		entry->IsEnabled = enabled;
		entry->Click += ref new RoutedEventHandler([run](Object^, RoutedEventArgs^) { run(); });
		menu->Items->Append(entry);
	};
	add(L"StarLower", false, []() {});  // 2.16's place for it; the core stars nothing yet
	add(L"Save", here, [row]()
	{
		MediaActions::Save(row, [](bool saved)
		{
			if (!saved)
			{
				try
				{
					(ref new Windows::UI::Popups::MessageDialog(
						AppHost::Current().Localizer().Get(L"CouldNotOpenMediaFile")))->ShowAsync();
				}
				catch (Exception^)
				{
					// Another dialog is up.
				}
			}
		});
	});
	add(L"Forward", here, [row]()
	{
		Forwarding::Start(std::vector<sup::data::MessageRow>(1, Forwarding::RowOf(row)));
	});
	add(L"ShareTitle", here, [row]() { MediaActions::Share(row); });
	add(L"Delete", true, [row]() { MediaActions::ConfirmDelete(row); });
	menu->ShowAt(safe_cast<FrameworkElement^>(sender));
}

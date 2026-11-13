//
// StatusPage.xaml.cpp
//

#include "pch.h"
#include "Pages\StatusPage.xaml.h"
#include "Pages\ChatMediaPage.xaml.h"
#include "Services\PickerContinuation.h"
#include "Controls\Messages\MessageMedia.h"
#include "Data\queries.h"
#include "Data\utf.h"
#include "Services\AppHost.h"
#include "Services\Format.h"
#include "Services\MediaActions.h"

#include <cmath>

using namespace Sup::Pages;
using namespace Sup::Services;

using namespace Platform;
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

	Windows::UI::Xaml::Media::Brush^ Resource(const wchar_t *key)
	{
		return safe_cast<Windows::UI::Xaml::Media::Brush^>(Application::Current->Resources->Lookup(ref new String(key)));
	}

	const int64_t kDayMs = 24LL * 60 * 60 * 1000;
}

StatusPage::StatusPage()
	: _job(sup::data::newJobToken()), _changedSubscription(0)
{
	InitializeComponent();
	NavigationCacheMode = Navigation::NavigationCacheMode::Disabled;
	PageTitle->LargeTitle = AppHost::Current().Localizer().GetLower(L"StatusV3Title");
}

void StatusPage::OnNavigatedTo(NavigationEventArgs^ e)
{
	Page::OnNavigatedTo(e);
	WeakReference weak(this);
	_backToken = HardwareButtons::BackPressed += ref new EventHandler<BackPressedEventArgs^>([weak](Object^, BackPressedEventArgs^ args)
	{
		StatusPage^ self = weak.Resolve<StatusPage>();
		if (self != nullptr && self->Frame != nullptr && self->Frame->CanGoBack)
		{
			args->Handled = true;
			self->Frame->GoBack();
		}
	});
	_changedSubscription = AppHost::Current().Client().SubscribeChanged([weak](int64_t, const std::vector<int64_t> &)
	{
		if (StatusPage^ self = weak.Resolve<StatusPage>())
		{
			self->Load();
		}
	});
	Load();
}

void StatusPage::OnNavigatedFrom(NavigationEventArgs^ e)
{
	Page::OnNavigatedFrom(e);
	HardwareButtons::BackPressed -= _backToken;
	AppHost::Current().Client().UnsubscribeChanged(_changedSubscription);
	_changedSubscription = 0;
	sup::data::cancelJob(_job);
}

void StatusPage::Load()
{
	sup::data::cancelJob(_job);
	_job = sup::data::newJobToken();
	const int64_t since = Format::NowMs() - kDayMs;
	WeakReference weak(this);
	AppHost::Current().Reader().run(_job, [weak, since](sqlite3 *db) -> std::function<void()>
	{
		std::vector<sup::data::StatusRow> rows;
		std::string error;
		if (!sup::data::readStatuses(db, since, &rows, &error))
		{
			OutputDebugStringA(("StatusPage: " + error + "\n").c_str());
			return std::function<void()>();
		}
		return [weak, rows]()
		{
			if (StatusPage^ self = weak.Resolve<StatusPage>())
			{
				self->Show(rows);
			}
		};
	}, []() {});
}

void StatusPage::Show(const std::vector<sup::data::StatusRow> &rows)
{
	AppHost &host = AppHost::Current();
	Localizer &loc = host.Localizer();
	Rows->Children->Clear();
	const double width = ActualWidth > 0 ? ActualWidth - 38.4 : 400;
	const double scale = Windows::Graphics::Display::DisplayInformation::GetForCurrentView()->RawPixelsPerViewPixel;
	for (size_t i = 0; i < rows.size(); ++i)
	{
		const sup::data::StatusRow &r = rows[i];
		auto row = ref new StackPanel();
		row->Margin = Thickness(0, 0, 0, 19.2);
		auto who = ref new TextBlock();
		who->Text = (r.senderJid.empty() ? loc.Get(L"You") : Str(r.senderName)) + L"  ·  " + host.Format().ChatTime(r.ts);
		who->FontFamily = safe_cast<Windows::UI::Xaml::Media::FontFamily^>(Application::Current->Resources->Lookup(L"WaLightTextFontFamily"));
		who->FontSize = 25.6;
		who->TextTrimming = TextTrimming::CharacterEllipsis;
		row->Children->Append(who);
		const bool picture = r.type == sup::data::MsgType::Image || r.type == sup::data::MsgType::Video;
		if (picture && r.mediaState == sup::data::MediaState::Done && !r.mediaPath.empty() && r.type == sup::data::MsgType::Image)
		{
			auto image = ref new Image();
			image->Stretch = Windows::UI::Xaml::Media::Stretch::Uniform;
			image->MaxHeight = width * 1.4;
			image->HorizontalAlignment = Windows::UI::Xaml::HorizontalAlignment::Left;
			image->Margin = Thickness(0, 4.8, 0, 4.8);
			row->Children->Append(image);
			const int64_t shown = r.msgId;
			image->Tapped += ref new Windows::UI::Xaml::Input::TappedEventHandler(
				[shown](Object^, Windows::UI::Xaml::Input::TappedRoutedEventArgs^)
			{
				ChatMediaPage::Show(L"status@broadcast", shown);
			});
			String^ uri = Sup::Controls::LocalUri(r.mediaPath);
			if (uri != nullptr)
			{
				Sup::Controls::DecodePicture(uri, static_cast<int>(std::ceil(width * scale)),
					[image](Windows::UI::Xaml::Media::ImageSource^ source) { image->Source = source; });
			}
		}
		else if (picture)
		{
			// Not here yet (or a video, which the phone's player shows): fetch it.
			auto get = ref new Button();
			get->Content = loc.GetLower(r.type == sup::data::MsgType::Video ? L"MediaVideo" : L"MediaImage");
			const int64_t id = r.msgId;
			const std::string path = r.mediaPath;
			const bool here = r.mediaState == sup::data::MediaState::Done && !path.empty();
			get->Click += ref new RoutedEventHandler([id, here, path](Object^, RoutedEventArgs^)
			{
				if (here)
				{
					sup::data::MediaRow media;
					media.id = id;
					media.path = path;
					media.type = sup::data::MsgType::Video;
					media.state = sup::data::MediaState::Done;
					Sup::Services::MediaActions::Open(media);
				}
				else
				{
					AppHost::Current().Client().DownloadMedia(id);
				}
			});
			row->Children->Append(get);
		}
		if (!r.text.empty())
		{
			auto text = ref new TextBlock();
			text->Text = Str(r.text);
			text->TextWrapping = TextWrapping::Wrap;
			text->FontFamily = safe_cast<Windows::UI::Xaml::Media::FontFamily^>(Application::Current->Resources->Lookup(L"WaTextFontFamily"));
			text->FontSize = picture ? 17.6 : 25.6;
			text->Foreground = picture ? Resource(L"WaSubtleBrush") : Resource(L"PhoneForegroundBrush");
			row->Children->Append(text);
		}
		Rows->Children->Append(row);
	}
}

void StatusPage::OnPhotoClick(Object^ sender, RoutedEventArgs^ e)
{
	(void) sender;
	(void) e;
	PickerContinuation::Pick(L"status@broadcast", PickerContinuation::Picture);
}

void StatusPage::OnPostClick(Object^ sender, RoutedEventArgs^ e)
{
	(void) sender;
	(void) e;
	Localizer &loc = AppHost::Current().Localizer();
	auto box = ref new TextBox();
	box->PlaceholderText = loc.Get(L"TypeAStatusTooltip");
	box->TextWrapping = TextWrapping::Wrap;
	box->AcceptsReturn = true;
	box->MaxLength = 700;
	auto dialog = ref new ContentDialog();
	dialog->Title = loc.Get(L"MyStatusV3Title");
	dialog->Content = box;
	dialog->PrimaryButtonText = loc.Get(L"Send");
	dialog->SecondaryButtonText = loc.Get(L"Cancel");
	concurrency::create_task(dialog->ShowAsync()).then([box](concurrency::task<ContentDialogResult> t)
	{
		try
		{
			if (t.get() != ContentDialogResult::Primary || box->Text->IsEmpty())
			{
				return;
			}
		}
		catch (Exception^)
		{
			return;
		}
		AppHost::Current().Client().PostStatus(sup::data::utf8(box->Text->Data(), box->Text->Length()),
			[](const sup::wire::Reply &reply)
		{
			if (!reply.ok())
			{
				auto failed = ref new Windows::UI::Popups::MessageDialog(Str(reply.error));
				concurrency::create_task(failed->ShowAsync()).then([](concurrency::task<Windows::UI::Popups::IUICommand^> shown)
				{
					try
					{
						shown.get();
					}
					catch (Exception^)
					{
					}
				});
			}
		});
	}, concurrency::task_continuation_context::use_current());
}

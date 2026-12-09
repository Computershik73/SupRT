//
// MessageMedia.cpp
//

#include "pch.h"
#include "Controls\Messages\MessageMedia.h"
#include "Data\mediabutton.h"
#include "Controls\MessageBubble.h"
#include "Data\utf.h"
#include "Pages\ChatMediaPage.xaml.h"
#include "Services\AppHost.h"

#include <cmath>

using namespace Sup::Controls;
using namespace Sup::ViewModels;
using namespace sup::data;

using namespace concurrency;
using namespace Platform;
using namespace Windows::Foundation;
using namespace Windows::Storage;
using namespace Windows::Storage::Streams;
using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Controls;
using namespace Windows::UI::Xaml::Media;
using namespace Windows::UI::Xaml::Media::Imaging;

namespace
{
	bool s_selecting = false;  // UI thread only
}

void Sup::Controls::SetBubblesSelecting(bool on)
{
	s_selecting = on;
}

Windows::UI::Xaml::Media::Brush^ Sup::Controls::SideText(ViewModels::MessageItem^ item)
{
	return safe_cast<Windows::UI::Xaml::Media::Brush^>(Windows::UI::Xaml::Application::Current->Resources->Lookup(
		item->FromMe ? L"WaWhiteBrush" : L"WaIncomingTextBrush"));
}

bool Sup::Controls::BubblesSelecting()
{
	return s_selecting;
}

double Sup::Controls::BubbleContentWidth()
{
	const double row = s_selecting ? Window::Current->Bounds.Width - kSelectShift : Window::Current->Bounds.Width - 2 * 19.2;
	return row * 0.75 - 2 * 9.6;
}

double Sup::Controls::TileWidth()
{
	const double row = s_selecting ? Window::Current->Bounds.Width - kSelectShift : Window::Current->Bounds.Width - 2 * 19.2;
	return (std::min)(240.0, row * 0.75);
}

Windows::UI::Xaml::Media::Brush^ Sup::Controls::SquareFill(ViewModels::MessageItem^ item)
{
	if (item->FromMe)
	{
		return ref new Windows::UI::Xaml::Media::SolidColorBrush(Windows::UI::ColorHelper::FromArgb(0x40, 0, 0, 0));
	}
	return safe_cast<Windows::UI::Xaml::Media::Brush^>(Application::Current->Resources->Lookup(L"PhoneAccentBrush"));
}

String^ Sup::Controls::MediaPath(const MessageRow &row)
{
	if (!MediaHere(row))
	{
		return nullptr;
	}
	return LocalUri(row.mediaPath);
}

String^ Sup::Controls::LocalUri(const std::string &corePath)
{
	if (corePath.empty())
	{
		return nullptr;
	}
	// ms-appdata:///local/...: the core's files are under LocalFolder.
	const std::wstring uri = utf16(localFileUri(Sup::Services::AppHost::Current().LocalFolder(), corePath));
	return uri.empty() ? nullptr : ref new String(uri.c_str(), static_cast<unsigned>(uri.size()));
}

namespace
{
	void DecodeStream(InMemoryRandomAccessStream^ stream, task<void> filled, int pixelWidth,
		std::function<void(ImageSource^)> done)
	{
		auto bitmap = ref new BitmapImage();
		bitmap->DecodePixelWidth = pixelWidth;
		filled.then([stream, bitmap]()
		{
			stream->Seek(0);
			return bitmap->SetSourceAsync(stream);
		}).then([bitmap, done](task<void> t)
		{
			try
			{
				t.get();
			}
			catch (Exception^)
			{
				done(nullptr);
				return;
			}
			done(bitmap);
		}, task_continuation_context::use_current());
	}
}

void Sup::Controls::DecodePicture(String^ uri, int pixelWidth, std::function<void(ImageSource^)> done)
{
	if (uri == nullptr)
	{
		done(nullptr);
		return;
	}
	auto stream = ref new InMemoryRandomAccessStream();
	task<void> filled = create_task(StorageFile::GetFileFromApplicationUriAsync(ref new Uri(uri))).then([](StorageFile^ f)
	{
		return FileIO::ReadBufferAsync(f);
	}).then([stream](IBuffer^ bytes)
	{
		return stream->WriteAsync(bytes);
	}).then([](unsigned) {});
	DecodeStream(stream, filled, pixelWidth, done);
}

void Sup::Controls::DecodeJpeg(const std::string &jpeg, int pixelWidth, std::function<void(ImageSource^)> done)
{
	if (jpeg.empty())
	{
		// The core had no preview (ThumbData comes empty then): the decoder
		// would answer WINCODEC_ERR_COMPONENTNOTFOUND, caught - and stopping a
		// debugger that breaks on what is thrown.
		done(nullptr);
		return;
	}
	auto stream = ref new InMemoryRandomAccessStream();
	auto writer = ref new DataWriter(stream);
	writer->WriteBytes(ArrayReference<unsigned char>(reinterpret_cast<unsigned char *>(const_cast<char *>(jpeg.data())),
		static_cast<unsigned>(jpeg.size())));
	task<void> filled = create_task(writer->StoreAsync()).then([writer](unsigned)
	{
		writer->DetachStream();
	});
	DecodeStream(stream, filled, pixelWidth, done);
}

bool Sup::Controls::MediaHere(const MessageRow &row)
{
	return sup::data::mediaHere(row);
}

bool Sup::Controls::MediaMoving(MessageItem^ item)
{
	const MessageRow &row = item->Row();
	return row.mediaState == MediaState::Loading || item->Progress >= 0;
}

MediaButton Sup::Controls::ShowMediaButton(Button^ button, MessageItem^ item)
{
	const MediaButton which = item != nullptr ? mediaButton(item->Row(), MediaMoving(item)) : MediaButton::None;
	button->Visibility = which != MediaButton::None ? Windows::UI::Xaml::Visibility::Visible
		: Windows::UI::Xaml::Visibility::Collapsed;
	if (which == MediaButton::None)
	{
		return which;
	}
	const Symbol symbol = which == MediaButton::Cancel ? Symbol::Cancel
		: which == MediaButton::Retry ? Symbol::Refresh
		: which == MediaButton::Play ? Symbol::Play : Symbol::Download;
	auto icon = dynamic_cast<SymbolIcon^>(button->Content);
	if (icon == nullptr)
	{
		icon = ref new SymbolIcon();
		button->Content = icon;
	}
	if (icon->Symbol != symbol)
	{
		icon->Symbol = symbol;
	}
	return which;
}

void Sup::Controls::ActMediaButton(MessageItem^ item, FrameworkElement^ from)
{
	if (item == nullptr || MessageBubble::JustSwiped())
	{
		return;
	}
	switch (mediaButton(item->Row(), MediaMoving(item)))
	{
	case MediaButton::Cancel:
		Sup::Services::AppHost::Current().Messages().CancelDownload(item);
		break;
	case MediaButton::Download:
	case MediaButton::Retry:
	case MediaButton::Play:
		OpenOrDownload(item, from);  // not here: downloads; here: opens
		break;
	default:
		break;
	}
}

void Sup::Controls::SwipeWithBubble(UIElement^ button)
{
	button->ManipulationMode = Windows::UI::Xaml::Input::ManipulationModes::TranslateX
		| Windows::UI::Xaml::Input::ManipulationModes::TranslateRailsX | Windows::UI::Xaml::Input::ManipulationModes::System;
}

void Sup::Controls::OpenOrDownload(MessageItem^ item, FrameworkElement^ from)
{
	if (MessageBubble::JustSwiped())
	{
		return;  // the end of a reply's swipe, not a tap
	}
	const MessageRow &row = item->Row();
	String^ uri = MediaPath(row);
	if (uri != nullptr)
	{
		if (row.type == MsgType::Image || row.type == MsgType::Video)
		{
			// Sup's viewer, over the chat's media (Pages/ChatMediaPage).
			const std::wstring jid = utf16(Sup::Services::AppHost::Current().Messages().Jid());
			Sup::Pages::ChatMediaPage::Morph(from);
			Sup::Pages::ChatMediaPage::Show(ref new String(jid.c_str()), row.id);
			return;
		}
		create_task(StorageFile::GetFileFromApplicationUriAsync(ref new Uri(uri))).then([](StorageFile^ file)
		{
			return Windows::System::Launcher::LaunchFileAsync(file);
		}).then([](task<bool> t)
		{
			try
			{
				t.get();  // false: no app on the phone opens this type
			}
			catch (Exception^)
			{
			}
		});
		return;
	}
	// Ours too: sent from the phone, the file is not on this one.
	if (row.hasMedia && !MediaMoving(item) && !(row.fromMe && row.status == MsgStatus::Pending))
	{
		// Offline, the core has nobody to ask and the tap answered nothing: say so
		// (and ask nothing - a download asked for is not asked for twice).
		Sup::Services::AppHost &host = Sup::Services::AppHost::Current();
		if (!host.Client().IsReady() || host.Client().CurrentState().conn != sup::wire::Conn::Open)
		{
			create_task((ref new Windows::UI::Popups::MessageDialog(host.Localizer().Get(L"NetworkErrorTryAgain")))->ShowAsync())
				.then([](task<Windows::UI::Popups::IUICommand^> t)
			{
				try
				{
					t.get();
				}
				catch (Exception^)
				{
				}
			});
			return;
		}
		host.Messages().Download(item);
	}
}

PictureLoader::PictureLoader(Image^ target)
	: _target(target), _generation(std::make_shared<unsigned>(0)), _id(0), _source(0)
{
}

void PictureLoader::Clear()
{
	++*_generation;
	_id = 0;
	_source = 0;
	_target->Source = nullptr;
}

bool PictureLoader::Load(MessageItem^ item, double width, bool fromFile)
{
	const MessageRow &row = item->Row();
	String^ file = fromFile ? MediaPath(row) : nullptr;
	const int source = file != nullptr ? 2 : !item->Thumb().empty() ? 1 : 0;
	if (item->Id() == _id && source == _source)
	{
		return source != 0;
	}
	if (item->Id() != _id)
	{
		_target->Source = nullptr;  // not the last message's picture meanwhile
	}
	++*_generation;
	_id = item->Id();
	_source = source;
	if (source == 0)
	{
		Sup::Services::AppHost::Current().Messages().RequestThumb(item);
		return false;
	}
	auto bitmap = ref new BitmapImage();
	const double scale = Windows::Graphics::Display::DisplayInformation::GetForCurrentView()->RawPixelsPerViewPixel;
	bitmap->DecodePixelWidth = static_cast<int>(std::ceil(width * scale));
	auto stream = ref new InMemoryRandomAccessStream();
	task<void> filled;
	if (source == 2)
	{
		// The file read into memory first: a BitmapImage given the file's URI keeps
		// it open, and the phone's apps then cannot open it (Launcher: a sharing
		// violation, seen on the emulator).
		filled = create_task(StorageFile::GetFileFromApplicationUriAsync(ref new Uri(file))).then([](StorageFile^ f)
		{
			return FileIO::ReadBufferAsync(f);
		}).then([stream](IBuffer^ bytes)
		{
			return stream->WriteAsync(bytes);
		}).then([](unsigned) {});
	}
	else
	{
		// The preview's bytes.
		const std::string &jpeg = item->Thumb();
		auto writer = ref new DataWriter(stream);
		writer->WriteBytes(ArrayReference<unsigned char>(reinterpret_cast<unsigned char *>(const_cast<char *>(jpeg.data())),
			static_cast<unsigned>(jpeg.size())));
		filled = create_task(writer->StoreAsync()).then([writer](unsigned)
		{
			writer->DetachStream();
		});
	}
	std::shared_ptr<unsigned> generation = _generation;
	const unsigned mine = *generation;
	WeakReference target(_target);
	filled.then([stream, bitmap, generation, mine]()
	{
		if (*generation != mine)
		{
			cancel_current_task();  // another message's picture is wanted now
		}
		stream->Seek(0);
		return bitmap->SetSourceAsync(stream);  // decoded off the UI thread
	}).then([generation, mine, target, bitmap](task<void> t)
	{
		try
		{
			t.get();
		}
		catch (Exception^)
		{
			return;  // gone, or not a picture WinRT decodes
		}
		catch (const task_canceled &)
		{
			return;
		}
		Image^ image = target.Resolve<Image>();
		if (image != nullptr && *generation == mine)
		{
			image->Source = bitmap;
		}
	});
	return true;
}

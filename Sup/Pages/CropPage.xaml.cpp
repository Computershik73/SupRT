//
// CropPage.xaml.cpp
//

#include "pch.h"
#include "Pages\CropPage.xaml.h"
#include "Pages\NewGroupPage.xaml.h"
#include "Controls\Messages\MessageMedia.h"
#include "Data\utf.h"
#include "Services\AppHost.h"
#include "Services\Format.h"
#include "wire\protocol.h"
#include "sup_core.h"
#include "Controls\Overlay.h"

using namespace Sup::Pages;
using namespace Sup::Services;

using namespace concurrency;
using namespace Platform;
using namespace Windows::Foundation;
using namespace Windows::Graphics::Imaging;
using namespace Windows::Phone::UI::Input;
using namespace Windows::Storage;
using namespace Windows::Storage::Streams;
using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Controls;
using namespace Windows::UI::Xaml::Media;
using namespace Windows::UI::Xaml::Media::Imaging;
using namespace Windows::UI::Xaml::Navigation;

CropPage::CropPage()
	: _group(false)
{
	InitializeComponent();
	NavigationCacheMode = Navigation::NavigationCacheMode::Disabled;
	DoneButton->IsEnabled = false;  // until there is a picture
}

void CropPage::OnNavigatedTo(NavigationEventArgs^ e)
{
	Page::OnNavigatedTo(e);
	WeakReference weak(this);
	_backToken = HardwareButtons::BackPressed += ref new EventHandler<BackPressedEventArgs^>([weak](Object^, BackPressedEventArgs^ args)
	{
		if (Sup::Controls::Overlay::Any())
		{
			return;  // a layer is up (Controls/Overlay): its Back
		}
		CropPage^ self = weak.Resolve<CropPage>();
		if (self != nullptr && self->Frame != nullptr && self->Frame->CanGoBack)
		{
			args->Handled = true;
			self->Frame->GoBack();
		}
	});
	const double side = Window::Current->Bounds.Width;
	Crop->Width = side;
	Crop->Height = side;
	SquareRow->Height = GridLength(side);
	String^ parameter = dynamic_cast<String^>(e->Parameter);
	std::wstring file = parameter != nullptr ? std::wstring(parameter->Data(), parameter->Length()) : std::wstring();
	const size_t bar = file.find(L'|');
	if (bar != std::wstring::npos)
	{
		_jid = sup::data::utf8(file.c_str(), static_cast<unsigned>(bar));
		file = file.substr(bar + 1);
		if (_jid == "@group")
		{
			_group = true;  // not a chat's sticker: a new group's icon
			_jid.clear();
		}
	}
	String^ uri = Sup::Controls::LocalUri(sup::data::utf8(file.c_str(), static_cast<unsigned>(file.size())));
	if (uri == nullptr)
	{
		return;
	}
	const int pixels = static_cast<int>(2 * side * Windows::Graphics::Display::DisplayInformation::GetForCurrentView()->RawPixelsPerViewPixel);
	Sup::Controls::DecodePicture(uri, pixels, [weak, side](ImageSource^ image)
	{
		CropPage^ self = weak.Resolve<CropPage>();
		BitmapSource^ bitmap = dynamic_cast<BitmapSource^>(image);
		if (self == nullptr || bitmap == nullptr || bitmap->PixelWidth <= 0 || bitmap->PixelHeight <= 0)
		{
			return;
		}
		// Its short side fills the square; the long one scrolls, centred to begin with.
		const double scale = side / (std::min)(bitmap->PixelWidth, bitmap->PixelHeight);
		self->Picture->Width = bitmap->PixelWidth * scale;
		self->Picture->Height = bitmap->PixelHeight * scale;
		self->Picture->Source = image;
		self->Copy->Width = self->Picture->Width;
		self->Copy->Height = self->Picture->Height;
		self->Copy->Source = image;
		self->Crop->UpdateLayout();
		const double x = (self->Picture->Width - side) / 2, y = (self->Picture->Height - side) / 2;
		self->Crop->ChangeView(x, y, nullptr, true);
		self->Follow(x, y, 1);
		self->DoneButton->IsEnabled = true;
	});
}

void CropPage::OnNavigatedFrom(NavigationEventArgs^ e)
{
	Page::OnNavigatedFrom(e);
	HardwareButtons::BackPressed -= _backToken;
}

void CropPage::Follow(double x, double y, double zoom)
{
	// The square's top in the canvas: the band above it.
	const double top = (Stage->ActualHeight - Crop->Height) / 2;
	CopyMove->ScaleX = zoom;
	CopyMove->ScaleY = zoom;
	CopyMove->TranslateX = -x;
	CopyMove->TranslateY = top - y;
}

void CropPage::OnStageSized(Object^ sender, SizeChangedEventArgs^ e)
{
	(void) sender;
	(void) e;
	Follow(Crop->HorizontalOffset, Crop->VerticalOffset, Crop->ZoomFactor);
}

void CropPage::OnViewChanging(Object^ sender, ScrollViewerViewChangingEventArgs^ e)
{
	(void) sender;
	Thirds->Opacity = 1;
	Follow(e->NextView->HorizontalOffset, e->NextView->VerticalOffset, e->NextView->ZoomFactor);
}

void CropPage::OnViewChanged(Object^ sender, ScrollViewerViewChangedEventArgs^ e)
{
	(void) sender;
	if (!e->IsIntermediate)
	{
		Thirds->Opacity = 0;
		Follow(Crop->HorizontalOffset, Crop->VerticalOffset, Crop->ZoomFactor);
	}
}

void CropPage::OnCancelClick(Object^ sender, RoutedEventArgs^ e)
{
	(void) sender;
	(void) e;
	if (Frame != nullptr && Frame->CanGoBack)
	{
		Frame->GoBack();
	}
}

void CropPage::OnDoneClick(Object^ sender, RoutedEventArgs^ e)
{
	(void) sender;
	(void) e;
	DoneButton->IsEnabled = false;  // once
	auto shot = ref new RenderTargetBitmap();
	auto pixels = std::make_shared<IBuffer^>();
	auto file = std::make_shared<StorageFile^>();
	auto stream = std::make_shared<IRandomAccessStream^>();
	auto encoder = std::make_shared<BitmapEncoder^>();
	WeakReference weak(this);
	const std::string jid = _jid;
	const bool sticker = !jid.empty();
	const bool group = _group;
	create_task(sticker ? shot->RenderAsync(Crop, 512, 512) : shot->RenderAsync(Crop)).then([shot]()
	{
		return shot->GetPixelsAsync();
	}).then([pixels](IBuffer^ buffer)
	{
		*pixels = buffer;
		return ApplicationData::Current->LocalFolder->CreateFolderAsync(L"sup", CreationCollisionOption::OpenIfExists);
	}).then([](StorageFolder^ sup)
	{
		return sup->CreateFolderAsync(L"outbox", CreationCollisionOption::OpenIfExists);
	}).then([sticker](StorageFolder^ outbox)
	{
		return outbox->CreateFileAsync(Format::NowMs().ToString() + (sticker ? L"-sticker.png" : L"-profile.jpg"),
			CreationCollisionOption::GenerateUniqueName);
	}).then([file](StorageFile^ created)
	{
		*file = created;
		return created->OpenAsync(FileAccessMode::ReadWrite);
	}).then([stream, sticker](IRandomAccessStream^ opened)
	{
		*stream = opened;
		return BitmapEncoder::CreateAsync(sticker ? BitmapEncoder::PngEncoderId : BitmapEncoder::JpegEncoderId, opened);
	}).then([shot, pixels, encoder](BitmapEncoder^ made)
	{
		*encoder = made;
		auto reader = DataReader::FromBuffer(*pixels);
		auto bytes = ref new Array<unsigned char>((*pixels)->Length);
		reader->ReadBytes(bytes);
		made->SetPixelData(BitmapPixelFormat::Bgra8, BitmapAlphaMode::Ignore, static_cast<unsigned>(shot->PixelWidth),
			static_cast<unsigned>(shot->PixelHeight), 96, 96, bytes);
		return made->FlushAsync();
	}).then([file, stream]()
	{
		delete *stream;  // closed: the core opens the file next
		String^ path = (*file)->Path;
		return std::wstring(path->Data(), path->Length());
	}).then([sticker](std::wstring made)
	{
		if (sticker)
		{
			// WhatsApp's stickers are WebP, which WinRT 8.1 cannot write: the core's libwebp.
			const std::wstring webp = made.substr(0, made.size() - 4) + L".webp";
			if (sup_image_png_to_webp(made.c_str(), webp.c_str()) != SUP_OK)
			{
				throw ref new FailureException();
			}
			DeleteFileW(made.c_str());
			made = webp;
		}
		return sup::data::utf8(made.c_str(), static_cast<unsigned>(made.size()));
	}, task_continuation_context::use_arbitrary()).then([weak, jid, group](task<std::string> t)
	{
		CropPage^ self = weak.Resolve<CropPage>();
		try
		{
			const std::string path = t.get();
			if (group)
			{
				NewGroupPage::SetPicture(path);  // sent once the group is made
			}
			else if (jid.empty())
			{
				AppHost::Current().Client().UpdateProfile(sup::wire::UpdateProfile::Photo, path);
			}
			else
			{
				AppHost::Current().Client().SendMedia(jid, path, static_cast<int>(sup::data::MsgType::Sticker), std::string());
			}
		}
		catch (Exception^)
		{
			if (self != nullptr)
			{
				self->DoneButton->IsEnabled = true;  // nothing sent: again, or Back
			}
			return;
		}
		if (self != nullptr && self->Frame != nullptr && self->Frame->CanGoBack)
		{
			self->Frame->GoBack();
		}
	}, task_continuation_context::use_current());
}

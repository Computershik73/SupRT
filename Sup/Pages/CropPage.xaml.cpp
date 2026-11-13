//
// CropPage.xaml.cpp
//

#include "pch.h"
#include "Pages\CropPage.xaml.h"
#include "Controls\Messages\MessageMedia.h"
#include "Data\utf.h"
#include "Services\AppHost.h"
#include "Services\Format.h"
#include "wire\protocol.h"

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
using namespace Windows::UI::Xaml::Media;
using namespace Windows::UI::Xaml::Media::Imaging;
using namespace Windows::UI::Xaml::Navigation;

CropPage::CropPage()
{
	InitializeComponent();
	NavigationCacheMode = Navigation::NavigationCacheMode::Disabled;
	PageTitle->LargeTitle = AppHost::Current().Localizer().GetLower(L"CropPicture");
	DoneButton->IsEnabled = false;  // until there is a picture
}

void CropPage::OnNavigatedTo(NavigationEventArgs^ e)
{
	Page::OnNavigatedTo(e);
	WeakReference weak(this);
	_backToken = HardwareButtons::BackPressed += ref new EventHandler<BackPressedEventArgs^>([weak](Object^, BackPressedEventArgs^ args)
	{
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
	String^ path = dynamic_cast<String^>(e->Parameter);
	String^ uri = path != nullptr ? Sup::Controls::LocalUri(sup::data::utf8(path->Data(), path->Length())) : nullptr;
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
		self->Crop->UpdateLayout();
		self->Crop->ChangeView((self->Picture->Width - side) / 2, (self->Picture->Height - side) / 2, nullptr, true);
		self->DoneButton->IsEnabled = true;
	});
}

void CropPage::OnNavigatedFrom(NavigationEventArgs^ e)
{
	Page::OnNavigatedFrom(e);
	HardwareButtons::BackPressed -= _backToken;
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
	create_task(shot->RenderAsync(Crop)).then([shot]()
	{
		return shot->GetPixelsAsync();
	}).then([pixels](IBuffer^ buffer)
	{
		*pixels = buffer;
		return ApplicationData::Current->LocalFolder->CreateFolderAsync(L"sup", CreationCollisionOption::OpenIfExists);
	}).then([](StorageFolder^ sup)
	{
		return sup->CreateFolderAsync(L"outbox", CreationCollisionOption::OpenIfExists);
	}).then([](StorageFolder^ outbox)
	{
		return outbox->CreateFileAsync(Format::NowMs().ToString() + L"-profile.jpg", CreationCollisionOption::GenerateUniqueName);
	}).then([file](StorageFile^ created)
	{
		*file = created;
		return created->OpenAsync(FileAccessMode::ReadWrite);
	}).then([stream](IRandomAccessStream^ opened)
	{
		*stream = opened;
		return BitmapEncoder::CreateAsync(BitmapEncoder::JpegEncoderId, opened);
	}).then([shot, pixels, encoder](BitmapEncoder^ made)
	{
		*encoder = made;
		auto reader = DataReader::FromBuffer(*pixels);
		auto bytes = ref new Array<unsigned char>((*pixels)->Length);
		reader->ReadBytes(bytes);
		made->SetPixelData(BitmapPixelFormat::Bgra8, BitmapAlphaMode::Ignore, static_cast<unsigned>(shot->PixelWidth),
			static_cast<unsigned>(shot->PixelHeight), 96, 96, bytes);
		return made->FlushAsync();
	}).then([weak, file, stream](task<void> t)
	{
		CropPage^ self = weak.Resolve<CropPage>();
		try
		{
			t.get();
			delete *stream;  // closed: the core opens the file next
			String^ path = (*file)->Path;
			AppHost::Current().Client().UpdateProfile(sup::wire::UpdateProfile::Photo,
				sup::data::utf8(path->Data(), path->Length()));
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

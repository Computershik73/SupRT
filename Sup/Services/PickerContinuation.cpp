//
// PickerContinuation.cpp
//

#include "pch.h"
#include "Services\PickerContinuation.h"
#include "Pages\CropPage.xaml.h"
#include "Data\rows.h"
#include "Data\utf.h"
#include "Services\AppHost.h"
#include "Services\Format.h"

#include <algorithm>
#include <cwctype>
#include <memory>
#include <string>

using namespace Sup::Services;

using namespace concurrency;
using namespace Platform;
using namespace Windows::ApplicationModel::Activation;
using namespace Windows::Foundation::Collections;
using namespace Windows::Graphics::Imaging;
using namespace Windows::Storage;
using namespace Windows::Storage::Pickers;

namespace
{
	std::wstring Lower(String^ s)
	{
		std::wstring out(s->Data(), s->Length());
		for (size_t i = 0; i < out.size(); ++i)
		{
			out[i] = static_cast<wchar_t>(std::towlower(out[i]));
		}
		return out;
	}

	// MsgType for the file: by the tile, and for the album's by its extension.
	int TypeOf(int kind, String^ name)
	{
		if (kind == PickerContinuation::Document)
		{
			return static_cast<int>(sup::data::MsgType::Document);
		}
		if (kind == PickerContinuation::Audio)
		{
			return static_cast<int>(sup::data::MsgType::Audio);
		}
		const std::wstring n = Lower(name);
		const size_t dot = n.rfind(L'.');
		const std::wstring ext = dot == std::wstring::npos ? std::wstring() : n.substr(dot);
		const bool video = ext == L".mp4" || ext == L".3gp" || ext == L".mov" || ext == L".wmv";
		return static_cast<int>(video ? sup::data::MsgType::Video : sup::data::MsgType::Image);
	}

	// A Lumia 1020 (and other PureView Lumias in Lumia Camera) keeps a 5 MP photo for
	// the gallery, which is what the picker offers, and the full one beside it as
	// "<name>__highres.jpg": that one is sent when it is there (SupRT PR #4 of
	// T0biasCZe) - but not over GPRS or EDGE, where its 10 MB take 5-10 minutes and a
	// dropped connection starts them again: the 5 MP one goes. Only the camera's own
	// "WP_" files are tried: a missing file is an exception here (8.1 has no TryGetItemAsync).
	// The core sends it as it is, not made smaller.
	task<StorageFile^> FullResolution(StorageFile^ picked)
	{
		const std::wstring path(picked->Path->Data(), picked->Path->Length());
		const std::wstring name = Lower(picked->Name);
		const size_t dot = path.rfind(L'.');
		const size_t slash = path.rfind(L'\\');
		if (name.compare(0, 3, L"wp_") != 0 || name.find(L"__highres") != std::wstring::npos ||
			dot == std::wstring::npos || (slash != std::wstring::npos && dot < slash) ||
			NetworkMonitor::IsSlowMobile())
		{
			return task_from_result(picked);
		}
		const std::wstring full = path.substr(0, dot) + L"__highres" + path.substr(dot);
		return create_task(StorageFile::GetFileFromPathAsync(ref new String(full.c_str())))
			.then([picked](task<StorageFile^> t) -> StorageFile^
		{
			try
			{
				return t.get();
			}
			catch (Exception^)
			{
				return picked;
			}
		});
	}

	const unsigned kLongSide = 1600;  // WhatsApp's own for a photo

	// EXIF's orientation (1-8) as the decoder's own flip and turn - flip first,
	// then the turn clockwise, as BitmapTransform applies them.
	void Orient(BitmapTransform^ t, unsigned orientation)
	{
		switch (orientation)
		{
		case 2: t->Flip = BitmapFlip::Horizontal; break;
		case 3: t->Rotation = BitmapRotation::Clockwise180Degrees; break;
		case 4: t->Flip = BitmapFlip::Vertical; break;
		case 5: t->Flip = BitmapFlip::Horizontal; t->Rotation = BitmapRotation::Clockwise270Degrees; break;
		case 6: t->Rotation = BitmapRotation::Clockwise90Degrees; break;
		case 7: t->Flip = BitmapFlip::Horizontal; t->Rotation = BitmapRotation::Clockwise90Degrees; break;
		case 8: t->Rotation = BitmapRotation::Clockwise270Degrees; break;
		default: break;
		}
	}

	// A JPEG made anew into outbox as "name": at most kLongSide on its long side,
	// quality 0.8, and no metadata at all - not the place it was taken (GPS),
	// nor the camera's. So EXIF's turn is put into the pixels (the decoder's
	// transform: scale, flip, turn, all of the stored pixels). Not a JPEG: copied
	// as it is.
	task<StorageFile^> Shrink(StorageFile^ picked, StorageFolder^ outbox, String^ name)
	{
		const std::wstring lower = Lower(picked->Name);
		const size_t dot = lower.rfind(L'.');
		const std::wstring ext = dot == std::wstring::npos ? std::wstring() : lower.substr(dot);
		if (ext != L".jpg" && ext != L".jpeg")
		{
			return create_task(picked->CopyAsync(outbox, name, NameCollisionOption::GenerateUniqueName));
		}
		struct Work
		{
			BitmapDecoder^ decoder;
			unsigned orientation, width, height;  // width, height: the result's
			Array<uint8>^ pixels;
			StorageFile^ made;
			Windows::Storage::Streams::IRandomAccessStream^ out;
		};
		auto w = std::make_shared<Work>();
		w->orientation = 1;
		return create_task(picked->OpenReadAsync()).then([](Windows::Storage::Streams::IRandomAccessStreamWithContentType^ in)
		{
			return BitmapDecoder::CreateAsync(in);
		}).then([w](BitmapDecoder^ d)
		{
			w->decoder = d;
			auto names = ref new Platform::Collections::Vector<String^>();
			names->Append(L"System.Photo.Orientation");
			return create_task(d->BitmapProperties->GetPropertiesAsync(names));
		}).then([w](task<BitmapPropertySet^> read)
		{
			try
			{
				BitmapPropertySet^ got = read.get();
				if (got->HasKey(L"System.Photo.Orientation"))
				{
					w->orientation = safe_cast<uint16>(got->Lookup(L"System.Photo.Orientation")->Value);
				}
			}
			catch (Exception^)
			{
				// no EXIF: as stored
			}
			const unsigned sw = w->decoder->PixelWidth;
			const unsigned sh = w->decoder->PixelHeight;
			const double f = (std::min)(1.0, static_cast<double>(kLongSide) / (std::max)(sw, sh));
			auto t = ref new BitmapTransform();
			t->ScaledWidth = (std::max)(1u, static_cast<unsigned>(sw * f + 0.5));
			t->ScaledHeight = (std::max)(1u, static_cast<unsigned>(sh * f + 0.5));
			t->InterpolationMode = BitmapInterpolationMode::Fant;
			Orient(t, w->orientation);
			const bool turned = w->orientation >= 5 && w->orientation <= 8;
			w->width = turned ? t->ScaledHeight : t->ScaledWidth;
			w->height = turned ? t->ScaledWidth : t->ScaledHeight;
			return w->decoder->GetPixelDataAsync(BitmapPixelFormat::Bgra8, BitmapAlphaMode::Ignore, t,
				ExifOrientationMode::IgnoreExifOrientation, ColorManagementMode::ColorManageToSRgb);
		}).then([w, outbox, name](PixelDataProvider^ data)
		{
			w->pixels = data->DetachPixelData();
			w->decoder = nullptr;
			return outbox->CreateFileAsync(name, CreationCollisionOption::GenerateUniqueName);
		}).then([w](StorageFile^ f)
		{
			w->made = f;
			return f->OpenAsync(FileAccessMode::ReadWrite);
		}).then([w](Windows::Storage::Streams::IRandomAccessStream^ s)
		{
			w->out = s;
			auto options = ref new BitmapPropertySet();
			options->Insert(L"ImageQuality", ref new BitmapTypedValue(0.8f, Windows::Foundation::PropertyType::Single));
			return BitmapEncoder::CreateAsync(BitmapEncoder::JpegEncoderId, s, options);
		}).then([w](BitmapEncoder^ e)
		{
			e->SetPixelData(BitmapPixelFormat::Bgra8, BitmapAlphaMode::Ignore, w->width, w->height, 96, 96, w->pixels);
			w->pixels = nullptr;
			return e->FlushAsync();
		}).then([w](task<void> flushed) -> StorageFile^
		{
			if (w->out != nullptr)
			{
				delete w->out;  // closed before the core reads it
			}
			try
			{
				flushed.get();
			}
			catch (Exception^)
			{
				if (w->made != nullptr)
				{
					w->made->DeleteAsync();  // a torn file is never sent
				}
				throw;
			}
			return w->made;
		});
	}
}

void PickerContinuation::Pick(String^ jid, Kind kind)
{
	auto picker = ref new FileOpenPicker();
	switch (kind)
	{
	case ProfilePhoto:
	case Sticker:
	case GroupPhoto:
		picker->SuggestedStartLocation = PickerLocationId::PicturesLibrary;
		picker->ViewMode = PickerViewMode::Thumbnail;
		picker->FileTypeFilter->Append(L".jpg");
		picker->FileTypeFilter->Append(L".jpeg");
		picker->FileTypeFilter->Append(L".png");
		break;
	case Picture:
		// The phone's picker of the camera roll has the camera's button in it.
		picker->SuggestedStartLocation = PickerLocationId::PicturesLibrary;
		picker->ViewMode = PickerViewMode::Thumbnail;
		picker->FileTypeFilter->Append(L".jpg");
		picker->FileTypeFilter->Append(L".jpeg");
		picker->FileTypeFilter->Append(L".png");
		picker->FileTypeFilter->Append(L".mp4");
		break;
	case Audio:
		picker->SuggestedStartLocation = PickerLocationId::MusicLibrary;
		picker->FileTypeFilter->Append(L".mp3");
		picker->FileTypeFilter->Append(L".m4a");
		picker->FileTypeFilter->Append(L".wav");
		picker->FileTypeFilter->Append(L".aac");
		break;
	default:
		picker->SuggestedStartLocation = PickerLocationId::DocumentsLibrary;
		picker->FileTypeFilter->Append(L"*");
		break;
	}
	if (!jid->IsEmpty())
	{
		picker->ContinuationData->Insert(L"jid", jid);
	}
	picker->ContinuationData->Insert(L"kind", static_cast<int>(kind));
	picker->PickSingleFileAndContinue();
}

String^ PickerContinuation::JidOf(FileOpenPickerContinuationEventArgs^ args)
{
	ValueSet^ data = args->ContinuationData;
	String^ jid = data != nullptr && data->HasKey(L"jid") ? dynamic_cast<String^>(data->Lookup(L"jid")) : nullptr;
	return jid != nullptr ? jid : L"";
}

void PickerContinuation::Continue(FileOpenPickerContinuationEventArgs^ args)
{
	String^ jid = JidOf(args);
	ValueSet^ data = args->ContinuationData;
	const int kind = data != nullptr && data->HasKey(L"kind") ? safe_cast<int>(data->Lookup(L"kind")) : static_cast<int>(Document);
	if ((jid->IsEmpty() && kind != ProfilePhoto && kind != GroupPhoto) || args->Files->Size == 0)
	{
		return;  // not ours, or the picker was left without a pick
	}
	StorageFile^ picked = args->Files->GetAt(0);
	const int type = TypeOf(kind, picked->Name);
	// A photo to send (not a profile or group picture or a sticker - those are
	// cropped small anyway): made smaller, or, with compression off in settings,
	// as it is and in its full resolution when the camera kept one.
	const bool photo = kind == Picture && type == static_cast<int>(sup::data::MsgType::Image);
	const bool shrink = photo && AppHost::Current().Settings().CompressPhotos();
	task<StorageFile^> source = photo && !shrink ? FullResolution(picked) : task_from_result(picked);
	source.then([shrink](StorageFile^ file)
	{
		return create_task(ApplicationData::Current->LocalFolder->CreateFolderAsync(L"sup", CreationCollisionOption::OpenIfExists))
			.then([](StorageFolder^ sup)
		{
			return sup->CreateFolderAsync(L"outbox", CreationCollisionOption::OpenIfExists);
		}).then([file, shrink](StorageFolder^ outbox)
		{
			// "<ms>-<name>": two picks of one file do not overwrite each other.
			String^ name = Format::NowMs().ToString() + L"-" + file->Name;
			return shrink ? Shrink(file, outbox, name)
				: create_task(file->CopyAsync(outbox, name, NameCollisionOption::GenerateUniqueName));
		});
	}).then([jid, type, kind](task<StorageFile^> t)
	{
		StorageFile^ copy;
		try
		{
			copy = t.get();
		}
		catch (Exception^)
		{
			return;  // the file went away or could not be read
		}
		const std::string path = sup::data::utf8(copy->Path->Data(), copy->Path->Length());
		if (kind == GroupPhoto)
		{
			// Its square is chosen on CropPage, which gives it to the new group's page ("@group|<path>").
			auto frame = dynamic_cast<Windows::UI::Xaml::Controls::Frame^>(Windows::UI::Xaml::Window::Current->Content);
			if (frame != nullptr)
			{
				frame->Navigate(Sup::Pages::CropPage::typeid, L"@group|" + copy->Path);
			}
			return;
		}
		if (kind == ProfilePhoto || kind == Sticker)
		{
			// Its square is chosen on CropPage, which sends it ("<jid>|<path>": a sticker for that chat);
			// no frame (never seen): a profile photo's centre, by baileys.
			auto frame = dynamic_cast<Windows::UI::Xaml::Controls::Frame^>(Windows::UI::Xaml::Window::Current->Content);
			String^ parameter = kind == Sticker ? jid + L"|" + copy->Path : copy->Path;
			if ((frame == nullptr || !frame->Navigate(Sup::Pages::CropPage::typeid, parameter)) && kind == ProfilePhoto)
			{
				AppHost::Current().Client().UpdateProfile(sup::wire::UpdateProfile::Photo, path);
			}
			return;
		}
		AppHost::Current().Client().SendMedia(sup::data::utf8(jid->Data(), jid->Length()), path, type, std::string());
	});
}

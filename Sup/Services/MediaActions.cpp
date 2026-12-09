//
// MediaActions.cpp
//

#include "pch.h"
#include "Services\MediaActions.h"
#include "Controls\Messages\MessageMedia.h"
#include "Services\AppHost.h"

using namespace Sup::Services;

using namespace concurrency;
using namespace Platform;
using namespace Platform::Collections;
using namespace Windows::ApplicationModel::DataTransfer;
using namespace Windows::Foundation;
using namespace Windows::Storage;
using namespace Windows::UI::Popups;

namespace
{
	// The file the share UI asked for last (UI thread only); its handler is
	// registered once for the app's one view.
	String^ g_shareUri;
	bool g_shareHooked = false;

	String^ FileUri(const sup::data::MediaRow &row)
	{
		return row.state == sup::data::MediaState::Done || row.fromMe ? Sup::Controls::LocalUri(row.path) : nullptr;
	}

	void OnDataRequested(DataTransferManager^, DataRequestedEventArgs^ e)
	{
		DataRequest^ request = e->Request;
		String^ uri = g_shareUri;
		if (uri == nullptr)
		{
			return;
		}
		request->Data->Properties->Title = AppHost::Current().Localizer().Get(L"Media");
		DataRequestDeferral^ deferral = request->GetDeferral();
		create_task(StorageFile::GetFileFromApplicationUriAsync(ref new Uri(uri))).then([request, deferral](task<StorageFile^> t)
		{
			try
			{
				auto items = ref new Vector<IStorageItem^>();
				items->Append(t.get());
				request->Data->SetStorageItems(items);
			}
			catch (Exception^)
			{
				request->FailWithDisplayText(AppHost::Current().Localizer().Get(L"CouldNotOpenMediaFile"));
			}
			deferral->Complete();
		});
	}
}

void MediaActions::ConfirmDelete(const sup::data::MediaRow &row)
{
	Localizer &loc = AppHost::Current().Localizer();
	const wchar_t *title = L"DeletePhotoConfirmTitle";
	const wchar_t *body = L"DeletePhotoConfirmBody";
	if (row.type == sup::data::MsgType::Video)
	{
		title = L"DeleteVideoConfirmTitle";
		body = L"DeleteVideoConfirmBody";
	}
	else if (row.type == sup::data::MsgType::Audio || row.type == sup::data::MsgType::Voice)
	{
		title = L"DeleteAudioConfirmTitle";
		body = L"DeleteAudioConfirmBody";
	}
	auto dialog = ref new MessageDialog(loc.Get(ref new String(body)), loc.Get(ref new String(title)));
	IUICommand^ remove = ref new UICommand(loc.Get(L"Delete"));
	dialog->Commands->Append(remove);
	dialog->Commands->Append(ref new UICommand(loc.Get(L"Cancel")));
	dialog->DefaultCommandIndex = 0;
	dialog->CancelCommandIndex = 1;
	const int64_t id = row.id;
	try
	{
		create_task(dialog->ShowAsync()).then([remove, id](task<IUICommand^> t)
		{
			try
			{
				if (t.get() == remove)
				{
					AppHost::Current().Client().DeleteMessage(id, false);
				}
			}
			catch (Exception^)
			{
			}
		});
	}
	catch (Exception^)
	{
		// Another dialog is up.
	}
}

void MediaActions::Open(const sup::data::MediaRow &row)
{
	String^ uri = FileUri(row);
	if (uri == nullptr)
	{
		return;
	}
	create_task(StorageFile::GetFileFromApplicationUriAsync(ref new Uri(uri))).then([](StorageFile^ file)
	{
		return Windows::System::Launcher::LaunchFileAsync(file);
	}).then([](task<bool> t)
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

void MediaActions::Save(const sup::data::MediaRow &row, std::function<void(bool)> done)
{
	String^ uri = FileUri(row);
	if (uri == nullptr)
	{
		done(false);
		return;
	}
	StorageFolder^ to = row.type == sup::data::MsgType::Video ? KnownFolders::VideosLibrary : KnownFolders::SavedPictures;
	create_task(StorageFile::GetFileFromApplicationUriAsync(ref new Uri(uri))).then([to](StorageFile^ file)
	{
		return file->CopyAsync(to, file->Name, NameCollisionOption::GenerateUniqueName);
	}).then([done](task<StorageFile^> t)
	{
		try
		{
			t.get();
		}
		catch (Exception^)
		{
			done(false);
			return;
		}
		done(true);
	}, task_continuation_context::use_current());
}

void MediaActions::Share(const sup::data::MediaRow &row)
{
	String^ uri = FileUri(row);
	if (uri == nullptr)
	{
		return;
	}
	if (!g_shareHooked)
	{
		g_shareHooked = true;
		DataTransferManager::GetForCurrentView()->DataRequested +=
			ref new TypedEventHandler<DataTransferManager^, DataRequestedEventArgs^>(&OnDataRequested);
	}
	g_shareUri = uri;
	DataTransferManager::ShowShareUI();
}

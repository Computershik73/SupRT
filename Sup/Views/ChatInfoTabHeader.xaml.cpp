//
// ChatInfoTabHeader.xaml.cpp
//

#include "pch.h"
#include "Views\ChatInfoTabHeader.xaml.h"
#include "Services\AppHost.h"
#include "Services\Format.h"

using namespace Sup::Views;
using namespace Sup::Services;

using namespace concurrency;
using namespace Platform;
using namespace Windows::Foundation;
using namespace Windows::UI::Popups;
using namespace Windows::UI::Text;
using namespace Windows::UI::Xaml;
using namespace Windows::UI::Xaml::Media;

namespace
{
	// WhatsApp's encryption FAQ (2.16's EncryptionPanel_Tap).
	const wchar_t *const kEncryptionFaq = L"https://www.whatsapp.com/faq/general/28030015/";
}

ChatInfoTabHeader::ChatInfoTabHeader()
	: _group(false)
{
	InitializeComponent();
}

void ChatInfoTabHeader::Show(const Sup::ViewModels::InfoModel &model, std::function<void()> commonGroups)
{
	AppHost &host = AppHost::Current();
	Localizer &loc = host.Localizer();
	_commonGroups = commonGroups;
	_group = model.IsGroup();

	const size_t common = model.CommonGroups().size();
	CommonGroups->Visibility = !_group && common > 0 ? Windows::UI::Xaml::Visibility::Visible
		: Windows::UI::Xaml::Visibility::Collapsed;
	CommonGroups->Margin = Thickness(0);
	CommonGroupsTitle->Text = loc.Get(L"GroupsInCommon");
	CommonGroupsState->Text = static_cast<unsigned>(common).ToString();
	// The first item shown has no space above it.
	Mute->Margin = Thickness(0, CommonGroups->Visibility == Windows::UI::Xaml::Visibility::Visible ? 9.6 : 0, 0, 0);

	const int64_t until = _group ? model.Group().mutedUntil : model.Contact().mutedUntil;
	const bool muted = until == -1 || until > Format::NowMs();
	MuteTitle->Text = loc.Get(muted ? L"MutedTitle" : L"MuteTitle");
	MuteState->Text = muted ? loc.Format(L"Muted", host.Format().MuteEnd(until)) : loc.Get(L"Mute0");
	MuteState->Foreground = muted ? safe_cast<Brush^>(Application::Current->Resources->Lookup(ref new String(L"PhoneAccentBrush")))
		: safe_cast<Brush^>(Application::Current->Resources->Lookup(ref new String(L"WaSubtleBrush")));
	MuteState->FontWeight = muted ? FontWeights::SemiBold : FontWeights::Normal;

	EncryptionTitle->Text = loc.Get(L"Encryption");
	EncryptionState->Text = _group ? loc.Get(L"EncryptedGroup")
		: loc.Get(L"EncryptedIndividual") + L" " + loc.Get(L"TapForMoreInfo");
}

void ChatInfoTabHeader::OnCommonGroups(Object^ sender, RoutedEventArgs^ e)
{
	(void) sender;
	(void) e;
	if (_commonGroups)
	{
		_commonGroups();
	}
}

void ChatInfoTabHeader::OnEncryption(Object^ sender, RoutedEventArgs^ e)
{
	(void) sender;
	(void) e;
	// 2.16: the details and "learn more" (WhatsApp's FAQ in the browser).
	Localizer &loc = AppHost::Current().Localizer();
	auto dialog = ref new MessageDialog(loc.Get(_group ? L"EncryptedGroupDetails" : L"EncryptedIndividual"));
	IUICommand^ more = ref new UICommand(loc.Get(L"LearnMoreButton"));
	dialog->Commands->Append(ref new UICommand(loc.Get(L"OkLower")));
	dialog->Commands->Append(more);
	dialog->DefaultCommandIndex = 0;
	dialog->CancelCommandIndex = 0;
	try
	{
		create_task(dialog->ShowAsync()).then([more](task<IUICommand^> t)
		{
			IUICommand^ answer;
			try
			{
				answer = t.get();
			}
			catch (Exception^)
			{
				return;
			}
			if (answer == more)
			{
				create_task(Windows::System::Launcher::LaunchUriAsync(ref new Uri(ref new String(kEncryptionFaq))))
					.then([](task<bool> launched)
				{
					try
					{
						launched.get();
					}
					catch (Exception^)
					{
					}
				});
			}
		});
	}
	catch (Exception^)
	{
		// Another dialog is up: nothing to do.
	}
}

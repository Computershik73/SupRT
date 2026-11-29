//
// Forwarding.cpp
//

#include "pch.h"
#include "Services\Forwarding.h"
#include "Data\bubblelayout.h"
#include "Data\utf.h"
#include "Pages\RecipientPickerPage.xaml.h"
#include "Services\AppHost.h"

#include <memory>

using namespace Sup::Services;

using namespace concurrency;
using namespace Platform;
using namespace Windows::UI::Popups;

namespace
{
	void Ignore(task<IUICommand^> t)
	{
		try
		{
			t.get();
		}
		catch (Exception^)
		{
		}
	}

	// MessageDialog::ShowAsync throws while another dialog is up.
	void Show(MessageDialog^ dialog, std::function<void(task<IUICommand^>)> then)
	{
		try
		{
			create_task(dialog->ShowAsync()).then(then);
		}
		catch (Exception^)
		{
		}
	}
}

sup::data::MessageRow Forwarding::RowOf(const sup::data::MediaRow &media)
{
	sup::data::MessageRow r;
	r.id = media.id;
	r.ts = media.ts;
	r.fromMe = media.fromMe;
	r.type = media.type;
	r.text = media.caption;
	r.hasMedia = true;
	r.mediaState = media.state;
	r.mediaPath = media.path;
	return r;
}

void Forwarding::Start(const std::vector<sup::data::MessageRow> &rows)
{
	auto plan = std::make_shared<std::vector<sup::data::ForwardItem>>();
	Localizer &loc = AppHost::Current().Localizer();
	if (!sup::data::forwardPlan(rows, plan.get()))
	{
		Show(ref new MessageDialog(loc.Get(L"BadForward")), &Ignore);
		return;
	}
	Sup::Pages::RecipientPickerPage::Start(L"Forward", true, [plan](String^ jid, String^ title)
	{
		Localizer &loc = AppHost::Current().Localizer();
		const bool group = std::wstring(jid->Data()).find(L"@g.us") != std::wstring::npos;
		const bool several = plan->size() > 1;
		const wchar_t *key = group ? (several ? L"ConfirmForwardTheseToGroup" : L"ConfirmForwardToGroup")
			: (several ? L"ConfirmForwardThese" : L"ConfirmForward");
		auto dialog = ref new MessageDialog(loc.Format(ref new String(key), title));
		IUICommand^ yes = ref new UICommand(loc.Get(L"Yes"));
		dialog->Commands->Append(yes);
		dialog->Commands->Append(ref new UICommand(loc.Get(L"No")));
		dialog->DefaultCommandIndex = 0;
		dialog->CancelCommandIndex = 1;
		Show(dialog, [plan, jid, yes](task<IUICommand^> t)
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
			if (answer != yes)
			{
				return;  // no, or Back: the picker stays
			}
			ControlClient &client = AppHost::Current().Client();
			const std::string to = sup::data::utf8(jid->Data(), jid->Length());
			for (size_t i = 0; i < plan->size(); ++i)
			{
				const sup::data::ForwardItem &f = (*plan)[i];
				if (f.media)
				{
					client.SendMedia(to, f.path, static_cast<int>(f.type), f.text);
				}
				else
				{
					client.SendText(to, f.text, 0);
				}
			}
			Sup::App::ShowChat(jid);
		});
	});
}

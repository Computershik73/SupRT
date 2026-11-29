//
// Forwarding.cpp
//

#include "pch.h"
#include "Services\Forwarding.h"
#include "Data\bubblelayout.h"
#include "Data\utf.h"
#include "Pages\RecipientPickerPage.xaml.h"
#include "Services\AppHost.h"
#include "Services\Dialogs.h"

#include <memory>

using namespace Sup::Services;

using namespace concurrency;
using namespace Platform;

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
		Dialogs::Tell(loc.Get(L"BadForward"));
		return;
	}
	Sup::Pages::RecipientPickerPage::Start(L"Forward", true, [plan](String^ jid, String^ title)
	{
		Localizer &loc = AppHost::Current().Localizer();
		const bool group = std::wstring(jid->Data()).find(L"@g.us") != std::wstring::npos;
		const bool several = plan->size() > 1;
		const wchar_t *key = group ? (several ? L"ConfirmForwardTheseToGroup" : L"ConfirmForwardToGroup")
			: (several ? L"ConfirmForwardThese" : L"ConfirmForward");
		Dialogs::Ask(nullptr, loc.Format(ref new String(key), title), loc.GetLower(L"Yes"), loc.GetLower(L"No"), [plan, jid](bool yes)
		{
			if (!yes)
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

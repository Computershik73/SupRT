//
// Forwarding.h
// Forwarding some messages - WhatsApp 2.16's ForwardMessages_Click /
// SendMessage.ChooseRecipientAndForwardExisting, shared by the chat's menu and
// select mode, the media tab and the viewer (plan U3 task 15, U4): one
// message that cannot go (Data/bubblelayout's forwardPlan: not downloaded, a
// place, a contact, deleted) stops them all with BadForward; else the
// recipient picker, "forward to <name>?" (yes / no, UIUtils.Decision), the
// messages in their order, and the recipient's chat over the main page.
//
// UI thread only.
//

#pragma once

#include <vector>

#include "Data\rows.h"

namespace Sup
{
	namespace Services
	{
		class Forwarding
		{
		public:
			static void Start(const std::vector<sup::data::MessageRow> &rows);
			// A media tab's or viewer's item as the message it is.
			static sup::data::MessageRow RowOf(const sup::data::MediaRow &media);
		};
	}
}

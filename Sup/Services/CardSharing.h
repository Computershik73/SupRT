//
// CardSharing.h
// The attach panel's "contact" tile (2.16's AttachPanel): the phone's own
// contact picker, the chosen person made a vCard 3.0 (name, phone numbers,
// e-mails) as WhatsApp's are, then SendContact. The message shows by the
// core's echo of it. Offline it is lost (the core keeps no outbox for it):
// the sending is cheap to repeat. The "location" tile is Pages/LocationPage.
//
// UI thread only.
//

#pragma once

namespace Sup
{
	namespace Services
	{
		class CardSharing
		{
		public:
			static void ShareContact(Platform::String^ jid);
		};
	}
}

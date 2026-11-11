//
// CardSharing.h
// The attach panel's "location" and "contact" tiles (2.16's AttachPanel):
// - Location: the phone's position (Geolocator, 50 m), shown and asked
//   about first (2.16 sent the place picked on its map page: Sup has no map
//   of its own - the bubble opens the phone's), then SendLocation;
//   LocationFailure when there is none.
// - Contact: the phone's own contact picker, the chosen person made a vCard
//   3.0 (name, phone numbers, e-mails) as WhatsApp's are, then SendContact.
// The message shows by the core's echo of it. Offline both are lost (the
// core keeps no outbox for them): the bar's tiles stay as they are, the
// sending is cheap to repeat.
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
			static void ShareLocation(Platform::String^ jid);
			static void ShareContact(Platform::String^ jid);
		};
	}
}

//
// BookFooter.h
// What the phone's address book knows about a WhatsApp person, under their
// info (design U4 §4.2, WhatsApp 2.16's ContactInfoPageData.GetActionableItems):
// their other numbers (a tap: the phone's call UI, which asks before it
// dials), e-mail (a new letter), addresses (the map) and web sites (the
// browser), each a field of the info page (Controls/InfoField) under its kind
// in 2.16's words (NumberKind*, SendEmail,
// Map*Address, ViewWebsite).
//
// The person is found by number, not by ContactStore's text search: every
// number of the book is made international as ours (Data/phonematch) and
// compared with the JID's - the book's formatting is whatever the user typed.
// The book is read whole for it (as the main page's "all" tab does); nobody
// in it with that number, or the user refused Sup the contacts: nothing is
// added. Not shown: birthday and notes, and invitations (people without
// WhatsApp have no info page).
//
// UI thread only.
//

#pragma once

#include <string>

namespace Sup
{
	namespace Services
	{
		class BookFooter
		{
		public:
			// Appends the rows to `into` (emptied first) once the book is read.
			static void Fill(Windows::UI::Xaml::Controls::Panel^ into, const std::string &jid);
		};
	}
}

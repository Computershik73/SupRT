//
// ChatInfoTabHeader.xaml.h
// The items between the picture and the numbers / members of an info page -
// WhatsApp 2.16's ChatInfoTabHeader over what Sup knows (design U4 §4.1):
// groups in common (a person's; hidden at none, as 2.16 hid it), mute - its
// state only (MuteTitle/MutedTitle; "until ..." in accent SemiBold, or
// "off"): the core has no command to change it - and encryption, always on in
// Sup (no unencrypted chats any more), whose tap explains it and links
// WhatsApp's FAQ as 2.16's did; no key verification.
//
// Show is called on every change of the page's InfoModel and after a
// language switch. UI thread only.
//

#pragma once

#include <functional>

#include "Views\ChatInfoTabHeader.g.h"
#include "ViewModels\InfoModel.h"

namespace Sup
{
	namespace Views
	{
		[Windows::Foundation::Metadata::WebHostHidden]
		public ref class ChatInfoTabHeader sealed
		{
		public:
			ChatInfoTabHeader();

		internal:
			// commonGroups: the "groups in common" item was tapped.
			void Show(const ViewModels::InfoModel &model, std::function<void()> commonGroups);

		private:
			void OnCommonGroups(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);
			void OnEncryption(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);

			std::function<void()> _commonGroups;
			bool _group;
		};
	}
}

//
// AttachPanel.xaml.h
// The tiles in the keyboard's place (ChatPage's attach mode) - WhatsApp
// 2.16's AttachPanel, its tiles sized to the panel and pressed as the phone's
// buttons are (AttachPanel.xaml). A tile that picks a file reports its kind
// (PickerContinuation::Kind); the page closes the panel and opens the
// phone's picker. Its words follow the language (Refresh).
//
// UI thread only.
//

#pragma once

#include <functional>

#include "Views\AttachPanel.g.h"

namespace Sup
{
	namespace Views
	{
		[Windows::Foundation::Metadata::WebHostHidden]
		public ref class AttachPanel sealed
		{
		public:
			AttachPanel();

		internal:
			std::function<void(int kind)> Chosen;  // PickerContinuation::Kind
			void Refresh();

		private:
			void OnTile(Platform::Object^ sender, Windows::UI::Xaml::RoutedEventArgs^ e);
		};
	}
}

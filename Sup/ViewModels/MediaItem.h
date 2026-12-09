//
// MediaItem.h
// One photo, video, audio or voice note of a chat's media tab and viewer
// (plan U4) - WhatsApp 2.16's MediaTabView.Item / ChatMediaPage.Item over
// Sup's MediaRow. Its footer is the viewer's ("You, today at 12:34";
// a group's author before the time - ChatMediaPage.Item.GetFooterStr); the
// preview is the core's JPEG kept as bytes, decoded by whoever shows it (500
// decoded previews would not fit a 512 MB phone - the chat's rule, U3).
//
// The model fills it again in place when its row changes (a download
// finished), so a cell or a viewer page showing it hears PropertyChanged and
// keeps its place. UI thread only.
//

#pragma once

#include <stdint.h>

#include <string>

#include "Data\rows.h"

namespace Sup
{
	namespace ViewModels
	{
		[Windows::UI::Xaml::Data::Bindable]
		public ref class MediaItem sealed : Windows::UI::Xaml::Data::INotifyPropertyChanged
		{
		public:
			virtual event Windows::UI::Xaml::Data::PropertyChangedEventHandler^ PropertyChanged;

			property Platform::String^ Footer { Platform::String^ get() { return _footer; } }
			property bool IsVideo { bool get() { return _row.type == sup::data::MsgType::Video; } }
			property bool IsAudio
			{
				bool get() { return _row.type == sup::data::MsgType::Audio || _row.type == sup::data::MsgType::Voice; }
			}
			// 0..1 while downloading; -1 otherwise.
			property double Progress { double get() { return _progress; } }

		internal:
			MediaItem();

			int64_t Id() const { return _row.id; }
			const sup::data::MediaRow &Row() const { return _row; }
			bool Downloaded() const { return _row.state == sup::data::MediaState::Done && !_row.path.empty(); }
			// A row from sup.db and its footer; raises "" (everything may have changed).
			void Fill(const sup::data::MediaRow &row, Platform::String^ footer);
			void SetThumb(const std::string &jpeg);
			const std::string &Thumb() const { return _thumb; }
			bool ThumbAsked() const { return _thumbAsked; }
			void MarkThumbAsked() { _thumbAsked = true; }
			void SetProgress(double progress);

		private:
			void Raise(Platform::String^ name);

			sup::data::MediaRow _row;
			Platform::String^ _footer;
			double _progress;
			std::string _thumb;
			bool _thumbAsked;
		};

		// A group of the media tab's grid (MediaTabView 2.16's KeyedList).
		[Windows::UI::Xaml::Data::Bindable]
		public ref class MediaGroupItem sealed
		{
		public:
			property Platform::String^ Title { Platform::String^ get() { return _title; } }
			property Windows::Foundation::Collections::IObservableVector<Platform::Object^>^ Items
			{
				Windows::Foundation::Collections::IObservableVector<Platform::Object^>^ get() { return _items; }
			}

		internal:
			MediaGroupItem(Platform::String^ title)
				: _title(title), _items(ref new Platform::Collections::Vector<Platform::Object^>()) {}

		private:
			Platform::String^ _title;
			Platform::Collections::Vector<Platform::Object^>^ _items;
		};
	}
}

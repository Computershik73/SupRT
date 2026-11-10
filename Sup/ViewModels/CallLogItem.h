//
// CallLogItem.h
// One row of the call log (voip plan V4): 2.16's CallLogItemViewModel - the
// calls one after another with one person on one day (Data/calllog), titled
// with the name and " (count)" apart (the name is cut, never the count),
// under it "missed call, 12:34" in the accent when missed, else subtle. Immutable: the list is made anew when the log changes
// (CallLogModel), so nothing here notifies.
//

#pragma once

namespace Sup
{
	namespace ViewModels
	{
		[Windows::UI::Xaml::Data::Bindable]
		public ref class CallLogItem sealed
		{
		public:
			property Platform::String^ Jid { Platform::String^ get() { return _jid; } }
			property Platform::String^ Title { Platform::String^ get() { return _title; } }
			property Platform::String^ Count { Platform::String^ get() { return _count; } }  // " (3)"; "" for one call
			property Platform::String^ Subtitle { Platform::String^ get() { return _subtitle; } }
			property Windows::UI::Xaml::Media::Brush^ SubtitleBrush
			{
				Windows::UI::Xaml::Media::Brush^ get() { return _subtitleBrush; }
			}
			// The peer's picture (ms-appdata) or WhatsApp's default.
			property Platform::String^ Photo { Platform::String^ get() { return _photo; } }

		internal:
			CallLogItem(Platform::String^ jid, Platform::String^ title, Platform::String^ count, Platform::String^ subtitle,
				Windows::UI::Xaml::Media::Brush^ subtitleBrush, Platform::String^ photo)
				: _jid(jid), _title(title), _count(count), _subtitle(subtitle), _subtitleBrush(subtitleBrush), _photo(photo) {}

		private:
			Platform::String^ _jid;
			Platform::String^ _title;
			Platform::String^ _count;
			Platform::String^ _subtitle;
			Windows::UI::Xaml::Media::Brush^ _subtitleBrush;
			Platform::String^ _photo;
		};
	}
}

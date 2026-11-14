//
// CallLogItem.h
// One row of the call log (voip plan V4): 2.16's CallLogItemViewModel - the
// calls one after another with one person on one day (Data/calllog), titled
// with the name and " (count)" apart (the name is cut, never the count),
// under it "missed call, 12:34" in the accent when missed, else subtle. Immutable: the list is made anew when the log changes
// (CallLogModel), so nothing here notifies.
//
// A group opened in place (modern Metro §6.2) is followed in the same list
// by a CallDetailItem per call and one CallActionsItem: rows of other kinds,
// each with its template (CallHistoryList's selector).
//

#pragma once

#include <stddef.h>
#include <stdint.h>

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
				Windows::UI::Xaml::Media::Brush^ subtitleBrush, Platform::String^ photo, int64_t latestId, size_t first,
				size_t calls)
				: _jid(jid), _title(title), _count(count), _subtitle(subtitle), _subtitleBrush(subtitleBrush), _photo(photo),
				  LatestId(latestId), First(first), Calls(calls) {}

			const int64_t LatestId;  // the group's newest call: who stays open across a change of the log
			const size_t First;      // its calls in CallLogModel's rows: [First, First + Calls)
			const size_t Calls;

		private:
			Platform::String^ _jid;
			Platform::String^ _title;
			Platform::String^ _count;
			Platform::String^ _subtitle;
			Windows::UI::Xaml::Media::Brush^ _subtitleBrush;
			Platform::String^ _photo;
		};

		// One call of an opened group: its arrow, "incoming, video call, 3:12" and when.
		[Windows::UI::Xaml::Data::Bindable]
		public ref class CallDetailItem sealed
		{
		public:
			property Platform::String^ Arrow { Platform::String^ get() { return _arrow; } }
			property Platform::String^ Text { Platform::String^ get() { return _text; } }
			property Platform::String^ Time { Platform::String^ get() { return _time; } }
			property Windows::UI::Xaml::Media::Brush^ TextBrush { Windows::UI::Xaml::Media::Brush^ get() { return _brush; } }

		internal:
			CallDetailItem(Platform::String^ arrow, Platform::String^ text, Platform::String^ time,
				Windows::UI::Xaml::Media::Brush^ brush)
				: _arrow(arrow), _text(text), _time(time), _brush(brush) {}

		private:
			Platform::String^ _arrow;
			Platform::String^ _text;
			Platform::String^ _time;
			Windows::UI::Xaml::Media::Brush^ _brush;
		};

		// The foot of an opened group: "send message" and "video call" to its person.
		[Windows::UI::Xaml::Data::Bindable]
		public ref class CallActionsItem sealed
		{
		public:
			property Platform::String^ Jid { Platform::String^ get() { return _jid; } }

		internal:
			CallActionsItem(Platform::String^ jid) : _jid(jid) {}

		private:
			Platform::String^ _jid;
		};
	}
}

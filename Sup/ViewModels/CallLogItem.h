//
// CallLogItem.h
// One row of the call log (voip plan V4): 2.16's CallLogItemViewModel - the
// calls one after another with one person on one day (Data/calllog), titled
// with the name and "(count)" apart (the name is cut, never the count),
// under it the modern Metro mock-up's "↙ missed · 21:40" (the newest call's
// arrow and kind, "video" when it was, then when) in the accent as text when
// missed, else subtle. Immutable: the list is made anew when the log changes
// (CallLogModel), so nothing here notifies.
//
// A group opened in place (modern Metro §6.2) is followed in the same list
// by one CallGroupPanel - its calls (CallDetailItem) and its two buttons on
// the chrome, the mock-up's panel - a row of another kind with its own
// template (CallHistoryList's selector).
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

		// One call of an opened group: its arrow and kind ("missed"), under it
		// its type and length ("voice · 4 min 11 s"), at the right its day and
		// time on two lines; the arrow and the kind in the accent when missed.
		// The arrow is drawn (one of two Paths shown), not a font's glyph: "↗"
		// and "↙" stood off the middle of the line on the phone.
		[Windows::UI::Xaml::Data::Bindable]
		public ref class CallDetailItem sealed
		{
		public:
			property Windows::UI::Xaml::Visibility OutVisibility
			{
				Windows::UI::Xaml::Visibility get()
				{
					return _out ? Windows::UI::Xaml::Visibility::Visible : Windows::UI::Xaml::Visibility::Collapsed;
				}
			}
			property Windows::UI::Xaml::Visibility InVisibility
			{
				Windows::UI::Xaml::Visibility get()
				{
					return _out ? Windows::UI::Xaml::Visibility::Collapsed : Windows::UI::Xaml::Visibility::Visible;
				}
			}
			property Platform::String^ Kind { Platform::String^ get() { return _kind; } }
			property Platform::String^ Detail { Platform::String^ get() { return _detail; } }
			property Platform::String^ Day { Platform::String^ get() { return _day; } }
			property Platform::String^ Time { Platform::String^ get() { return _time; } }
			property Windows::UI::Xaml::Media::Brush^ KindBrush { Windows::UI::Xaml::Media::Brush^ get() { return _brush; } }

		internal:
			CallDetailItem(bool out, Platform::String^ kind, Platform::String^ detail, Platform::String^ day,
				Platform::String^ time, Windows::UI::Xaml::Media::Brush^ brush)
				: _out(out), _kind(kind), _detail(detail), _day(day), _time(time), _brush(brush) {}

		private:
			bool _out;
			Platform::String^ _kind;
			Platform::String^ _detail;
			Platform::String^ _day;
			Platform::String^ _time;
			Windows::UI::Xaml::Media::Brush^ _brush;
		};

		// An opened group's panel: its calls, newest first, and "send message"
		// and "video call" to its person (Jid).
		[Windows::UI::Xaml::Data::Bindable]
		public ref class CallGroupPanel sealed
		{
		public:
			property Platform::String^ Jid { Platform::String^ get() { return _jid; } }
			property Windows::Foundation::Collections::IVector<Platform::Object^>^ Calls
			{
				Windows::Foundation::Collections::IVector<Platform::Object^>^ get() { return _calls; }
			}

		internal:
			CallGroupPanel(Platform::String^ jid, Windows::Foundation::Collections::IVector<Platform::Object^>^ calls)
				: _jid(jid), _calls(calls) {}

		private:
			Platform::String^ _jid;
			Windows::Foundation::Collections::IVector<Platform::Object^>^ _calls;
		};
	}
}

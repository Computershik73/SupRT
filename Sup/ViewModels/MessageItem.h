//
// MessageItem.h
// One message of the open chat (spec §7.3, UI §6.2): what a MessageBubble
// shows, as text ready for the screen - WhatsApp 2.16's MessageViewModel and
// its kinds (TextMessageViewModel, ImageMessageViewModel...) without their
// per-type classes: the kind is a number (Data/bubblelayout messageKind) and
// the bubble picks its view by it. The item keeps the MessageRow it was made
// from, so the language and "today" make its texts again without a query
// (Refresh), as ChatItem.
//
// What is not in the row comes from MessageModel: the bubble's position in its
// run (Grouped: a neighbour's arrival changes it) and whether it begins a
// local day (modern Metro M3: then it carries the day's title -
// Data/bubblelayout; Day is any message's, for the list's pinned title), the preview's JPEG and
// the transfer's progress. The time is the clock's alone: the day's title
// says the day. The JPEG stays as bytes here, not as a bitmap: a
// window holds up to 500 items, and only the bubbles on screen decode one
// (and drop it when their container is recycled).
//
// Changes raise PropertyChanged("") - the bubble fills all its parts again -
// but for the preview ("Thumb") and the progress ("Progress"), which redraw
// only that part (a download ticks many times a second).
//
// UI thread only.
//

#pragma once

#include <stdint.h>

#include <string>
#include <vector>

#include "Data\bubblelayout.h"
#include "Data\richtext.h"
#include "Data\rows.h"

namespace Sup
{
	namespace ViewModels
	{
		[Windows::UI::Xaml::Data::Bindable]
		public ref class MessageItem sealed : Windows::UI::Xaml::Data::INotifyPropertyChanged
		{
		public:
			virtual event Windows::UI::Xaml::Data::PropertyChangedEventHandler^ PropertyChanged;

			// sup::data::MessageKind.
			property int Kind { int get() { return static_cast<int>(_kind); } }
			property bool FromMe { bool get() { return _row.fromMe; } }
			// The text, caption, file name, place or contact name; "" none.
			property Platform::String^ Text { Platform::String^ get() { return _text; } }
			// A group's author of someone else's message: the name or the number.
			property Platform::String^ Author { Platform::String^ get() { return _author; } }
			property Platform::String^ Time { Platform::String^ get() { return _time; } }
			// The day's title over it ("today", "12 november"); nullptr: not a day's first.
			property Platform::String^ DayTitle { Platform::String^ get() { return _dayTitle; } }
			property bool Starred { bool get() { return (_row.flags & sup::data::kStarred) != 0; } }
			// sup::data::MsgStatus, ours only.
			property int Status { int get() { return static_cast<int>(_row.status); } }
			property bool Edited { bool get() { return (_row.flags & sup::data::kEdited) != 0; } }
			// A reply's quote: "You", a name or a number; and its one line.
			property bool HasQuote { bool get() { return _row.hasQuote; } }
			property Platform::String^ QuoteAuthor { Platform::String^ get() { return _quoteAuthor; } }
			property Platform::String^ QuoteText { Platform::String^ get() { return _quoteText; } }
			property Platform::String^ Reactions { Platform::String^ get() { return _reactions; } }
			// Divider only: how many unread messages are below it.
			property int UnreadCount { int get() { return _unreadCount; } }
			// 0..1 while downloading or uploading; -1 otherwise.
			property double Progress { double get() { return _progress; } }

		internal:
			MessageItem();
			static MessageItem^ Divider(int unreadCount);

			int64_t Id() const { return _row.id; }
			const sup::data::MessageRow &Row() const { return _row; }
			sup::data::MessageKind KindOf() const { return _kind; }
			sup::data::Grouped GroupedPosition() const { return _grouped; }
			bool IsGroup() const { return _group; }
			sup::data::BubbleLayout Layout() const { return sup::data::bubbleLayout(_row, _grouped, _group); }
			// A band across the list, not a bubble: the unread divider, or a call
			// (its Text says which); no menu, no selection.
			bool IsDivider() const
			{
				return _kind == sup::data::MessageKind::Divider || _kind == sup::data::MessageKind::Call;
			}

			// A row from sup.db: keeps it and makes the texts.
			void Fill(const sup::data::MessageRow &row, sup::data::Grouped grouped, bool dayStart, bool group);
			// Its place in its run or its day moved; raises only on a change.
			void SetPlace(sup::data::Grouped grouped, bool dayStart);
			// One line that stands for it where it is answered: its text, caption
			// or name, else its kind's word ("Image").
			Platform::String^ Preview();
			// Its day's title whether it begins the day or not; nullptr: no time (the unread line).
			Platform::String^ Day();
			// Its part in an album of four and more (Data/bubblelayout albumRoles):
			// a Head holds the album's items, oldest first, itself last; a Member
			// is folded away. Raises only on a change.
			void SetAlbum(sup::data::AlbumRole role, const std::vector<MessageItem^> &items);
			sup::data::AlbumRole AlbumRole() const { return _albumRole; }
			const std::vector<MessageItem^> &AlbumItems() const { return _albumItems; }
			// A member's preview, progress or state changed: the holder's mosaic
			// redraws that tile ("Thumb" or "Progress"; the bubble parts design
			// gives every tile its own button and bar).
			void RaiseMember(Platform::String^ property) { Raise(property); }
			// The texts again (a language switch, a new day); raises only on a change.
			void Refresh();
			// The preview's JPEG (ThumbData); raises "Thumb".
			void SetThumb(const std::string &jpeg);
			const std::string &Thumb() const { return _thumb; }
			bool ThumbAsked() const { return _thumbAsked; }
			void MarkThumbAsked() { _thumbAsked = true; }
			void SetProgress(double progress);
			// Text with WhatsApp's markers and links (Data/richtext), made once
			// per row, when a bubble first shows it.
			const sup::data::RichText &Rich();

		private:
			bool MakeTexts();
			void Raise(Platform::String^ name);

			sup::data::MessageRow _row;
			sup::data::MessageKind _kind;
			sup::data::Grouped _grouped;
			bool _dayStart;
			sup::data::AlbumRole _albumRole;
			std::vector<MessageItem^> _albumItems;
			bool _group;
			Platform::String^ _text;
			Platform::String^ _author;
			Platform::String^ _time;
			Platform::String^ _dayTitle;
			Platform::String^ _quoteAuthor;
			Platform::String^ _quoteText;
			Platform::String^ _reactions;
			int _unreadCount;
			double _progress;
			std::string _thumb;
			bool _thumbAsked;
			sup::data::RichText _rich;
			bool _richMade;
		};
	}
}

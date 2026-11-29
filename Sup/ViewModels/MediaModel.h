//
// MediaModel.h
// A chat's media for its info page's media tab and for the viewer (plan U4,
// design §4.4-4.5) - Sup's ChatMediaModel on the UI thread: the last 150
// photos, videos, audio and voice notes (readChatMedia), read again at most
// once a second while sup.db changes (a history sync writes ten times a
// second), applied in place by id (Data/mediagroup diffMedia) so the grid
// and the viewer keep their place.
//
// The tab shows its kinds (SetKinds: photos and videos, or audio and voice
// notes - the media list's pivot) newest first, in groups by month (the month's
// name, with its year when not this one: the media list's heads, clickable to
// the day picker as the chat's days are). The viewer pages through photos and videos only, oldest first, as
// 2.16's ChatMediaPage slid from older to newer. A change to who is in a
// group rebuilds the groups (the grid starts again at its top): media come
// rarely while one looks at them; a download finishing only refills its item.
//
// Previews and download progress come from the core's ThumbData and Progress
// for the items here (the chat's model hears them too). One per page; Close
// cancels the read in flight and unsubscribes. UI thread only.
//

#pragma once

#include <functional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "Data\reader.h"
#include "Data\rows.h"
#include "Services\ControlClient.h"
#include "Services\Format.h"
#include "Services\Localizer.h"
#include "ViewModels\MediaItem.h"

namespace Sup
{
	namespace ViewModels
	{
		class MediaModel
		{
		public:
			static const int kLimit = 150;  // Sup's ChatMediaModel::kLimit

			MediaModel(Services::ControlClient &client, sup::data::Reader &reader, Services::Format &format,
				Services::Localizer &localizer);
			~MediaModel();

			// viewer: photos and videos, oldest first; else the tab's four kinds, newest first.
			void Open(const std::string &jid, bool viewer);
			// The tab's kinds: Visual photos and videos, Sound audio and voice notes, AllKinds both.
			enum Kinds { AllKinds = 0, Visual = 1, Sound = 2 };
			void SetKinds(int kinds) { _kinds = kinds; }
			bool Shows(const sup::data::MediaRow &row) const;
			const std::vector<sup::data::MediaRow> &Rows() const { return _rows; }
			// Safe twice; the destructor calls it.
			void Close();

			// MediaItem^.
			Windows::Foundation::Collections::IObservableVector<Platform::Object^>^ Items() { return _items; }
			// The tab's MediaGroupItem^ (empty for the viewer).
			Windows::Foundation::Collections::IObservableVector<Platform::Object^>^ Groups() { return _groups; }
			bool Loaded() const { return _loaded; }
			int IndexOf(int64_t id) const;
			MediaItem^ Find(int64_t id) const;

			// The preview, once per item (ThumbData follows).
			void RequestThumb(MediaItem^ item);
			// Shows "loading" at once; the core's media.state follows.
			void Download(MediaItem^ item);

			// fn runs after each read; it may unsubscribe inside.
			int Subscribe(std::function<void()> fn);
			void Unsubscribe(int id);

		private:
			MediaModel(const MediaModel &);
			MediaModel &operator=(const MediaModel &);

			void Query();
			void Apply(const std::vector<sup::data::MediaRow> &rows);
			void RebuildGroups();
			Platform::String^ FooterOf(const sup::data::MediaRow &row);
			Platform::String^ GroupTitle(const sup::data::MediaRow &row, int64_t nowMs, int64_t offsetMs,
				Windows::Globalization::DateTimeFormatting::DateTimeFormatter^ month);
			void Notify();

			Services::ControlClient &_client;
			sup::data::Reader &_reader;
			Services::Format &_format;
			Services::Localizer &_localizer;
			sup::data::JobToken _job;
			std::string _jid;
			bool _group;     // the chat is a group: footers name the author
			bool _viewer;
			int _kinds;      // Kinds
			bool _open;
			bool _loaded;
			bool _querying;
			bool _dirty;
			std::vector<sup::data::MediaRow> _rows;  // in the order of _items
			Platform::Collections::Vector<Platform::Object^>^ _items;
			Platform::Collections::Vector<Platform::Object^>^ _groups;
			Windows::UI::Xaml::DispatcherTimer^ _throttle;  // at most one read a second
			Windows::Foundation::EventRegistrationToken _throttleToken;
			std::set<int64_t> _downloadAsked;
			int _changedSubscription;
			int _thumbSubscription;
			int _progressSubscription;
			int _languageSubscription;
			std::vector<std::pair<int, std::function<void()> > > _subscribers;
			int _nextSubscription;
		};
	}
}

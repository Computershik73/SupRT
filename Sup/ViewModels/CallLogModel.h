//
// CallLogModel.h
// The call log (voip plan V4, spec §3.5): sup.db's calls for the main page's
// calls tab and the title's missed calls. Asked on Changed like the contacts
// (ContactListModel): one query at a time, rows read only when the latest seq
// of calls or contacts moved (readCalls) - a history sync's Changed rarely
// touch either. The rows are made anew on every change (one Reset): a call
// log changes a call at a time, and the newest go on top anyway.
//
// The texts depend on the language and on today (the subtitles' times), so
// they are made again on a language switch and on Resume.
//
// The missed count is 2.16's: missed calls after the log was last looked at
// (Settings::CallsSeenMs), which the calls tab moves to now when it shows
// (MarkSeen). Counted in the rows read (the newest kLimit): older ones are
// long seen.
//
// One group can be open (modern Metro §6.2): its panel (CallGroupPanel) is
// inserted after its row, not a Reset - the list moves its neighbours
// itself, the view unrolls the panel (CallHistoryList). A change of the log
// remakes the list and opens again the group with the same newest call, if
// it is still there.
//
// UI thread only; one instance, owned by AppHost.
//

#pragma once

#include <stdint.h>

#include <functional>
#include <utility>
#include <vector>

#include "Data\reader.h"
#include "Data\rows.h"
#include "Services\ControlClient.h"
#include "Services\Format.h"
#include "Services\Localizer.h"
#include "Services\Settings.h"
#include "ViewModels\CallLogItem.h"

namespace Sup
{
	namespace ViewModels
	{
		class CallLogModel
		{
		public:
			CallLogModel(Services::ControlClient &client, Services::Localizer &localizer, Services::Format &format,
				Services::Settings &settings, sup::data::Reader &reader);

			void Start();
			void Resume();

			// CallLogItem^, newest first; after the open one, its CallGroupPanel^.
			Windows::Foundation::Collections::IObservableVector<Platform::Object^>^ Items() { return _items; }
			bool IsLoaded() const { return _epoch >= 0; }
			int MissedUnseen() const;
			// The log was looked at: nothing missed is new any more.
			void MarkSeen();
			// The group in place: Open inserts its panel and makes it the open
			// one - the panel open before stays until Remove (the view rolls it up
			// meanwhile); Remove takes a panel out (gone already: nothing).
			CallGroupPanel^ Open(CallLogItem^ group);
			void Remove(CallGroupPanel^ panel);
			// One call as the opened group's row shows it; a person's info shows
			// their calls with the same rows.
			static CallDetailItem^ Detail(const sup::data::CallRow &c, Sup::Services::Localizer &localizer,
				Sup::Services::Format &format);
			CallGroupPanel^ OpenPanel() const { return _panel; }
			bool IsOpen(CallLogItem^ group) const { return _open != 0 && group->LatestId == _open; }
			// fn runs after every change of the list or the count; it may unsubscribe from inside.
			int Subscribe(std::function<void()> fn);
			void Unsubscribe(int id);

			static const int kLimit = 200;

		private:
			CallLogModel(const CallLogModel &);
			CallLogModel &operator=(const CallLogModel &);

			void Ask();
			void Pump();
			void Apply(const sup::data::CallsResult &r);
			void Fill();
			void Notify();
			// The open group's panel after its own row at index (Open, Fill).
			CallGroupPanel^ OpenAt(unsigned index, CallLogItem^ group);

			Services::ControlClient &_client;
			Services::Localizer &_localizer;
			Services::Format &_format;
			Services::Settings &_settings;
			sup::data::Reader &_reader;
			sup::data::JobToken _job;
			int64_t _epoch;  // -1: nothing loaded yet
			int64_t _seq;
			bool _busy;
			bool _dirty;
			std::vector<sup::data::CallRow> _rows;
			int64_t _open;           // the open group's LatestId; 0 none
			CallGroupPanel^ _panel;  // its panel in _items; nullptr none
			Platform::Collections::Vector<Platform::Object^>^ _items;
			std::vector<std::pair<int, std::function<void()> > > _subscribers;
			int _nextSubscription;
		};
	}
}

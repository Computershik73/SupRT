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

			// CallLogItem^, newest first.
			Windows::Foundation::Collections::IObservableVector<Platform::Object^>^ Items() { return _items; }
			bool IsLoaded() const { return _epoch >= 0; }
			int MissedUnseen() const;
			// The log was looked at: nothing missed is new any more.
			void MarkSeen();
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
			Platform::Collections::Vector<Platform::Object^>^ _items;
			std::vector<std::pair<int, std::function<void()> > > _subscribers;
			int _nextSubscription;
		};
	}
}

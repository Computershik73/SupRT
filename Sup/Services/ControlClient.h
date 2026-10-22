//
// ControlClient.h
// The UI end of Sup's control channel - Sup's ControlClient (sup/src/client/
// controlclient.*) by name and rules: Hello first, one Reply per command, State
// mirrored, Changed coalesced into the models (phase 3).
//
// UI thread only, every member: CoreLink delivers on the UI thread, so there
// is no lock here, and none may be added.
//
// Skeleton: Hello, State, Login, the lifecycle frames (SetForeground,
// Suspend, Resume) and SelfTest. Commands come with their features.
//

#pragma once

#include <stdint.h>

#include <functional>
#include <string>

#include "Services\CoreLink.h"
#include "wire\protocol.h"

namespace Sup
{
	namespace Services
	{
		class ControlClient
		{
		public:
			explicit ControlClient(CoreLink &link);

			void Hello();
			// Connect to WhatsApp (QR flow when not paired); the answer is not
			// waited for - the State that follows says how it goes.
			void Login();
			void SetForeground(bool on);
			void Suspend();
			void Resume();
			// The core's self-test (wire SelfTest). done runs once, on the UI
			// thread: with the report, or with "core: <why>\n" when the core
			// refused it or is not ready. One at a time: a second call while one
			// runs gets "core: self-test running\n" at once.
			void SelfTest(std::function<void(const std::string &report)> done);

			// Hello answered with ok: the core and the UI agree on protocol and schema.
			bool IsReady() const { return _ready; }
			const sup::wire::State &CurrentState() const { return _state; }
			// Set when the core could not be opened or refused the handshake.
			const std::string &Failure() const { return _failure; }
			void Fail(const std::string &why);

			// UI thread; after every State, and on Failure.
			std::function<void()> StateChanged;

		private:
			ControlClient(const ControlClient &);
			ControlClient &operator=(const ControlClient &);

			template <typename T> void Send(const T &message)
			{
				_link.Post(sup::wire::encode(NextReqId(), message));
			}
			uint32_t NextReqId();
			void OnBytes(const std::string &bytes);
			void OnFrame(const sup::wire::Frame &frame);
			void Notify();
			void FinishSelfTest(const std::string &report);

			CoreLink &_link;
			sup::wire::FrameBuffer _buffer;
			sup::wire::State _state;
			std::string _failure;
			uint32_t _nextReqId;
			uint32_t _helloReqId;
			uint32_t _selfTestReqId;  // 0: none running
			std::function<void(const std::string &)> _selfTestDone;
			bool _ready;
		};
	}
}

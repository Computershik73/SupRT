//
// ControlClient.h
// The UI end of Sup's control channel - Sup's ControlClient (sup/src/client/
// controlclient.*) by name and rules: Hello first, one Reply per command, State
// mirrored, Changed coalesced into the models (phase 3).
//
// UI thread only, every member: CoreLink delivers on the UI thread, so there
// is no lock here, and none may be added.
//
// Skeleton: Hello, State, and the lifecycle frames (SetForeground, Suspend,
// Resume). Commands come with their features.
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
			void SetForeground(bool on);
			void Suspend();
			void Resume();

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

			CoreLink &_link;
			sup::wire::FrameBuffer _buffer;
			sup::wire::State _state;
			std::string _failure;
			uint32_t _nextReqId;
			uint32_t _helloReqId;
			bool _ready;
		};
	}
}

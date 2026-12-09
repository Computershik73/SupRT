//
// SrwLock.h
// The app's lock (spec §7.2): a slim reader/writer lock in exclusive mode,
// not std::mutex - MSVC 2013's sits on ConcRT and has no constexpr
// constructor. Held only to copy a few fields, never across work.
//

#pragma once

#include <windows.h>

namespace Sup
{
	namespace Services
	{
		class SrwLock
		{
		public:
			SrwLock() { InitializeSRWLock(&_lock); }
			void Lock() { AcquireSRWLockExclusive(&_lock); }
			void Unlock() { ReleaseSRWLockExclusive(&_lock); }

		private:
			SrwLock(const SrwLock &);
			SrwLock &operator=(const SrwLock &);

			SRWLOCK _lock;
		};

		class SrwGuard
		{
		public:
			explicit SrwGuard(SrwLock &lock) : _lock(lock) { _lock.Lock(); }
			~SrwGuard() { _lock.Unlock(); }

		private:
			SrwGuard(const SrwGuard &);
			SrwGuard &operator=(const SrwGuard &);

			SrwLock &_lock;
		};
	}
}

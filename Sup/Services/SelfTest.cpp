//
// SelfTest.cpp
//

#include "pch.h"
#include "Services\SelfTest.h"

#include <atomic>
#include <exception>
#include <thread>

#include "sqlite3.h"
#include "Platform\AppContainer.h"

using namespace concurrency;

namespace
{
	std::string Line(const char *name, bool ok, const std::string &detail)
	{
		return std::string(name) + (ok ? " ok " : " FAIL ") + detail + "\n";
	}

	std::string CheckThread()
	{
		std::atomic<int> value(0);
		std::thread t([&value]() { value = 42; });
		t.join();
		return Line("app-thread", value == 42, value == 42 ? "joined" : "did not run");
	}

	std::string CheckSqlite()
	{
		return Line("sqlite", true, sqlite3_libversion());
	}

	std::string CheckAppContainer()
	{
		bool inContainer = false;
		unsigned long error = 0;
		if (!Sup::Native::QueryIsAppContainer(inContainer, error))
		{
			return Line("appcontainer", false, "error " + std::to_string(error));
		}
		return Line("appcontainer", true, inContainer ? "yes" : "no");
	}

	std::string Guarded(const char *name, std::string (*check)())
	{
		try
		{
			return check();
		}
		catch (const std::exception &e)
		{
			return Line(name, false, e.what());
		}
		catch (...)
		{
			return Line(name, false, "unknown exception");
		}
	}
}

void Sup::Services::RunAppSelfTest(std::function<void(const std::string &report)> done)
{
	create_task([]() -> std::string
	{
		return Guarded("app-thread", &CheckThread) +
			Guarded("sqlite", &CheckSqlite) +
			Guarded("appcontainer", &CheckAppContainer);
	}).then([done](task<std::string> checks)
	{
		std::string report;
		try
		{
			report = checks.get();
		}
		catch (...)
		{
			report = "app self-test crashed\n";
		}
		done(report);
	}, task_continuation_context::use_current());
}

// supd's toasts (дизайн фона §4): the phone's own notifications, raised from
// this non-packaged SYSTEM process under the app's AUMID - proven on a Lumia
// 930 (the toastprobe spike, then the SupPipeLab bench).
//
// - WinRT by hand: mingw's windows.ui.notifications.h does not compile (a uuid
//   declared twice), and __declspec(uuid) is ignored there, so the few
//   interfaces are raw vtables with their IIDs - taken from the phone SDK's
//   Windows.winmd (ildasm), not from memory.
// - One thread owns it all: RoInitialize(MTA), the factories, every call. The
//   core's dispatch thread only queues (show never blocks on WinRT).
// - One toast per chat: tag (Shared/toasttag.h) + group - a newer message
//   replaces its chat's toast. Removing one is the app's job: the toast
//   history refuses a process without package identity (0x80070490).
// - The app must declare ToastCapable="true", or the phone takes the toast
//   (S_OK) and drops it.
// - The notifier is got when the first toast needs it, not at start: after a
//   reboot SCM starts supd before the notification platform is up
//   (WPN_E_PLATFORM_UNAVAILABLE), and a notifier failed once meant no toast
//   until the next restart. A toast waits for it, tried every 5 s.
// - An empty AUMID (the data folder is not a package's) turns it all off.
#pragma once

#include <condition_variable>
#include <deque>
#include <mutex>
#include <string>
#include <thread>

namespace sup {
namespace supd {

class Toaster {
public:
    explicit Toaster(const std::wstring &aumid);
    ~Toaster();   // drops what is queued, joins the thread

    // Any thread; UTF-8. Queued.
    void show(const std::string &jid, const std::string &title, const std::string &body);

private:
    Toaster(const Toaster &);
    Toaster &operator=(const Toaster &);

    struct Job {
        std::string jid, title, body;
    };
    void loop();

    const std::wstring _aumid;
    std::mutex _m;
    std::condition_variable _cv;
    std::deque<Job> _jobs;   // under _m
    bool _stop;              // under _m
    std::thread _thread;
};

} // namespace supd
} // namespace sup

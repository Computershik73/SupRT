#include "toaster.h"

#include <windows.h>
#include <inspectable.h>
#include <roapi.h>
#include <winstring.h>

#include <cstdio>

#include "toastinfo.h"

namespace sup {
namespace supd {

namespace {

// Windows.Data.Xml.Dom / Windows.UI.Notifications, only the slots used; the
// order of each vtable is the winmd's.
struct IXmlDocumentIO : public IInspectable {
    virtual HRESULT STDMETHODCALLTYPE LoadXml(HSTRING xml) = 0;
};
struct IXmlDocument : public IInspectable {};
struct IToastNotification : public IInspectable {};
struct IToastNotification2 : public IInspectable {
    virtual HRESULT STDMETHODCALLTYPE put_Tag(HSTRING value) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_Tag(HSTRING *value) = 0;
    virtual HRESULT STDMETHODCALLTYPE put_Group(HSTRING value) = 0;
};
struct IToastNotificationFactory : public IInspectable {
    virtual HRESULT STDMETHODCALLTYPE CreateToastNotification(IXmlDocument *content, IToastNotification **value) = 0;
};
struct IToastNotifier : public IInspectable {
    virtual HRESULT STDMETHODCALLTYPE Show(IToastNotification *n) = 0;
};
struct IToastNotificationManagerStatics : public IInspectable {
    virtual HRESULT STDMETHODCALLTYPE CreateToastNotifier(IToastNotifier **result) = 0;
    virtual HRESULT STDMETHODCALLTYPE CreateToastNotifierWithId(HSTRING applicationId, IToastNotifier **result) = 0;
};
struct IToastNotificationHistory : public IInspectable {
    virtual HRESULT STDMETHODCALLTYPE RemoveGroup(HSTRING group) = 0;
    virtual HRESULT STDMETHODCALLTYPE RemoveGroupWithId(HSTRING group, HSTRING applicationId) = 0;
    virtual HRESULT STDMETHODCALLTYPE RemoveGroupedTagWithId(HSTRING tag, HSTRING group, HSTRING applicationId) = 0;
};
struct IToastNotificationManagerStatics2 : public IInspectable {
    virtual HRESULT STDMETHODCALLTYPE get_History(IToastNotificationHistory **value) = 0;
};

const GUID IID_IXmlDocumentIO = {0x6cd0e74e, 0xee65, 0x4489, {0x9e, 0xbf, 0xca, 0x43, 0xe8, 0x7b, 0xa6, 0x37}};
const GUID IID_IXmlDocument = {0xf7f3a506, 0x1e87, 0x42d6, {0xbc, 0xfb, 0xb8, 0xc8, 0x09, 0xfa, 0x54, 0x94}};
const GUID IID_IToastNotification2 = {0x9dfb9fd1, 0x143a, 0x490e, {0x90, 0xbf, 0xb9, 0xfb, 0xa7, 0x13, 0x2d, 0xe7}};
const GUID IID_IToastNotificationFactory = {0x04124b20, 0x82c6, 0x4229, {0xb1, 0x09, 0xfd, 0x9e, 0xd4, 0x66, 0x2b, 0x53}};
const GUID IID_IToastNotificationManagerStatics = {0x50ac103f, 0xd235, 0x4598, {0xbb, 0xef, 0x98, 0xfe, 0x4d, 0x1a, 0x3a, 0xd4}};
const GUID IID_IToastNotificationManagerStatics2 = {0x7ab93c52, 0x0e48, 0x4750, {0xba, 0x9d, 0x1a, 0x41, 0x13, 0x98, 0x18, 0x47}};

// An HSTRING for the length of a call.
class HStr {
public:
    explicit HStr(const std::wstring &s) : _h(NULL) { WindowsCreateString(s.c_str(), (UINT32)s.size(), &_h); }
    ~HStr() { WindowsDeleteString(_h); }
    operator HSTRING() const { return _h; }

private:
    HStr(const HStr &);
    HStr &operator=(const HStr &);
    HSTRING _h;
};

template <class T> void release(T *&p)
{
    if (p) p->Release();
    p = NULL;
}

void report(const char *step, HRESULT hr)
{
    if (FAILED(hr)) printf("supd: toast %s failed: 0x%08lx\n", step, (unsigned long)hr);
}

const wchar_t *const kGroup = L"chats";

} // namespace

Toaster::Toaster(const std::wstring &aumid) : _aumid(aumid), _stop(false)
{
    if (!_aumid.empty()) _thread = std::thread([this] { loop(); });
}

Toaster::~Toaster()
{
    {
        std::lock_guard<std::mutex> lk(_m);
        _stop = true;
    }
    _cv.notify_all();
    if (_thread.joinable()) _thread.join();
}

void Toaster::show(const std::string &jid, const std::string &title, const std::string &body)
{
    if (_aumid.empty()) return;
    Job j;
    j.clear = false;
    j.jid = jid;
    j.title = title;
    j.body = body;
    {
        std::lock_guard<std::mutex> lk(_m);
        _jobs.push_back(j);
    }
    _cv.notify_all();
}

void Toaster::clear(const std::string &jid)
{
    if (_aumid.empty()) return;
    Job j;
    j.clear = true;
    j.jid = jid;
    {
        std::lock_guard<std::mutex> lk(_m);
        _jobs.push_back(j);
    }
    _cv.notify_all();
}

void Toaster::loop()
{
    HRESULT hr = RoInitialize(RO_INIT_MULTITHREADED);
    report("RoInitialize", hr);
    if (FAILED(hr)) return;

    IToastNotificationFactory *factory = NULL;
    IToastNotificationManagerStatics *manager = NULL;
    IToastNotificationManagerStatics2 *manager2 = NULL;
    IToastNotifier *notifier = NULL;
    IToastNotificationHistory *history = NULL;
    report("factory", RoGetActivationFactory(HStr(L"Windows.UI.Notifications.ToastNotification"),
                                             IID_IToastNotificationFactory, (void **)&factory));
    report("manager", RoGetActivationFactory(HStr(L"Windows.UI.Notifications.ToastNotificationManager"),
                                             IID_IToastNotificationManagerStatics, (void **)&manager));
    if (manager) {
        report("notifier", manager->CreateToastNotifierWithId(HStr(_aumid), &notifier));
        if (SUCCEEDED(manager->QueryInterface(IID_IToastNotificationManagerStatics2, (void **)&manager2)))
            report("history", manager2->get_History(&history));
    }

    for (;;) {
        Job j;
        {
            std::unique_lock<std::mutex> lk(_m);
            _cv.wait(lk, [this] { return _stop || !_jobs.empty(); });
            if (_stop) break;
            j = _jobs.front();
            _jobs.pop_front();
        }
        const std::wstring tag = toastTag(j.jid);
        if (j.clear) {
            if (history) report("clear", history->RemoveGroupedTagWithId(HStr(tag), HStr(kGroup), HStr(_aumid)));
            continue;
        }
        if (!factory || !notifier) continue;
        IInspectable *inspectable = NULL;
        IXmlDocumentIO *io = NULL;
        IXmlDocument *doc = NULL;
        IToastNotification *toast = NULL;
        IToastNotification2 *toast2 = NULL;
        hr = RoActivateInstance(HStr(L"Windows.Data.Xml.Dom.XmlDocument"), &inspectable);
        if (SUCCEEDED(hr)) hr = inspectable->QueryInterface(IID_IXmlDocumentIO, (void **)&io);
        if (SUCCEEDED(hr)) hr = io->LoadXml(HStr(toastXml(j.title, j.body, j.jid)));
        if (SUCCEEDED(hr)) hr = io->QueryInterface(IID_IXmlDocument, (void **)&doc);
        if (SUCCEEDED(hr)) hr = factory->CreateToastNotification(doc, &toast);
        if (SUCCEEDED(hr) && SUCCEEDED(toast->QueryInterface(IID_IToastNotification2, (void **)&toast2))) {
            toast2->put_Tag(HStr(tag));    // a newer message replaces its chat's toast
            toast2->put_Group(HStr(kGroup));
        }
        if (SUCCEEDED(hr)) hr = notifier->Show(toast);
        report("show", hr);
        if (SUCCEEDED(hr)) printf("supd: toast shown, tag %ls\n", tag.c_str());
        release(toast2);
        release(toast);
        release(doc);
        release(io);
        release(inspectable);
    }

    release(history);
    release(notifier);
    release(manager2);
    release(manager);
    release(factory);
    RoUninitialize();
}

} // namespace supd
} // namespace sup

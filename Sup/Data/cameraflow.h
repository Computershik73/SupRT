#pragma once

// Our camera in a call (spec 2026-11-27-state-machine-design.md §5.2):
// CallVideo's camera steps as a state machine (Data/hsm.h), host-tested in
// tst_cameraflow. Every step of MediaCapture is asynchronous, and a stop or a
// switch comes whenever the user taps: it was flags (starting, recording,
// restarting, stopped, afterStart, ready...) checked at every step, and a stop
// under a start in flight closed the device under it - a null read and the app
// gone (2026-11-18). Here a step in flight is a state, and a stop or a start
// that comes meanwhile is deferred until the step is over.
//
// Root                     the preview's element: kept (Element)
// ├─ Off            entry: the device let go          Start -> Opening
// ├─ Opening        entry: open                       Opened -> Starting; failed -> Off
// └─ Open           the device open; the preview while an element is there
//    ├─ Starting    entry: a new recording            ok -> Recording; not -> Still
//    ├─ Recording   Stop -> ClosingRecord; another Start -> closed, then that one
//    │  └─ KeyHeld  a keyframe asked < 2 s after the last restart: waits the rest
//    ├─ Restarting  entry: the recording stopped (a new encoder starts with an IDR)
//    ├─ Still       open, not recording (it did not start): the preview only
//    └─ Closing     a Start waits
//       ├─ ClosingRecord   entry: the recording stopped
//       └─ ClosingPreview  entry: the preview stopped    -> Off
//
// Start and Stop are deferred in Opening, Starting and Restarting. WinRT 8.1
// cannot ask the encoder for an IDR, so a keyframe request restarts the
// recording - at most once in 2 s; one in those 2 s waits for them (KeyHeld)
// rather than being dropped: baileys asks once and sends nothing until an
// IDR comes (CallVideo.h).
//
// Plain C++11, no WinRT. UI thread.

#include <stdint.h>

#include <string>

#include "Data/hsm.h"

namespace sup { namespace data {

// What the camera does (CallVideo over MediaCapture). Each asynchronous step
// answers on the UI thread with the event named.
class CameraPorts
{
public:
    virtual ~CameraPorts() {}
    virtual void open(const std::string &callId, bool front) = 0;  // -> opened / openFailed
    virtual void startRecord() = 0;     // -> recordStarted(ok)
    virtual void stopRecord() = 0;      // -> recordStopped
    virtual bool startPreview() = 0;    // into the element; false: it did not start (logged)
    virtual void stopPreview() = 0;     // -> previewStopped
    virtual void detachPreview() = 0;   // stopped for an element that goes; nothing answers
    virtual void release() = 0;         // the device let go (also when none is open)
    virtual bool keyWanted() = 0;       // baileys still waits for an IDR
    virtual uint64_t nowMs() = 0;
};

struct CameraEvent
{
    int sig;
    std::string callId;
    bool on;  // Start: front; RecordStarted: ok; Element: present
    CameraEvent() : sig(0), on(false) {}
    explicit CameraEvent(int s) : sig(s), on(false) {}
};

class CameraFlow : public sup::hsm::Machine<CameraFlow, CameraEvent>
{
public:
    enum Sig { Start, Stop, Opened, OpenFailed, RecordStarted, RecordStopped, PreviewStopped, Key, KeyRetry, Element };
    static const int kRestartGapMs = 2000;

    explicit CameraFlow(CameraPorts &ports);

    void startCamera(const std::string &callId, bool front);
    void stopCamera() { dispatch(CameraEvent(Stop)); }
    void opened() { dispatch(CameraEvent(Opened)); }
    void openFailed() { dispatch(CameraEvent(OpenFailed)); }
    void recordStarted(bool ok);
    void recordStopped() { dispatch(CameraEvent(RecordStopped)); }
    void previewStopped() { dispatch(CameraEvent(PreviewStopped)); }
    void key(const std::string &callId);
    void element(bool present);

    const std::string &callId() const { return _callId; }
    bool front() const { return _front; }
    bool previewing() const { return _previewing; }

    static Ret Root(CameraFlow &me, const CameraEvent &e);
    static Ret Off(CameraFlow &me, const CameraEvent &e);
    static Ret Opening(CameraFlow &me, const CameraEvent &e);
    static Ret Open(CameraFlow &me, const CameraEvent &e);
    static Ret Starting(CameraFlow &me, const CameraEvent &e);
    static Ret Recording(CameraFlow &me, const CameraEvent &e);
    static Ret KeyHeld(CameraFlow &me, const CameraEvent &e);
    static Ret Restarting(CameraFlow &me, const CameraEvent &e);
    static Ret Still(CameraFlow &me, const CameraEvent &e);
    static Ret Closing(CameraFlow &me, const CameraEvent &e);
    static Ret ClosingRecord(CameraFlow &me, const CameraEvent &e);
    static Ret ClosingPreview(CameraFlow &me, const CameraEvent &e);

private:
    bool same(const CameraEvent &e) const { return e.callId == _callId && e.on == _front; }
    void showPreview();

    CameraPorts &_ports;
    std::string _callId;
    bool _front;
    bool _element;     // an element to preview into
    bool _previewing;
    uint64_t _lastRestart;
    int _keyWait;      // KeyHeld's rest of the 2 s, ms
};

}} // namespace sup::data

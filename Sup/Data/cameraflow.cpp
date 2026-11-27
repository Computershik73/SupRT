#include "Data/cameraflow.h"

namespace sup { namespace data {

CameraFlow::CameraFlow(CameraPorts &ports)
    : Machine(&Off), _ports(ports), _front(false), _element(false), _previewing(false), _lastRestart(0), _keyWait(0)
{
    name(&Root, "Root");
    name(&Off, "Off");
    name(&Opening, "Opening");
    name(&Open, "Open");
    name(&Starting, "Starting");
    name(&Recording, "Recording");
    name(&KeyHeld, "KeyHeld");
    name(&Restarting, "Restarting");
    name(&Still, "Still");
    name(&Closing, "Closing");
    name(&ClosingRecord, "ClosingRecord");
    name(&ClosingPreview, "ClosingPreview");
}

void CameraFlow::startCamera(const std::string &callId, bool front)
{
    CameraEvent e(Start);
    e.callId = callId;
    e.on = front;
    dispatch(e);
}

void CameraFlow::recordStarted(bool ok)
{
    CameraEvent e(RecordStarted);
    e.on = ok;
    dispatch(e);
}

void CameraFlow::key(const std::string &callId)
{
    CameraEvent e(Key);
    e.callId = callId;
    dispatch(e);
}

void CameraFlow::element(bool present)
{
    CameraEvent e(Element);
    e.on = present;
    dispatch(e);
}

void CameraFlow::showPreview()
{
    // Once per camera, and only once it is open: a preview started on a capture
    // still opening, then again by the camera's own start, threw
    // MF_E_INVALIDREQUEST at the call (2026-11-18).
    if (_element && !_previewing)
        _previewing = _ports.startPreview();
}

CameraFlow::Ret CameraFlow::Root(CameraFlow &me, const CameraEvent &e)
{
    switch (e.sig)
    {
    case Element:
        me._element = e.on;
        return me.handled();
    default:
        return me.super(0);
    }
}

CameraFlow::Ret CameraFlow::Off(CameraFlow &me, const CameraEvent &e)
{
    switch (e.sig)
    {
    case sup::hsm::Entry:
        me._previewing = false;
        me._ports.release();
        return me.handled();
    case Start:
        me._callId = e.callId;
        me._front = e.on;
        return me.tran(&Opening);
    default:
        return me.super(&Root);
    }
}

CameraFlow::Ret CameraFlow::Opening(CameraFlow &me, const CameraEvent &e)
{
    switch (e.sig)
    {
    case sup::hsm::Entry:
        me._lastRestart = 0;  // a new camera's first request restarts at once
        me._ports.open(me._callId, me._front);
        return me.handled();
    case Opened:
        return me.tran(&Starting);
    case OpenFailed:
        return me.tran(&Off);  // the call stays a voice call
    case Start:
    case Stop:
        return me.defer();
    default:
        return me.super(&Root);
    }
}

CameraFlow::Ret CameraFlow::Open(CameraFlow &me, const CameraEvent &e)
{
    switch (e.sig)
    {
    case sup::hsm::Entry:
        me.showPreview();
        return me.handled();
    case Element:
        me._element = e.on;
        if (e.on)
        {
            me.showPreview();
        }
        else if (me._previewing)
        {
            // The preview stops before its element lets go of it (CallVideo.h).
            me._previewing = false;
            me._ports.detachPreview();
        }
        return me.handled();
    default:
        return me.super(&Root);
    }
}

CameraFlow::Ret CameraFlow::Starting(CameraFlow &me, const CameraEvent &e)
{
    switch (e.sig)
    {
    case sup::hsm::Entry:
        me._ports.startRecord();
        return me.handled();
    case RecordStarted:
        return me.tran(e.on ? &Recording : &Still);
    case Start:
    case Stop:
        return me.defer();
    case Key:
        return me.handled();  // a new recording: its first unit is an IDR
    default:
        return me.super(&Open);
    }
}

CameraFlow::Ret CameraFlow::Recording(CameraFlow &me, const CameraEvent &e)
{
    switch (e.sig)
    {
    case Stop:
        return me.tran(&ClosingRecord);
    case Start:
        if (me.same(e))
            return me.handled();
        me.post(e);  // the other camera, once this one is closed (Closing defers it)
        return me.tran(&ClosingRecord);
    case Key:
    {
        if (e.callId != me._callId || !me._ports.keyWanted())
            return me.handled();
        const uint64_t since = me._ports.nowMs() - me._lastRestart;
        if (me._lastRestart == 0 || since >= static_cast<uint64_t>(kRestartGapMs))
            return me.tran(&Restarting);
        me._keyWait = kRestartGapMs - static_cast<int>(since);
        return me.tran(&KeyHeld);
    }
    default:
        return me.super(&Open);
    }
}

CameraFlow::Ret CameraFlow::KeyHeld(CameraFlow &me, const CameraEvent &e)
{
    switch (e.sig)
    {
    case sup::hsm::Entry:
        me.after(me._keyWait, KeyRetry);
        return me.handled();
    case Key:
        return me.handled();  // waiting already
    case KeyRetry:
        // An IDR of the encoder's own may have answered it meanwhile.
        return me.tran(me._ports.keyWanted() ? &Restarting : &Recording);
    default:
        return me.super(&Recording);
    }
}

CameraFlow::Ret CameraFlow::Restarting(CameraFlow &me, const CameraEvent &e)
{
    switch (e.sig)
    {
    case sup::hsm::Entry:
        me._lastRestart = me._ports.nowMs();
        me._ports.stopRecord();
        return me.handled();
    case RecordStopped:
        return me.tran(&Starting);
    case Start:
    case Stop:
        return me.defer();
    case Key:
        return me.handled();
    default:
        return me.super(&Open);
    }
}

CameraFlow::Ret CameraFlow::Still(CameraFlow &me, const CameraEvent &e)
{
    switch (e.sig)
    {
    case Stop:
        return me.tran(&ClosingPreview);
    case Start:
        if (me.same(e))
            return me.handled();
        me.post(e);
        return me.tran(&ClosingPreview);
    case Key:
        return me.handled();
    default:
        return me.super(&Open);
    }
}

CameraFlow::Ret CameraFlow::Closing(CameraFlow &me, const CameraEvent &e)
{
    switch (e.sig)
    {
    case Start:
        return me.defer();
    case Stop:
    case Key:
        return me.handled();
    case Element:
        me._element = e.on;  // the device goes: no new preview, the stop takes the old one
        return me.handled();
    default:
        return me.super(&Open);
    }
}

CameraFlow::Ret CameraFlow::ClosingRecord(CameraFlow &me, const CameraEvent &e)
{
    switch (e.sig)
    {
    case sup::hsm::Entry:
        me._ports.stopRecord();
        return me.handled();
    case RecordStopped:
        return me.tran(&ClosingPreview);
    default:
        return me.super(&Closing);
    }
}

CameraFlow::Ret CameraFlow::ClosingPreview(CameraFlow &me, const CameraEvent &e)
{
    switch (e.sig)
    {
    case sup::hsm::Entry:
        if (me._previewing)
        {
            me._previewing = false;
            me._ports.stopPreview();
        }
        else
        {
            me.post(CameraEvent(PreviewStopped));  // none to stop (never shown): a stop would throw
        }
        return me.handled();
    case PreviewStopped:
        return me.tran(&Off);
    default:
        return me.super(&Closing);
    }
}

}} // namespace sup::data

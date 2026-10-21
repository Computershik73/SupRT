#include "host/corehost.h"

#include <exception>
#include <utility>

#include "host/selftest.h"

namespace sup::host {

CoreHost::CoreHost(CoreConfig config, sup_frame_fn fn, void *ctx)
    : config_(std::move(config)), fn_(fn), ctx_(ctx)
{
}

CoreHost::~CoreHost()
{
    stop();
}

bool CoreHost::post(const unsigned char *frame, unsigned len)
{
    std::string bytes(reinterpret_cast<const char *>(frame), len);
    return dispatcher_.post([this, bytes = std::move(bytes)] { onBytes(bytes); });
}

void CoreHost::stop()
{
    dispatcher_.stop();
    // The self-test may still be in its TLS check (up to its 15 s deadline);
    // its report is dropped - the dispatcher no longer takes posts.
    if (selfTest_.joinable())
        selfTest_.join();
}

void CoreHost::onBytes(const std::string &bytes)
{
    try {
        buffer_.append(bytes.data(), bytes.size());
        wire::Frame frame;
        while (buffer_.next(&frame))
            onFrame(frame);
    } catch (const std::exception &) {
        // A malformed frame: Sup closes that client's connection. In-process
        // there is one client and no connection, so the stream starts over.
        buffer_ = wire::FrameBuffer();
    }
}

void CoreHost::onFrame(const wire::Frame &frame)
{
    wire::Reply reply;
    if (frame.type == wire::Type::Hello) {
        wire::Hello hello;
        wire::decode(frame.body, hello);
        if (hello.protocol != wire::kProtocolVersion || hello.schema != wire::kSchemaVersion) {
            reply.code = wire::ErrorCode::VersionMismatch;
            reply.error = "version mismatch";
            emit(wire::encode(frame.reqId, reply));
            return;
        }
        greeted_ = true;
        emit(wire::encode(frame.reqId, reply));
        emit(wire::encode(0, state_));  // Sup's rule: State right after the handshake
        return;
    }
    if (!greeted_) {
        reply.code = wire::ErrorCode::BadRequest;
        reply.error = "Hello first";
    } else if (frame.type == wire::Type::SelfTest) {
        if (selfTestRunning_) {
            reply.code = wire::ErrorCode::BadRequest;
            reply.error = "self-test running";
        } else {
            emit(wire::encode(frame.reqId, reply));
            startSelfTest(frame.reqId);
            return;
        }
    } else {
        reply.code = wire::ErrorCode::NotImplemented;
    }
    emit(wire::encode(frame.reqId, reply));
}

void CoreHost::startSelfTest(uint32_t reqId)
{
    selfTestRunning_ = true;
    if (selfTest_.joinable())
        selfTest_.join();  // the previous run, finished: its report is out
    selfTest_ = std::thread([this, reqId] {
        std::string text;
        try {
            text = runSelfTest(config_.caFile);
        } catch (...) {
            text = "self-test crashed\n";
        }
        dispatcher_.post([this, reqId, text] {
            selfTestRunning_ = false;
            wire::SelfTestReport report;
            report.text = text;
            emit(wire::encode(reqId, report));
        });
    });
}

void CoreHost::emit(const std::string &frame)
{
    fn_(ctx_, reinterpret_cast<const unsigned char *>(frame.data()), static_cast<unsigned>(frame.size()));
}

}  // namespace sup::host

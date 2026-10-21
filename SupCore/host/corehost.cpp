#include "host/corehost.h"

#include <exception>
#include <utility>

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
    } else {
        reply.code = wire::ErrorCode::NotImplemented;
    }
    emit(wire::encode(frame.reqId, reply));
}

void CoreHost::emit(const std::string &frame)
{
    fn_(ctx_, reinterpret_cast<const unsigned char *>(frame.data()), static_cast<unsigned>(frame.size()));
}

}  // namespace sup::host

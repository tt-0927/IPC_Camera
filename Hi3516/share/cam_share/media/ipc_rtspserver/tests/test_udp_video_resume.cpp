/** UDP 大帧发送遇到 EAGAIN 后的续发、定时器与生命周期回归测试。 */
#include "net/connection.h"
#include "rtsp/session.h"
#include "server_impl.h"
#include "support/time.h"
#include "test_support.h"

#include <cerrno>
#include <chrono>
#include <cstring>
#include <thread>
#include <vector>
#include <sys/socket.h>
#include <unistd.h>

using namespace ipc_rtsp;
using namespace ipc_rtsp::detail;

namespace
{
// UNIX 数据报 socket 能稳定触发发送端 EAGAIN，避免依赖真实网卡队列大小。
bool DatagramPair(int pair[2])
{
    if (::socketpair(AF_UNIX, SOCK_DGRAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0, pair) != 0)
    {
        return false;
    }
    const int bytes = 4096;
    return ::setsockopt(pair[0], SOL_SOCKET, SO_SNDBUF, &bytes, sizeof bytes) == 0;
}

std::vector<std::uint8_t> Nal(Codec codec, std::size_t size)
{
    std::vector<std::uint8_t> bytes(size);
    for (std::size_t i = 0; i < size; ++i)
    {
        bytes[i] = static_cast<std::uint8_t>(1 + i % 251);
    }
    bytes[0] = codec == Codec::H264 ? 0x65 : 0x26;
    if (codec == Codec::H265)
    {
        bytes[1] = 1;
    }
    return bytes;
}

struct Capture
{
    std::vector<std::uint8_t> nal;
    std::uint16_t sequence = 0;
    std::uint32_t packets = 0;
    int starts = 0;
    int ends = 0;
    int markers = 0;
    std::vector<std::uint32_t> timestamps;

    void Drain(int fd, Codec codec)
    {
        std::uint8_t packet[2048];
        ssize_t n = 0;
        while ((n = ::recv(fd, packet, sizeof packet, MSG_DONTWAIT)) > 0)
        {
            RTSP_CHECK(n >= 15);
            const std::uint16_t seq = static_cast<std::uint16_t>((packet[2] << 8) | packet[3]);
            RTSP_CHECK_EQ(seq, sequence++);
            ++packets;
            const std::uint32_t timestamp = (static_cast<std::uint32_t>(packet[4]) << 24) | (static_cast<std::uint32_t>(packet[5]) << 16) |
                                            (static_cast<std::uint32_t>(packet[6]) << 8) | packet[7];
            timestamps.push_back(timestamp);
            const std::uint8_t *payload = packet + 12;
            const bool fragmented = codec == Codec::H264 ? (payload[0] & 31) == 28 : ((payload[0] >> 1) & 63) == 49;
            if (!fragmented)
            {
                nal.insert(nal.end(), payload, payload + n - 12);
                ++starts;
                ++ends;
            }
            else
            {
                const std::size_t head = codec == Codec::H264 ? 2 : 3;
                const std::uint8_t fu = payload[head - 1];
                if (fu & 0x80)
                {
                    ++starts;
                    nal.push_back(codec == Codec::H264 ? (payload[0] & 0xe0) | (fu & 31) : (payload[0] & 0x81) | ((fu & 63) << 1));
                    if (codec == Codec::H265)
                    {
                        nal.push_back(payload[1]);
                    }
                }
                if (fu & 0x40)
                {
                    ++ends;
                }
                RTSP_CHECK((fu & 0xc0) != 0xc0);
                RTSP_CHECK(!(packet[1] & 0x80) || (fu & 0x40));
                nal.insert(nal.end(), payload + head, payload + n - 12);
            }
            markers += (packet[1] >> 7);
        }
    }
};

void CheckNalResume(Codec codec, std::size_t size)
{
    int pair[2];
    RTSP_CHECK(DatagramPair(pair));
    std::unique_ptr<RtpSender> sender(RtpSender::CreateUdp(pair[0], 0x12345678, 96, 90000, 0, codec, 1200));
    RTSP_CHECK(sender != nullptr);
    const std::vector<std::uint8_t> nal = Nal(codec, size);
    std::size_t offset = 0;
    std::size_t retries = 0;
    Capture capture;
    while (offset < nal.size())
    {
        const std::size_t before = offset;
        const std::uint16_t seq = sender->NextSequence();
        const Result result = sender->SendNalNext(nal.data(), nal.size(), 123456, true, &offset);
        if (!result.ok())
        {
            RTSP_CHECK_EQ(result.sys_errno, EAGAIN);
            RTSP_CHECK_EQ(offset, before);
            RTSP_CHECK_EQ(sender->NextSequence(), seq);
            ++retries;
            capture.Drain(pair[1], codec);
            if (result.sys_errno != EAGAIN || retries > size)
            {
                break;
            }
        }
    }
    capture.Drain(pair[1], codec);
    RTSP_CHECK(capture.nal == nal);
    RTSP_CHECK_EQ(capture.starts, 1);
    RTSP_CHECK_EQ(capture.ends, 1);
    RTSP_CHECK_EQ(capture.markers, 1);
    RTSP_CHECK_EQ(sender->PacketCount(), capture.packets);
    for (std::uint32_t timestamp : capture.timestamps)
    {
        RTSP_CHECK_EQ(timestamp, 123456u);
    }
    RTSP_CHECK(size < 10000 || retries > 0);
    ::close(pair[1]);
}

PendingFrame Frame(std::size_t size, std::uint64_t sequence, bool key = true)
{
    const std::vector<std::uint8_t> nal = Nal(Codec::H265, size);
    std::uint8_t *bytes = new std::uint8_t[size + 4];
    std::memcpy(bytes, "\0\0\0\1", 4);
    std::memcpy(bytes + 4, nal.data(), size);
    if (!key)
    {
        bytes[4] = 0x02;
    }
    PendingFrame frame;
    frame.frame.data = std::shared_ptr<const std::uint8_t>(bytes, std::default_delete<std::uint8_t[]>());
    frame.frame.size = size + 4;
    frame.bytes = size + 4;
    frame.meta.codec = Codec::H265;
    frame.meta.pts_us = 1000000 + sequence * 33333;
    frame.meta.has_pts = true;
    frame.info = AnalyzeFrame(Codec::H265, frame.frame.data.get(), frame.frame.size, key);
    frame.sequence = sequence;
    return frame;
}

struct ConnectionEnv
{
    ServerImpl server;
    EventLoop loop;
    std::unique_ptr<Connection> conn;
    int control = -1;
    int receive = -1;

    bool Init()
    {
        ServerConfig config;
        StreamConfig stream;
        stream.codec = Codec::H265;
        std::vector<StreamConfig> streams(2, stream);
        streams[1].id = StreamId::Sub;
        streams[1].path = "Streaming/Channels/102";
        if (!server.Configure(config, streams).ok() || !loop.Init().ok())
        {
            return false;
        }
        int media[2], pair[2];
        if (!DatagramPair(media) || ::socketpair(AF_UNIX, SOCK_STREAM | SOCK_NONBLOCK, 0, pair) != 0)
        {
            return false;
        }
        receive = media[1];
        control = pair[1];
        conn.reset(new Connection(&server, &loop, pair[0], "127.0.0.1", 1234));
        TrackRuntime *track = conn->session().Track(StreamId::Main, kTrackVideo);
        track->kind = TransportKind::Udp;
        track->playing = true;
        track->sender.reset(RtpSender::CreateUdp(media[0], 123, 96, 90000, 0, Codec::H265, 1200));
        track->subscriber.reset(new Subscriber(8, 1024 * 1024));
        track->subscriber->Activate();
        track->subscriber->SetState(SubscriberState::Streaming);
        return track->sender != nullptr;
    }

    TrackRuntime &Track()
    {
        return *conn->session().Find(StreamId::Main, kTrackVideo);
    }

    ~ConnectionEnv()
    {
        if (conn)
        {
            conn->Close(DisconnectReason::ConnectionClosed);
        }
        if (control >= 0)
            ::close(control);
        if (receive >= 0)
            ::close(receive);
    }
};
} // namespace

RTSP_TEST_CASE(udp_nal_resume_preserves_payload_sequence_and_fu_boundaries)
{
    for (Codec codec : { Codec::H264, Codec::H265 })
    {
        for (std::size_t size : { 1200u, 1201u, 2396u, 600000u })
        {
            CheckNalResume(codec, size);
        }
    }
}

RTSP_TEST_CASE(udp_whole_nal_failure_explains_contiguous_sequence_without_fu_end)
{
    int pair[2];
    RTSP_CHECK(DatagramPair(pair));
    std::unique_ptr<RtpSender> sender(RtpSender::CreateUdp(pair[0], 123, 96, 90000, 0, Codec::H265, 1200));
    const auto nal = Nal(Codec::H265, 600000);
    RTSP_CHECK_EQ(sender->SendNal(nal.data(), nal.size(), 1, true).sys_errno, EAGAIN);
    Capture capture;
    capture.Drain(pair[1], Codec::H265);
    RTSP_CHECK_EQ(capture.starts, 1);
    RTSP_CHECK_EQ(capture.ends, 0);
    RTSP_CHECK_EQ(capture.markers, 0);
    RTSP_CHECK_EQ(sender->PacketCount(), capture.packets);
    ::close(pair[1]);
}

RTSP_TEST_CASE(udp_connection_retains_frame_until_timer_finishes_without_new_input)
{
    ConnectionEnv env;
    const bool ready = env.Init();
    RTSP_CHECK(ready);
    if (!ready)
        return;
    PendingFrame frame = Frame(600000, 1);
    std::weak_ptr<const std::uint8_t> retained = frame.frame.data;
    RTSP_CHECK(env.Track().subscriber->Enqueue(frame));
    frame = PendingFrame();
    env.conn->FlushMedia();
    RTSP_CHECK(!retained.expired());
    RTSP_CHECK(env.Track().udp_pending.pending.frame.data != nullptr);

    // 只运行事件循环，不再投递媒体；末尾只能靠续发定时器送达。
    std::thread worker(
        [&env]()
        {
            env.loop.Run();
        });
    Capture capture;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(3);
    while (capture.ends == 0 && std::chrono::steady_clock::now() < deadline)
    {
        capture.Drain(env.receive, Codec::H265);
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    env.loop.Stop();
    worker.join();
    capture.Drain(env.receive, Codec::H265);
    RTSP_CHECK(capture.nal == Nal(Codec::H265, 600000));
    RTSP_CHECK_EQ(capture.starts, 1);
    RTSP_CHECK_EQ(capture.ends, 1);
    RTSP_CHECK_EQ(capture.markers, 1);
    RTSP_CHECK_EQ(env.conn->stats().dropped_frames, 0u);
    RTSP_CHECK(retained.expired());
}

RTSP_TEST_CASE(udp_timeout_discards_dependents_and_waits_for_keyframe)
{
    ConnectionEnv env;
    const bool ready = env.Init();
    RTSP_CHECK(ready);
    if (!ready)
        return;
    RTSP_CHECK(env.Track().subscriber->Enqueue(Frame(600000, 1)));
    env.conn->FlushMedia();
    RTSP_CHECK(env.Track().subscriber->Enqueue(Frame(120, 2, false)));
    env.Track().udp_pending.deadline_ms = 0;
    env.conn->FlushMedia();
    RTSP_CHECK(!env.Track().udp_pending.pending.frame.data);
    RTSP_CHECK_EQ(env.Track().subscriber->frames(), 0u);
    RTSP_CHECK_EQ(env.Track().last_live_sequence, 0u);
    RTSP_CHECK(env.Track().subscriber->state() == SubscriberState::WaitStart);
    RTSP_CHECK_EQ(env.conn->stats().dropped_frames, 1u);
    RTSP_CHECK(env.Track().subscriber->Enqueue(Frame(120, 3, false)));
    env.conn->FlushMedia();
    RTSP_CHECK(!env.Track().udp_pending.pending.frame.data);
}

RTSP_TEST_CASE(udp_pause_and_teardown_release_pending_frame)
{
    ConnectionEnv env;
    const bool ready = env.Init();
    RTSP_CHECK(ready);
    if (!ready)
        return;
    RTSP_CHECK(env.Track().subscriber->Enqueue(Frame(600000, 1)));
    env.conn->FlushMedia();
    std::weak_ptr<const std::uint8_t> retained = env.Track().udp_pending.pending.frame.data;
    RTSP_CHECK(!retained.expired());
    RTSP_CHECK(env.conn->PauseTrack(StreamId::Main, kTrackVideo).ok());
    RTSP_CHECK(retained.expired());
    env.conn->TeardownTracks();
    RTSP_CHECK(env.conn->session().tracks().empty());
    env.conn.reset();
    env.loop.AddTimer(NowMonotonicMs() + 5,
                      [&env]()
                      {
                          env.loop.Stop();
                      });
    env.loop.Run();
}

RTSP_TEST_CASE(udp_multi_nal_frame_sets_marker_only_after_last_nal)
{
    ConnectionEnv env;
    const bool ready = env.Init();
    RTSP_CHECK(ready);
    if (!ready)
        return;
    PendingFrame frame = Frame(600000, 1);
    const auto tail = Nal(Codec::H265, 80);
    std::uint8_t *combined = new std::uint8_t[frame.frame.size + 4 + tail.size()];
    std::memcpy(combined, frame.frame.data.get(), frame.frame.size);
    std::memcpy(combined + frame.frame.size, "\0\0\0\1", 4);
    std::memcpy(combined + frame.frame.size + 4, tail.data(), tail.size());
    frame.frame.data = std::shared_ptr<const std::uint8_t>(combined, std::default_delete<std::uint8_t[]>());
    frame.frame.size += 4 + tail.size();
    frame.bytes = frame.frame.size;
    frame.info = AnalyzeFrame(Codec::H265, frame.frame.data.get(), frame.frame.size, true);
    RTSP_CHECK(env.Track().subscriber->Enqueue(frame));
    Capture capture;
    for (int i = 0; i < 1000; ++i)
    {
        env.Track().udp_next_send_ms = 0;
        env.conn->FlushMedia();
        capture.Drain(env.receive, Codec::H265);
        if (!env.Track().udp_pending.pending.frame.data && env.Track().subscriber->frames() == 0)
            break;
    }
    auto expected = Nal(Codec::H265, 600000);
    expected.insert(expected.end(), tail.begin(), tail.end());
    RTSP_CHECK(capture.nal == expected);
    RTSP_CHECK_EQ(capture.starts, 2);
    RTSP_CHECK_EQ(capture.ends, 2);
    RTSP_CHECK_EQ(capture.markers, 1);
    for (std::uint32_t timestamp : capture.timestamps)
    {
        RTSP_CHECK_EQ(timestamp, capture.timestamps.front());
    }
}

RTSP_TEST_CASE(udp_replay_finishes_current_frame_before_next_replay_or_live_frame)
{
    ConnectionEnv env;
    const bool ready = env.Init();
    RTSP_CHECK(ready);
    if (!ready)
        return;
    std::shared_ptr<GopStorage> storage(new GopStorage());
    storage->frames.push_back(Frame(600000, 1));
    storage->frames.push_back(Frame(120, 2, false));
    GopSnapshot snapshot;
    snapshot.storage = storage;
    snapshot.epoch = env.server.hub(StreamId::Main)->gop_epoch();
    snapshot.replay_end_index = 2;
    snapshot.replay_end_sequence = 2;
    env.Track().reader.Attach(snapshot);
    env.Track().last_live_sequence = 2;
    RTSP_CHECK(env.Track().subscriber->Enqueue(Frame(120, 3, false)));
    env.conn->FlushMedia();
    RTSP_CHECK(env.Track().udp_pending.pending.frame.data != nullptr);
    RTSP_CHECK_EQ(env.Track().subscriber->frames(), 1u);

    Capture capture;
    for (int i = 0; i < 1000; ++i)
    {
        capture.Drain(env.receive, Codec::H265);
        env.Track().udp_next_send_ms = 0;
        env.conn->FlushMedia();
        if (!env.Track().reader.attached() && !env.Track().udp_pending.pending.frame.data && env.Track().subscriber->frames() == 0)
            break;
    }
    capture.Drain(env.receive, Codec::H265);
    auto expected = Nal(Codec::H265, 600000);
    auto tail = Nal(Codec::H265, 120);
    tail[0] = 0x02;
    expected.insert(expected.end(), tail.begin(), tail.end());
    expected.insert(expected.end(), tail.begin(), tail.end());
    RTSP_CHECK(capture.nal == expected);
    RTSP_CHECK_EQ(capture.starts, 3);
    RTSP_CHECK_EQ(capture.ends, 3);
    RTSP_CHECK_EQ(capture.markers, 3);
    RTSP_CHECK_EQ(env.Track().last_live_sequence, 3u);
}

RTSP_TEST_CASE(udp_nal_index_overflow_keeps_all_slices_and_one_marker)
{
    ConnectionEnv env;
    const bool ready = env.Init();
    RTSP_CHECK(ready);
    if (!ready)
        return;
    const auto nal = Nal(Codec::H265, 2400);
    std::vector<std::uint8_t> bytes;
    std::vector<std::uint8_t> expected;
    for (int i = 0; i < 9; ++i)
    {
        bytes.insert(bytes.end(), { 0, 0, 0, 1 });
        bytes.insert(bytes.end(), nal.begin(), nal.end());
        expected.insert(expected.end(), nal.begin(), nal.end());
    }
    PendingFrame frame = Frame(100, 1);
    std::uint8_t *data = new std::uint8_t[bytes.size()];
    std::memcpy(data, bytes.data(), bytes.size());
    frame.frame.data = std::shared_ptr<const std::uint8_t>(data, std::default_delete<std::uint8_t[]>());
    frame.frame.size = frame.bytes = bytes.size();
    frame.info = AnalyzeFrame(Codec::H265, data, bytes.size(), true);
    RTSP_CHECK(!frame.info.nals_complete);
    RTSP_CHECK_EQ(frame.info.nal_count, 9u);
    RTSP_CHECK(env.Track().subscriber->Enqueue(frame));
    Capture capture;
    for (int i = 0; i < 100; ++i)
    {
        env.Track().udp_next_send_ms = 0;
        env.conn->FlushMedia();
        capture.Drain(env.receive, Codec::H265);
        if (!env.Track().udp_pending.pending.frame.data && env.Track().subscriber->frames() == 0)
            break;
    }
    RTSP_CHECK(capture.nal == expected);
    RTSP_CHECK_EQ(capture.starts, 9);
    RTSP_CHECK_EQ(capture.ends, 9);
    RTSP_CHECK_EQ(capture.markers, 1);
}

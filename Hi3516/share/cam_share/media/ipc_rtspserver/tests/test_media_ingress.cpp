#include "test_support.h"
#include "media/media_mailbox.h"
#include "media/frame_hub.h"
#include "server_impl.h"
#include "support/time.h"

#include <cstring>
#include <unistd.h>
#include <vector>

using namespace ipc_rtsp;
using namespace ipc_rtsp::detail;

RTSP_TEST_CASE(mailbox_fixes_missing_pts_before_consumer_wait)
{
    MediaMailbox mailbox;
    SharedVideoFrame frame;
    frame.data = std::shared_ptr<const std::uint8_t>(new std::uint8_t[8](), std::default_delete<std::uint8_t[]>());
    frame.size = 8;
    VideoFrameMeta meta;
    const std::uint8_t bytes[] = { 1, 2, 3 };
    AudioFrameView audio;
    audio.data = bytes;
    audio.size = sizeof bytes;
    audio.codec = AudioCodec::AAC;
    const std::int64_t before = NowMonotonicUs();
    RTSP_CHECK(mailbox.PushVideo(SharedVideoFrame(frame), meta, StreamId::Main));
    RTSP_CHECK(mailbox.PushAudio(StreamId::Main, audio));
    const std::int64_t after = NowMonotonicUs();
    ::usleep(20000);
    VideoMailboxItem video_item;
    AudioMailboxItem audio_item;
    RTSP_CHECK(mailbox.PopVideo(&video_item));
    RTSP_CHECK(mailbox.PopAudio(&audio_item));
    RTSP_CHECK(video_item.meta.has_pts);
    RTSP_CHECK(audio_item.has_pts);
    RTSP_CHECK(video_item.meta.pts_us >= before && video_item.meta.pts_us <= after);
    RTSP_CHECK(audio_item.pts_us >= before && audio_item.pts_us <= after);
    RTSP_CHECK(video_item.frame.data == frame.data);

    StreamConfig config;
    FrameHub hub(StreamId::Main, config, BackpressureConfig());
    Subscriber subscriber(4, 4096);
    subscriber.Activate();
    hub.AddSubscriber(&subscriber);
    FrameInfo info;
    info.has_key_nal = true;
    hub.OnVideoFrame(video_item.frame, video_item.meta, info);
    PendingFrame pending;
    RTSP_CHECK(subscriber.Pop(&pending));
    RTSP_CHECK_EQ(pending.meta.pts_us, video_item.meta.pts_us);
    hub.RemoveSubscriber(&subscriber);

    meta.has_pts = true;
    meta.pts_us = 0; // 有效零点不能当作缺失时间。
    audio.has_pts = true;
    audio.pts_us = 12345;
    RTSP_CHECK(mailbox.PushVideo(SharedVideoFrame(frame), meta, StreamId::Main));
    RTSP_CHECK(mailbox.PushAudio(StreamId::Main, audio));
    RTSP_CHECK(mailbox.PopVideo(&video_item));
    RTSP_CHECK(mailbox.PopAudio(&audio_item));
    RTSP_CHECK_EQ(video_item.meta.pts_us, 0);
    RTSP_CHECK_EQ(audio_item.pts_us, 12345);
}

RTSP_TEST_CASE(nal_index_matches_scanner_and_survives_shared_frame_moves)
{
    for (Codec codec : { Codec::H264, Codec::H265 })
    {
        for (std::size_t count : { 1u, 8u, 9u, 20u })
        {
            std::vector<std::uint8_t> bytes;
            for (std::size_t i = 0; i < count; ++i)
            {
                // 混用起始码长度和尾部零，覆盖索引边界与超容量回退。
                if (i % 2 == 0)
                    bytes.push_back(0);
                bytes.insert(bytes.end(), { 0, 0, 1 });
                bytes.push_back(codec == Codec::H264 ? (i == 0 ? 0x67 : 0x65) : (i == 0 ? 0x40 : 0x26));
                bytes.insert(bytes.end(), { 1, 0x80, 0x55, 0, 0 });
            }
            PendingFrame pending;
            std::uint8_t *copy = new std::uint8_t[bytes.size()];
            std::memcpy(copy, bytes.data(), bytes.size());
            pending.frame.data = std::shared_ptr<const std::uint8_t>(copy, std::default_delete<std::uint8_t[]>());
            pending.frame.size = bytes.size();
            pending.info = AnalyzeFrame(codec, copy, bytes.size(), false);
            RTSP_CHECK_EQ(pending.info.nal_count, count);
            RTSP_CHECK(pending.info.nals_complete == (count <= 8));
            RTSP_CHECK(pending.info.has_parameter_set);
            RTSP_CHECK(pending.info.has_key_nal == (count > 1));
            std::vector<NalRange> expected;
            ForEachNal(codec,
                       copy,
                       bytes.size(),
                       [&](const NalRange &nal)
                       {
                           expected.push_back(nal);
                           return true;
                       });
            PendingFrame retained = pending;
            pending = PendingFrame();
            std::size_t index = 0;
            const auto found = ForEachFrameNal(codec,
                                               retained.frame,
                                               retained.info,
                                               [&](const NalRange &nal)
                                               {
                                                   RTSP_CHECK(nal.data == expected[index].data);
                                                   RTSP_CHECK_EQ(nal.size, expected[index].size);
                                                   RTSP_CHECK(nal.type == expected[index].type);
                                                   ++index;
                                                   return true;
                                               });
            RTSP_CHECK_EQ(found, count);
            RTSP_CHECK_EQ(index, count);
            RTSP_CHECK_EQ(ForEachFrameNal(codec,
                                          retained.frame,
                                          retained.info,
                                          [](const NalRange &)
                                          {
                                              return false;
                                          }),
                          1u);
        }
    }
}

#if DEMOMODE

#include "recording.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <iostream>
#include <thread>
#include <vector>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/imgutils.h>
#include <libswscale/swscale.h>
}

const int FPS = 30;
const int FRAME_COUNT = FPS * 5;
int WIDTH = 0;
int HEIGHT = 0;
int SOURCE_WIDTH = 0;
int SOURCE_HEIGHT = 0;

int64_t frame_count = 0;

const AVCodec* video_codec = nullptr;
AVCodecContext* video_codec_context = nullptr;
AVFormatContext* format_context = nullptr;
AVStream* video_stream = nullptr;
SwsContext* sws_context = nullptr;
AVFrame* video_frame = nullptr;
AVFrame* rgb_frame = nullptr;

int init_encoder (const char* output_file, int sourceWidth, int sourceHeight) {
    float factor = 512.0f / (float)sourceWidth;
    SOURCE_WIDTH = sourceWidth;
    SOURCE_HEIGHT = sourceHeight;
    WIDTH = (float)sourceWidth * factor;
    HEIGHT = (float)sourceHeight * factor;

    avformat_network_init ();

    if (avformat_alloc_output_context2 (&format_context, nullptr, "webm", output_file) < 0) {
	std::cerr << "Error initializing format context" << std::endl;
	return -1;
    }

    video_codec = avcodec_find_encoder (AV_CODEC_ID_VP9);
    if (!video_codec) {
	std::cerr << "VP8 codec not found!" << std::endl;
	return -1;
    }

    video_codec_context = avcodec_alloc_context3 (video_codec);
    if (!video_codec_context) {
	std::cerr << "Error allocating video codec context" << std::endl;
	return -1;
    }

    video_codec_context->bit_rate = 4000000;
    video_codec_context->width = WIDTH;
    video_codec_context->height = HEIGHT;
    video_codec_context->pix_fmt = AV_PIX_FMT_YUV420P;
    video_codec_context->time_base = (AVRational) { 1, FPS };
    video_codec_context->framerate = (AVRational) { FPS, 1 };
    video_codec_context->gop_size = 12;
    video_codec_context->max_b_frames = 1;
    video_codec_context->qmin = 10;
    video_codec_context->qmax = 40;

    if (avcodec_open2 (video_codec_context, video_codec, nullptr) < 0) {
	std::cerr << "Error opening VP8 codec" << std::endl;
	return -1;
    }

    video_stream = avformat_new_stream (format_context, video_codec);
    if (!video_stream) {
	std::cerr << "Error creating video stream" << std::endl;
	return -1;
    }

    if (avcodec_parameters_from_context (video_stream->codecpar, video_codec_context) < 0) {
	std::cerr << "Error copying codec parameters to stream" << std::endl;
	return -1;
    }

    video_stream->time_base = video_codec_context->time_base;

    if (avio_open (&format_context->pb, output_file, AVIO_FLAG_WRITE) < 0) {
	std::cerr << "Error opening output file" << std::endl;
	return -1;
    }

    if (avformat_write_header (format_context, nullptr) < 0) {
	std::cerr << "Error writing file header" << std::endl;
	return -1;
    }

    video_frame = av_frame_alloc ();
    video_frame->format = AV_PIX_FMT_YUV420P;
    video_frame->width = WIDTH;
    video_frame->height = HEIGHT;
    av_frame_get_buffer (video_frame, 0);

    rgb_frame = av_frame_alloc ();

    rgb_frame->format = AV_PIX_FMT_RGB24;
    rgb_frame->width = SOURCE_WIDTH;
    rgb_frame->height = SOURCE_HEIGHT;

    sws_context = sws_getContext (
	SOURCE_WIDTH, SOURCE_HEIGHT, AV_PIX_FMT_RGB24, WIDTH, HEIGHT, AV_PIX_FMT_YUV420P, SWS_BICUBIC, nullptr, nullptr,
	nullptr
    );

    return 0;
}

// the encoder keeps frames back (libvpx looks ahead), more input or the end of it brings them out
static int write_ready_packets () {
    AVPacket* packet = av_packet_alloc ();

    if (packet == nullptr) {
	return -1;
    }

    int ret = 0;

    while ((ret = avcodec_receive_packet (video_codec_context, packet)) >= 0) {
	packet->stream_index = video_stream->index;
	packet->duration = 1;
	av_packet_rescale_ts (packet, video_codec_context->time_base, video_stream->time_base);

	if ((ret = av_interleaved_write_frame (format_context, packet)) < 0) {
	    break;
	}
    }

    av_packet_free (&packet);

    if (ret != AVERROR (EAGAIN) && ret != AVERROR_EOF) {
	std::cerr << "Error writing video packet: " << ret << std::endl;
	return -1;
    }

    return 0;
}

int write_video_frame (const uint8_t* rgb_data) {
    if (sws_context == nullptr) {
	return -1;
    }

    av_image_fill_arrays (
	rgb_frame->data, rgb_frame->linesize, rgb_data, AV_PIX_FMT_RGB24, SOURCE_WIDTH, SOURCE_HEIGHT, 1
    );

    sws_scale (
	sws_context, rgb_frame->data, rgb_frame->linesize, 0, SOURCE_HEIGHT, video_frame->data, video_frame->linesize
    );

    video_frame->pts = frame_count++;

    if (const int ret = avcodec_send_frame (video_codec_context, video_frame); ret < 0) {
	std::cerr << "Error sending video frame: " << ret << std::endl;
	return -1;
    }

    return write_ready_packets ();
}

int close_encoder () {
    if (sws_context == nullptr) {
	return 0;
    }

    avcodec_send_frame (video_codec_context, nullptr);
    write_ready_packets ();
    av_write_trailer (format_context);
    avio_closep (&format_context->pb);

    avcodec_free_context (&video_codec_context);
    avformat_free_context (format_context);
    av_frame_free (&video_frame);
    av_frame_free (&rgb_frame);
    sws_freeContext (sws_context);
    sws_context = nullptr;

    return 0;
}

#endif
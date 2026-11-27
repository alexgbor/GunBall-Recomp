/*
    Name:        encoder.c
    Description: H.264 + AAC stereo MP4 encoder via Windows Media Foundation (with ffmpeg fallback) (encoder.h)
    Version:     0.1.0
    Created:     27-11-2026

    license:BSD-3-Clause
    After Makaimura Recomp's ports/sdl2/encoder.c (BSD-3-Clause), extended to 2-channel stereo AAC audio.
*/
#include "encoder.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#define COBJMACROS
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <codecapi.h>
#define open_pipe  _popen
#define close_pipe _pclose
#else
#include <signal.h>
#define open_pipe  popen
#define close_pipe pclose
#endif

struct encoder {
	int width, height;
	unsigned num, den, sample_rate;
	uint64_t frames, audio_frames;
	int failed;
#ifdef _WIN32
	IMFSinkWriter *writer;
	DWORD video, audio;
	int com, mf;
#endif
	FILE *pipe, *wav;
	char ffmpeg[512], path[1024], video_path[1088], wav_path[1088];
};

static void say(char *why, size_t size, const char *text)
{
	if (why && size) snprintf(why, size, "%s", text);
}

static int64_t frame_time(const encoder *e, uint64_t frame)
{
	const uint64_t q = (uint64_t)e->den * 10000000ull;
	return (int64_t)(frame / e->num * q + frame % e->num * q / e->num);
}

#ifdef _WIN32
static int mf_open(encoder *e, unsigned bitrate, char *why, size_t why_size)
{
	HRESULT hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
	e->com = SUCCEEDED(hr);
	hr = MFStartup(MF_VERSION, MFSTARTUP_LITE);
	if (FAILED(hr)) { say(why, why_size, "Media Foundation unavailable"); return 0; }
	e->mf = 1;

	wchar_t wide[1024];
	if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, e->path, -1, wide, 1024)
		&& !MultiByteToWideChar(CP_ACP, 0, e->path, -1, wide, 1024))
		return 0;

	IMFAttributes *attr = NULL;
	MFCreateAttributes(&attr, 1);
	if (attr) IMFAttributes_SetUINT32(attr, &MF_READWRITE_ENABLE_HARDWARE_TRANSFORMS, TRUE);
	hr = MFCreateSinkWriterFromURL(wide, NULL, attr, &e->writer);
	if (attr) IMFAttributes_Release(attr);
	if (FAILED(hr)) { say(why, why_size, "cannot open MP4 sink writer"); return 0; }

	const UINT64 size = ((UINT64)e->width << 32) | (UINT32)e->height;
	const UINT64 rate = ((UINT64)e->num << 32) | e->den;
	const UINT64 par  = ((UINT64)1 << 32) | 1;
	IMFMediaType *out = NULL, *in = NULL;

	/* H.264 High profile BT.709 */
	MFCreateMediaType(&out);
	IMFMediaType_SetGUID(out, &MF_MT_MAJOR_TYPE, &MFMediaType_Video);
	IMFMediaType_SetGUID(out, &MF_MT_SUBTYPE, &MFVideoFormat_H264);
	IMFMediaType_SetUINT32(out, &MF_MT_AVG_BITRATE, bitrate);
	IMFMediaType_SetUINT32(out, &MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
	IMFMediaType_SetUINT32(out, &MF_MT_MPEG2_PROFILE, eAVEncH264VProfile_High);
	IMFMediaType_SetUINT64(out, &MF_MT_FRAME_SIZE, size);
	IMFMediaType_SetUINT64(out, &MF_MT_FRAME_RATE, rate);
	IMFMediaType_SetUINT64(out, &MF_MT_PIXEL_ASPECT_RATIO, par);
	IMFMediaType_SetUINT32(out, &MF_MT_YUV_MATRIX, MFVideoTransferMatrix_BT709);
	IMFMediaType_SetUINT32(out, &MF_MT_VIDEO_PRIMARIES, MFVideoPrimaries_BT709);
	IMFMediaType_SetUINT32(out, &MF_MT_TRANSFER_FUNCTION, MFVideoTransFunc_709);
	IMFMediaType_SetUINT32(out, &MF_MT_VIDEO_NOMINAL_RANGE, MFNominalRange_16_235);
	hr = IMFSinkWriter_AddStream(e->writer, out, &e->video);
	IMFMediaType_Release(out);
	if (SUCCEEDED(hr))
	{
		MFCreateMediaType(&in);
		IMFMediaType_SetGUID(in, &MF_MT_MAJOR_TYPE, &MFMediaType_Video);
		IMFMediaType_SetGUID(in, &MF_MT_SUBTYPE, &MFVideoFormat_RGB32);
		IMFMediaType_SetUINT32(in, &MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
		IMFMediaType_SetUINT64(in, &MF_MT_FRAME_SIZE, size);
		IMFMediaType_SetUINT64(in, &MF_MT_FRAME_RATE, rate);
		IMFMediaType_SetUINT64(in, &MF_MT_PIXEL_ASPECT_RATIO, par);
		IMFMediaType_SetUINT32(in, &MF_MT_DEFAULT_STRIDE, (UINT32)(e->width * 4));
		IMFMediaType_SetUINT32(in, &MF_MT_YUV_MATRIX, MFVideoTransferMatrix_BT709);
		IMFMediaType_SetUINT32(in, &MF_MT_VIDEO_NOMINAL_RANGE, MFNominalRange_0_255);
		hr = IMFSinkWriter_SetInputMediaType(e->writer, e->video, in, NULL);
		IMFMediaType_Release(in);
	}
	if (FAILED(hr)) { say(why, why_size, "no H.264 encoder for this size"); return 0; }

	/* Stereo AAC 192 kbps from 16-bit stereo PCM */
	MFCreateMediaType(&out);
	IMFMediaType_SetGUID(out, &MF_MT_MAJOR_TYPE, &MFMediaType_Audio);
	IMFMediaType_SetGUID(out, &MF_MT_SUBTYPE, &MFAudioFormat_AAC);
	IMFMediaType_SetUINT32(out, &MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
	IMFMediaType_SetUINT32(out, &MF_MT_AUDIO_SAMPLES_PER_SECOND, e->sample_rate);
	IMFMediaType_SetUINT32(out, &MF_MT_AUDIO_NUM_CHANNELS, 2);
	IMFMediaType_SetUINT32(out, &MF_MT_AUDIO_AVG_BYTES_PER_SECOND, 24000);
	hr = IMFSinkWriter_AddStream(e->writer, out, &e->audio);
	IMFMediaType_Release(out);
	if (SUCCEEDED(hr))
	{
		MFCreateMediaType(&in);
		IMFMediaType_SetGUID(in, &MF_MT_MAJOR_TYPE, &MFMediaType_Audio);
		IMFMediaType_SetGUID(in, &MF_MT_SUBTYPE, &MFAudioFormat_PCM);
		IMFMediaType_SetUINT32(in, &MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
		IMFMediaType_SetUINT32(in, &MF_MT_AUDIO_SAMPLES_PER_SECOND, e->sample_rate);
		IMFMediaType_SetUINT32(in, &MF_MT_AUDIO_NUM_CHANNELS, 2);
		IMFMediaType_SetUINT32(in, &MF_MT_AUDIO_BLOCK_ALIGNMENT, 4);
		IMFMediaType_SetUINT32(in, &MF_MT_AUDIO_AVG_BYTES_PER_SECOND, e->sample_rate * 4);
		hr = IMFSinkWriter_SetInputMediaType(e->writer, e->audio, in, NULL);
		IMFMediaType_Release(in);
	}
	if (FAILED(hr)) { say(why, why_size, "no stereo AAC encoder"); return 0; }
	if (FAILED(IMFSinkWriter_BeginWriting(e->writer)))
	{
		say(why, why_size, "encoder failed to begin writing");
		return 0;
	}
	return 1;
}

static void mf_end(encoder *e, int finish)
{
	if (e->writer)
	{
		if (finish && FAILED(IMFSinkWriter_Finalize(e->writer)))
			e->failed = 1;
		IMFSinkWriter_Release(e->writer);
		e->writer = NULL;
	}
	if (e->mf) MFShutdown();
	if (e->com) CoUninitialize();
	e->mf = e->com = 0;
}

static int mf_write(encoder *e, DWORD stream, const void *data, DWORD size, int64_t time, int64_t dur)
{
	IMFMediaBuffer *buf = NULL;
	IMFSample *sample = NULL;
	BYTE *at = NULL;
	HRESULT hr = MFCreateMemoryBuffer(size, &buf);
	if (SUCCEEDED(hr)) hr = IMFMediaBuffer_Lock(buf, &at, NULL, NULL);
	if (SUCCEEDED(hr))
	{
		memcpy(at, data, size);
		IMFMediaBuffer_Unlock(buf);
		hr = IMFMediaBuffer_SetCurrentLength(buf, size);
	}
	if (SUCCEEDED(hr)) hr = MFCreateSample(&sample);
	if (SUCCEEDED(hr)) hr = IMFSample_AddBuffer(sample, buf);
	if (SUCCEEDED(hr)) hr = IMFSample_SetSampleTime(sample, time);
	if (SUCCEEDED(hr)) hr = IMFSample_SetSampleDuration(sample, dur);
	if (SUCCEEDED(hr)) hr = IMFSinkWriter_WriteSample(e->writer, stream, sample);
	if (sample) IMFSample_Release(sample);
	if (buf) IMFMediaBuffer_Release(buf);
	return SUCCEEDED(hr);
}
#endif

static void put16(FILE *f, unsigned v) { fputc((int)(v & 255), f); fputc((int)((v >> 8) & 255), f); }
static void put32(FILE *f, uint32_t v) { put16(f, v & 0xffffu); put16(f, v >> 16); }

static void write_stereo_wav_header(FILE *f, unsigned rate, uint32_t data_bytes)
{
	fwrite("RIFF", 1, 4, f); put32(f, 36 + data_bytes);
	fwrite("WAVEfmt ", 1, 8, f); put32(f, 16);
	put16(f, 1); put16(f, 2); put32(f, rate); put32(f, rate * 4);
	put16(f, 4); put16(f, 16);
	fwrite("data", 1, 4, f); put32(f, data_bytes);
}

static FILE *run_cmd(const char *cmd, const char *mode)
{
#ifdef _WIN32
	char quoted[4096];
	snprintf(quoted, sizeof(quoted), "\"%s\"", cmd);
	return open_pipe(quoted, mode);
#else
	return open_pipe(cmd, mode);
#endif
}

static int ffmpeg_open(encoder *e, unsigned bitrate, char *why, size_t why_size)
{
	const char *env = getenv("GUNBALL_FFMPEG");
	snprintf(e->ffmpeg, sizeof(e->ffmpeg), "%s", env && *env ? env : "ffmpeg");
	snprintf(e->video_path, sizeof(e->video_path), "%s.video.mp4", e->path);
	snprintf(e->wav_path, sizeof(e->wav_path), "%s.sound.wav", e->path);
	e->wav = fopen(e->wav_path, "wb");
	if (!e->wav) { say(why, why_size, "cannot create temp wav"); return 0; }
	write_stereo_wav_header(e->wav, e->sample_rate, 0);
#ifndef _WIN32
	signal(SIGPIPE, SIG_IGN);
#endif
	char cmd[2048];
	snprintf(cmd, sizeof(cmd),
		"\"%s\" -hide_banner -loglevel error -y -f rawvideo -pix_fmt bgr0 -s %dx%d -framerate %u/%u -i - "
		"-c:v libx264 -preset veryfast -crf 18 -maxrate %u -bufsize %u -pix_fmt yuv420p \"%s\"",
		e->ffmpeg, e->width, e->height, e->num, e->den, bitrate, 2 * bitrate, e->video_path);
#ifdef _WIN32
	e->pipe = run_cmd(cmd, "wb");
#else
	e->pipe = run_cmd(cmd, "w");
#endif
	if (!e->pipe) { fclose(e->wav); e->wav = NULL; remove(e->wav_path); say(why, why_size, "ffmpeg unavailable"); return 0; }
	return 1;
}

encoder *encoder_open(const char *path, int width, int height, unsigned num, unsigned den, unsigned bitrate,
	unsigned sample_rate, char *why, size_t why_size)
{
	encoder *e = (encoder *)calloc(1, sizeof(*e));
	if (!e) return NULL;
	e->width = width; e->height = height; e->num = num; e->den = den; e->sample_rate = sample_rate;
	snprintf(e->path, sizeof(e->path), "%s", path);
#ifdef _WIN32
	if (mf_open(e, bitrate, why, why_size))
		return e;
	mf_end(e, 0);
#endif
	if (ffmpeg_open(e, bitrate, why, why_size))
		return e;
	free(e);
	return NULL;
}

int encoder_picture(encoder *e, const uint32_t *pixels)
{
	if (!e || e->failed) return 0;
	const size_t bytes = (size_t)e->width * (size_t)e->height * 4u;
#ifdef _WIN32
	if (e->writer)
	{
		const int64_t t0 = frame_time(e, e->frames);
		const int64_t t1 = frame_time(e, e->frames + 1);
		if (!mf_write(e, e->video, pixels, (DWORD)bytes, t0, t1 - t0))
			{ e->failed = 1; return 0; }
		e->frames++;
		return 1;
	}
#endif
	if (fwrite(pixels, 1, bytes, e->pipe) != bytes) { e->failed = 1; return 0; }
	e->frames++;
	return 1;
}

int encoder_sound(encoder *e, const int16_t *stereo_pcm, int frames)
{
	if (!e || e->failed || frames <= 0) return !e || !e->failed;
	const size_t bytes = (size_t)frames * 4u;
#ifdef _WIN32
	if (e->writer)
	{
		const int64_t t0 = (int64_t)((e->audio_frames * 10000000ull) / e->sample_rate);
		const int64_t t1 = (int64_t)(((e->audio_frames + (uint64_t)frames) * 10000000ull) / e->sample_rate);
		if (!mf_write(e, e->audio, stereo_pcm, (DWORD)bytes, t0, t1 - t0))
			{ e->failed = 1; return 0; }
		e->audio_frames += (uint64_t)frames;
		return 1;
	}
#endif
	if (fwrite(stereo_pcm, 1, bytes, e->wav) != bytes) { e->failed = 1; return 0; }
	e->audio_frames += (uint64_t)frames;
	return 1;
}

int encoder_close(encoder *e)
{
	if (!e) return 1;
	int ok = !e->failed;
#ifdef _WIN32
	if (e->writer || e->mf || e->com)
	{
		mf_end(e, ok);
		ok = ok && !e->failed;
		free(e);
		return ok;
	}
#endif
	if (e->pipe)
	{
		if (close_pipe(e->pipe) != 0) ok = 0;
		e->pipe = NULL;
	}
	if (e->wav)
	{
		fseek(e->wav, 0, SEEK_SET);
		write_stereo_wav_header(e->wav, e->sample_rate, (uint32_t)(e->audio_frames * 4u));
		fclose(e->wav);
		e->wav = NULL;
	}
	if (ok)
	{
		char cmd[3072];
		snprintf(cmd, sizeof(cmd),
			"\"%s\" -hide_banner -loglevel error -y -i \"%s\" -i \"%s\" -c:v copy -c:a aac -b:a 192k -movflags +faststart \"%s\"",
			e->ffmpeg, e->video_path, e->wav_path, e->path);
		FILE *p = run_cmd(cmd, "r");
		if (!p || close_pipe(p) != 0) ok = 0;
	}
	remove(e->video_path);
	remove(e->wav_path);
	free(e);
	return ok;
}

const char *encoder_name(const encoder *e)
{
#ifdef _WIN32
	if (e && e->writer) return "Media Foundation";
#endif
	return "ffmpeg";
}

// ===========================================================================
// audio/Audio.cpp —— waveOut 软件混音器 + WAV 读取
//
// 结构：
//   1) loadWav()      把 wav 解成「单声道 22050 Hz 16 位」的样本数组
//   2) 混音线程       每 256 帧填一块缓冲，交给 waveOut 的 3 个块轮流播放
//   3) voice 表       最多 16 个一次性声音 + 1 个循环声音（脚步）
// 主音量在混音最后统一乘上去，设置页改的就是它。
// ===========================================================================
#include "Angel.h"
#include "Audio.h"

#include <vector>
#include <map>
#include <string>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <iostream>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <mmsystem.h>
#endif

// ---------------------------------------------------------------------------
// 输出格式：单声道 22050 Hz 16 位（桌面小游戏够用，混音也便宜）
// ---------------------------------------------------------------------------
static const int OUT_RATE = 22050;
static const int BLOCK_FRAMES = 256;			// 每块 256 帧 ≈ 11.6 毫秒
static const int BLOCK_COUNT = 3;				// 3 块轮转：约 35ms 延迟，兼顾手感与稳定
static const int MAX_VOICES = 16;

// 一个声音的样本（单声道、16 位）
struct Sound
{
	std::vector<short> data;
};

// 一个正在播放的实例
struct Voice
{
	const Sound* snd;
	size_t pos;
	float gain;
	bool loop;
	bool alive;

	Voice() : snd(NULL), pos(0), gain(1.0f), loop(false), alive(false) {}
};

static std::map<std::string, Sound> gSounds;
static Voice gVoices[MAX_VOICES];
static const Sound* gLoopSound = NULL;
static size_t gLoopPos = 0;
static float gLoopGain = 0.0f;
static float gMaster = 0.8f;

#ifdef _WIN32
static HWAVEOUT gWaveOut = NULL;
static WAVEHDR gHdr[BLOCK_COUNT];
static short gBuf[BLOCK_COUNT][BLOCK_FRAMES];
static bool gHdrUsed[BLOCK_COUNT];
static HANDLE gThread = NULL;
static volatile LONG gRunning = 0;
static CRITICAL_SECTION gLock;
static bool gLockReady = false;
#endif

// ---------------------------------------------------------------------------
// 读一个 wav：只认 16 位 PCM；双声道自动混成单声道；采样率线性重采样到 22050
// 参数：path —— std::string，wav 文件路径
// 返回：bool，true = 读成功
// ---------------------------------------------------------------------------
static bool loadWav(const std::string& path, Sound& out)
{
	FILE* fp = fopen(path.c_str(), "rb");
	if (fp == NULL) return false;

	fseek(fp, 0, SEEK_END);
	long size = ftell(fp);
	fseek(fp, 0, SEEK_SET);
	if (size < 44) { fclose(fp); return false; }

	std::vector<unsigned char> raw((size_t)size);
	size_t got = fread(raw.data(), 1, raw.size(), fp);
	fclose(fp);
	if (got != raw.size()) return false;

	if (memcmp(raw.data(), "RIFF", 4) != 0 || memcmp(raw.data() + 8, "WAVE", 4) != 0) {
		std::cout << "[音频] 不是 WAV：" << path << std::endl;
		return false;
	}

	int channels = 1;
	int bits = 16;
	int rate = OUT_RATE;
	const unsigned char* pcm = NULL;
	size_t pcmBytes = 0;

	// 逐块扫描 fmt / data
	size_t p = 12;
	while (p + 8 <= raw.size()) {
		const char* id = (const char*)&raw[p];
		unsigned int len = (unsigned int)raw[p + 4] | ((unsigned int)raw[p + 5] << 8)
			| ((unsigned int)raw[p + 6] << 16) | ((unsigned int)raw[p + 7] << 24);
		size_t body = p + 8;
		if (memcmp(id, "fmt ", 4) == 0 && body + 16 <= raw.size()) {
			channels = (int)(raw[body + 2] | (raw[body + 3] << 8));
			rate = (int)(raw[body + 4] | (raw[body + 5] << 8)
				| (raw[body + 6] << 16) | (raw[body + 7] << 24));
			bits = (int)(raw[body + 14] | (raw[body + 15] << 8));
		}
		else if (memcmp(id, "data", 4) == 0) {
			pcm = &raw[body];
			pcmBytes = (body + len <= raw.size()) ? len : (raw.size() - body);
		}
		p += 8 + len + (len & 1);
	}

	if (pcm == NULL || pcmBytes == 0 || bits != 16 || channels < 1) {
		std::cout << "[音频] 不支持的 wav 格式（需要 16 位 PCM）：" << path << std::endl;
		return false;
	}

	// 先拆成源采样率下的单声道
	size_t frames = pcmBytes / (2 * (size_t)channels);
	std::vector<float> mono(frames);
	const short* s = (const short*)pcm;
	for (size_t i = 0; i < frames; i++) {
		float acc = 0.0f;
		for (int c = 0; c < channels; c++) acc += (float)s[i * channels + c];
		mono[i] = acc / (float)channels;
	}

	// 再重采样到 OUT_RATE（线性插值，够用）
	size_t outFrames = (size_t)((double)frames * OUT_RATE / (double)rate);
	if (outFrames < 2) outFrames = 2;
	out.data.resize(outFrames);
	for (size_t i = 0; i < outFrames; i++) {
		double src = (double)i * (double)rate / (double)OUT_RATE;
		size_t i0 = (size_t)src;
		if (i0 >= frames) i0 = frames - 1;
		size_t i1 = (i0 + 1 < frames) ? i0 + 1 : i0;
		double t = src - (double)i0;
		double v = mono[i0] * (1.0 - t) + mono[i1] * t;
		if (v > 32767.0) v = 32767.0;
		if (v < -32768.0) v = -32768.0;
		out.data[i] = (short)v;
	}
	return true;
}

#ifdef _WIN32
// ---------------------------------------------------------------------------
// 把一块缓冲混好（调用时已持有锁）
// 参数：dst —— short*，要填的缓冲；frames —— int，帧数
// ---------------------------------------------------------------------------
static void mixBlock(short* dst, int frames)
{
	for (int n = 0; n < frames; n++) {
		float acc = 0.0f;

		for (int i = 0; i < MAX_VOICES; i++) {
			Voice& v = gVoices[i];
			if (!v.alive || v.snd == NULL || v.snd->data.empty()) continue;
			acc += (float)v.snd->data[v.pos] * v.gain;
			v.pos++;
			if (v.pos >= v.snd->data.size()) {
				if (v.loop) v.pos = 0;
				else { v.alive = false; v.pos = 0; }
			}
		}

		// 循环底噪（脚步）：音高随 gain 走不变，gain 直接当音量
		if (gLoopSound != NULL && gLoopGain > 0.0f && !gLoopSound->data.empty()) {
			acc += (float)gLoopSound->data[gLoopPos] * gLoopGain;
			gLoopPos++;
			if (gLoopPos >= gLoopSound->data.size()) gLoopPos = 0;
		}

		acc *= gMaster;
		if (acc > 32000.0f) acc = 32000.0f;
		if (acc < -32000.0f) acc = -32000.0f;
		dst[n] = (short)acc;
	}
}

// ---------------------------------------------------------------------------
// 混音线程：找到播放完的块就填下一块，找不到就睡一会儿
// ---------------------------------------------------------------------------
static DWORD WINAPI mixThread(LPVOID)
{
	while (InterlockedCompareExchange(&gRunning, 1, 1) == 1) {
		bool fedAny = false;
		for (int i = 0; i < BLOCK_COUNT; i++) {
			bool ready = false;
			EnterCriticalSection(&gLock);
			if (!gHdrUsed[i] || (gHdr[i].dwFlags & WHDR_DONE)) ready = true;
			LeaveCriticalSection(&gLock);

			if (!ready) continue;

			EnterCriticalSection(&gLock);
			mixBlock(gBuf[i], BLOCK_FRAMES);
			LeaveCriticalSection(&gLock);

			if (gHdrUsed[i]) {
				// 回收上一轮的块
				while (waveOutUnprepareHeader(gWaveOut, &gHdr[i], sizeof(WAVEHDR)) == WAVERR_STILLPLAYING) {
					Sleep(1);
				}
			}
			memset(&gHdr[i], 0, sizeof(WAVEHDR));
			gHdr[i].lpData = (LPSTR)gBuf[i];
			gHdr[i].dwBufferLength = BLOCK_FRAMES * (DWORD)sizeof(short);
			waveOutPrepareHeader(gWaveOut, &gHdr[i], sizeof(WAVEHDR));
			waveOutWrite(gWaveOut, &gHdr[i], sizeof(WAVEHDR));
			gHdrUsed[i] = true;
			fedAny = true;
		}
		if (!fedAny) Sleep(2);
	}
	return 0;
}
#endif

// ---------------------------------------------------------------------------
// 初始化：读 wav + 开设备 + 起混音线程
// 参数：dir —— std::string，wav 所在目录（"assets/sounds"）
// 返回：bool，true = 音频可用
// ---------------------------------------------------------------------------
bool audioInit(const std::string& dir)
{
	const char* names[] = { "hit", "hit_light", "hit_mid", "hit_heavy", "bounce", "ui", "step", "round", "gong", "item", "cue_norm", "cue_sweet", NULL };
	for (int i = 0; names[i] != NULL; i++) {
		Sound s;
		std::string path = dir + "/" + names[i] + ".wav";
		if (loadWav(path, s)) {
			gSounds[names[i]] = s;
		}
		else {
			std::cout << "[音频] 读取失败：" << path << std::endl;
		}
	}

	if (gSounds.empty()) {
		std::cout << "[音频] 没有任何音效可用，程序继续（静音运行）" << std::endl;
		return false;
	}

#ifdef _WIN32
	InitializeCriticalSection(&gLock);
	gLockReady = true;

	WAVEFORMATEX fmt;
	memset(&fmt, 0, sizeof(fmt));
	fmt.wFormatTag = WAVE_FORMAT_PCM;
	fmt.nChannels = 1;
	fmt.nSamplesPerSec = OUT_RATE;
	fmt.wBitsPerSample = 16;
	fmt.nBlockAlign = (WORD)(fmt.nChannels * fmt.wBitsPerSample / 8);
	fmt.nAvgBytesPerSec = fmt.nSamplesPerSec * fmt.nBlockAlign;

	if (waveOutOpen(&gWaveOut, WAVE_MAPPER, &fmt, 0, 0, CALLBACK_NULL) != MMSYSERR_NOERROR) {
		std::cout << "[音频] 打不开音频设备，静音运行" << std::endl;
		gWaveOut = NULL;
		return false;
	}

	for (int i = 0; i < BLOCK_COUNT; i++) {
		memset(&gHdr[i], 0, sizeof(WAVEHDR));
		gHdrUsed[i] = false;
	}
	InterlockedExchange(&gRunning, 1);
	gThread = CreateThread(NULL, 0, mixThread, NULL, 0, NULL);

	std::cout << "[音频] 混音器已启动（" << gSounds.size() << " 个音效，"
		<< OUT_RATE << " Hz 单声道）" << std::endl;
	return true;
#else
	return false;
#endif
}

// ---------------------------------------------------------------------------
// 退出：停线程、关设备
// ---------------------------------------------------------------------------
void audioShutdown()
{
#ifdef _WIN32
	if (gThread != NULL) {
		InterlockedExchange(&gRunning, 0);
		WaitForSingleObject(gThread, 500);
		CloseHandle(gThread);
		gThread = NULL;
	}
	if (gWaveOut != NULL) {
		waveOutReset(gWaveOut);
		for (int i = 0; i < BLOCK_COUNT; i++) {
			if (gHdrUsed[i]) {
				waveOutUnprepareHeader(gWaveOut, &gHdr[i], sizeof(WAVEHDR));
				gHdrUsed[i] = false;
			}
		}
		waveOutClose(gWaveOut);
		gWaveOut = NULL;
	}
	if (gLockReady) {
		DeleteCriticalSection(&gLock);
		gLockReady = false;
	}
#endif
}

// ---------------------------------------------------------------------------
// 播一次
// 参数：name —— std::string，音效名（"hit" / "bounce" / "step" / "round"）
//       gain —— float，音量系数（0~1 常用，>1 会更大声）
// ---------------------------------------------------------------------------
void audioPlay(const std::string& name, float gain)
{
	std::map<std::string, Sound>::iterator it = gSounds.find(name);
	if (it == gSounds.end() || it->second.data.empty()) return;
	if (gain <= 0.0f) return;

#ifdef _WIN32
	if (gLockReady) EnterCriticalSection(&gLock);
#endif
	for (int i = 0; i < MAX_VOICES; i++) {
		if (!gVoices[i].alive) {
			gVoices[i].snd = &it->second;
			gVoices[i].pos = 0;
			gVoices[i].gain = gain;
			gVoices[i].loop = false;
			gVoices[i].alive = true;
			break;
		}
	}
#ifdef _WIN32
	if (gLockReady) LeaveCriticalSection(&gLock);
#endif
}

// ---------------------------------------------------------------------------
// 循环底噪（脚步）：gain <= 0 表示立刻停
// 参数：name —— std::string，音效名；gain —— float，音量（脚步建议 0.2 左右）
// ---------------------------------------------------------------------------
void audioLoop(const std::string& name, float gain)
{
	if (gain <= 0.0f) {
		gLoopSound = NULL;
		gLoopGain = 0.0f;
		return;
	}
	std::map<std::string, Sound>::iterator it = gSounds.find(name);
	if (it == gSounds.end() || it->second.data.empty()) return;

#ifdef _WIN32
	if (gLockReady) EnterCriticalSection(&gLock);
#endif
	if (gLoopSound != &it->second) {
		gLoopSound = &it->second;
		gLoopPos = 0;
	}
	gLoopGain = gain;
#ifdef _WIN32
	if (gLockReady) LeaveCriticalSection(&gLock);
#endif
}

void audioSetMaster(float v01)
{
	if (v01 < 0.0f) v01 = 0.0f;
	if (v01 > 1.0f) v01 = 1.0f;
	gMaster = v01;
}

float audioGetMaster()
{
	return gMaster;
}

bool audioReady()
{
	return !gSounds.empty();
}
#pragma once
// ===========================================================================
// audio/Audio.h —— 音效播放（Windows waveOut 软件混音）
//
// 为什么不用 PlaySound：PlaySound 一次只能放一个声音，击球声会把脚步声掐掉。
// 这里自己做一个小混音器：后台线程把若干「声音 voice」按 16 位单声道
// 22050 Hz 混合好，再喂给 waveOut 的 4 个环形缓冲块，所以能同时听到
// 击球 + 弹桌 + 脚步 + 回合提示。
//
// 音频资源：assets/sounds/*.wav（16 位 PCM，单/双声道、任意采样率都能读，
// 载入时统一转成单声道 22050 Hz）。这些 wav 由工程根目录的 gen_sfx.ps1 生成。
//
// 对外接口：
//   audioInit(dir)        初始化 waveOut 并加载 dir 下的 wav（只调一次）
//   audioPlay(name, gain) 播一次（可叠加，同一声可以连响）
//   audioLoop(name, gain) 设一个循环底噪（脚步声用），gain<=0 表示停
//   audioSetMaster(v)     主音量，0~1
//   audioShutdown()       退出前停线程、关设备
// ===========================================================================

#include <string>

bool audioInit(const std::string& dir);		// 目录里所有 .wav 都载入（按文件名当 key）
void audioShutdown();

void audioPlay(const std::string& name, float gain = 1.0f);	// 一次性播放
void audioLoop(const std::string& name, float gain);		// 循环播放（gain<=0 停）

void audioSetMaster(float v01);		// 主音量 0~1
float audioGetMaster();				// 读主音量
bool audioReady();					// 设备是否可用（没声卡时返回 false，程序照常跑）
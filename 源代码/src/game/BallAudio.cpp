// ===========================================================================
// game/BallAudio.cpp —— 球音效消费（对外见 BallAudio.h）
// ===========================================================================
#include "BallAudio.h"
#include "Ball.h"
#include "../audio/Audio.h"

void ballAudioPump()
{
	BallSfxEvent ev;
	while (ballPollSfx(ev)) {
		switch (ev.kind) {
		case BALL_SFX_HIT:        audioPlay("hit", ev.gain); break;
		case BALL_SFX_HIT_LIGHT:  audioPlay("hit_light", ev.gain); break;
		case BALL_SFX_HIT_MID:    audioPlay("hit_mid", ev.gain); break;
		case BALL_SFX_HIT_HEAVY:  audioPlay("hit_heavy", ev.gain); break;
		case BALL_SFX_BOUNCE:     audioPlay("bounce", ev.gain); break;
		default: break;
		}
	}
}

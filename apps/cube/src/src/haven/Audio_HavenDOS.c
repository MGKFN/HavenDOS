/* Audio_HavenDOS.c -- ClassiCube's sounds on HavenDOS: up to eight at once,
   mixed here into the one stream an app has.
   Copyright 2026 Tech Haven Studios | Licensed under BSD-3, as ClassiCube is */
#include "../Core.h"
#include "../Audio.h"
#include <haven.h>

/* one sound that plays, or none */
struct AudioContext {
	int count, volume, channels;
	const cc_int16* data;
	cc_uint32 pos, step, frames;       /* pos and step: 20.12 fixed point */
};
#include "../_AudioBase.h"

#define RATE  22050
#define AHEAD (RATE / 12)              /* 80 ms: what a slow picture takes */
static cc_bool opened;

cc_bool AudioBackend_Init(void) {
	if (!opened) opened = hv_audio_open(RATE) != 0;
	return opened;
}
void AudioBackend_Tick(void) { }
void AudioBackend_Free(void) {
	if (opened) hv_audio_close();
	opened = false;
}

/* once for every picture (Window_HavenDOS.c) */
void Haven_Mix(void);
void Haven_Mix(void) {
	cc_int16 out[AHEAD * 2];
	int i, k, n;
	if (!opened) return;

	n = AHEAD - hv_audio_queued();
	if (n <= 0) return;

	for (i = 0; i < n; i++) {
		int left = 0, right = 0;
		for (k = 0; k < POOL_MAX_CONTEXTS; k++) {
			struct AudioContext* ctx = &context_pool[k];
			cc_uint32 at = ctx->pos >> 12;
			if (!ctx->data) continue;
			if (at >= ctx->frames) { ctx->data = NULL; continue; }

			left  += ctx->data[at * ctx->channels] * ctx->volume / 100;
			right += ctx->data[at * ctx->channels + ctx->channels - 1] * ctx->volume / 100;
			ctx->pos += ctx->step;
		}
		out[i * 2]     = (cc_int16)(left  > 32767 ? 32767 : left  < -32768 ? -32768 : left);
		out[i * 2 + 1] = (cc_int16)(right > 32767 ? 32767 : right < -32768 ? -32768 : right);
	}
	hv_audio_write(out, n);
}

cc_result Audio_Init(struct AudioContext* ctx, int buffers) {
	ctx->count  = buffers;
	ctx->volume = 100;
	ctx->data   = NULL;
	return 0;
}
void Audio_Close(struct AudioContext* ctx) { ctx->count = 0; ctx->data = NULL; }
void Audio_SetVolume(struct AudioContext* ctx, int volume) { ctx->volume = volume; }

cc_bool SoundContext_FastPlay(struct AudioContext* ctx, struct AudioData* data) { return true; }

cc_result SoundContext_PlayData(struct AudioContext* ctx, struct AudioData* data) {
	int rate = Audio_AdjustSampleRate(data->sampleRate, data->rate);
	ctx->channels = data->channels;
	ctx->frames   = data->chunk.size / (2 * data->channels);
	ctx->step     = ((cc_uint32)rate << 12) / RATE;
	ctx->pos      = 0;
	ctx->data     = (const cc_int16*)data->chunk.data;
	return 0;
}
cc_result SoundContext_PollBusy(struct AudioContext* ctx, cc_bool* isBusy) { *isBusy = ctx->data != NULL; return 0; }

cc_bool Audio_DescribeError(cc_result res, cc_string* dst) { return false; }

/* streams are for music, which there is none of */
cc_result StreamContext_SetFormat(struct AudioContext* ctx, int channels, int sampleRate, int playbackRate) { return ERR_NOT_SUPPORTED; }
cc_result StreamContext_Enqueue(struct AudioContext* ctx, struct AudioChunk* chunk) { return ERR_NOT_SUPPORTED; }
cc_result StreamContext_Play(struct AudioContext* ctx) { return ERR_NOT_SUPPORTED; }
cc_result StreamContext_Pause(struct AudioContext* ctx) { return ERR_NOT_SUPPORTED; }
cc_result StreamContext_Update(struct AudioContext* ctx, int* inUse) { return ERR_NOT_SUPPORTED; }

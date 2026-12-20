/*
 * menuUnits.c
 *
 * Copyright (C) 2026 tunefish.at
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * This file is part of OpenElixir-02, based on the LXR firmware. It is
 * licensed under the GNU General Public License version 3, with the
 * additional permission and terms in NOTICE.md. See LICENSE and NOTICE.md in
 * the root of the repository.
 *
 * Units on the edit page: the value of a voice parameter in its physical unit
 * next to the stored number, e.g. "64 (148 ms)". The conversions use the same
 * formulas (and where possible the same functions) as the sound engine. They
 * only run when the edit page is drawn, never in the audio path.
 */
#include "menu/menuUnits.h"
#include "menu/menu.h"
#include "Preset/KitEngines.h"
#include "Soundengine/DSPAudio/VoiceSlot.h"
#include "Soundengine/DSPAudio/SlopeEg2.h"
#include "Soundengine/DSPAudio/Decay.h"
#include "Soundengine/DSPAudio/ResonantFilter.h"
#include "Soundengine/DSPAudio/ModalResonator.h"
#include "Soundengine/DSPAudio/DjFilter.h"
#include "Soundengine/DSPAudio/FX/Delay.h"
#include "Soundengine/DSPAudio/FX/Distortion.h"
#include "Soundengine/DSPAudio/mixer.h"
#include "Soundengine/FxBus.h"
#include "Soundengine/MIDI/valueShaper.h"
#include "Soundengine/globals.h"
#include "Soundengine/config.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

//envelopes advance once per audio block
#define UNITS_BLOCK_MS		(1000.f * OUTPUT_DMA_SIZE / REAL_FS)
#define UNITS_PI			3.14159265f
#define UNITS_DECIMATION_SHAPER	-0.7f		//MidiParser.c, VOICE_DECIMATION
#define UNITS_SNAP_REDUCTION	0.2f		//snapEg.c
#define UNITS_TRANSIENT_SNAP	0			//transient waveforms: snap, offset, then samples
#define UNITS_TRANSIENT_OFFSET	1
#define UNITS_LFO_MAX_F		200.f		//lfo.h, LFO_MAX_F
//DjFilter.c
#define UNITS_DJ_LP_OPEN	20000.f
#define UNITS_DJ_LP_CLOSED	40.f
#define UNITS_DJ_HP_OPEN	20.f
#define UNITS_DJ_HP_CLOSED	8000.f
#define UNITS_DJ_DAMPING_MIN	1.414f
#define UNITS_DJ_DAMPING_MAX	0.05f

//------------------------------------------------------------------------------------
static float units_x(const uint8_t v)
{
	return v / 127.f;
}
//------------------------------------------------------------------------------------
static uint8_t units_print(char* buf, const long value, const char* unit)
{
	snprintf(buf, MENU_UNITS_LEN, "%ld %s", value, unit);
	return 1;
}
//a sign also for positive values (offsets: semitones, cents, dB)
static uint8_t units_printSigned(char* buf, const long value, const char* unit)
{
	snprintf(buf, MENU_UNITS_LEN, value > 0 ? "+%ld %s" : "%ld %s", value, unit);
	return 1;
}
//------------------------------------------------------------------------------------
static uint8_t units_dB(char* buf, const float gain)
{
	if(gain <= 0.f)
	{
		snprintf(buf, MENU_UNITS_LEN, "-inf dB");
		return 1;
	}
	return units_printSigned(buf, lroundf(20.f * log10f(gain)), "dB");
}
//------------------------------------------------------------------------------------
//an envelope phase that moves by inc per block: the time until it is done. skipFirst: the
//first block already plays the first step (attack, pitch decay), so it takes one block less
static uint8_t units_egTime(char* buf, const float inc, const uint8_t skipFirst)
{
	if(inc <= 0.f)
	{
		snprintf(buf, MENU_UNITS_LEN, "inf ms");
		return 1;
	}
	const float blocks = ceilf(1.f / inc) - (skipFirst ? 1.f : 0.f);
	return units_print(buf, lroundf(blocks * UNITS_BLOCK_MS), "ms");
}
//------------------------------------------------------------------------------------
//oscillator pitch: the frequency and the note it gives for the base note C4 (60), the note a
//step plays unless it has its own; v is the stored coarse value (60 = no offset)
static uint8_t units_pitch(char* buf, const uint8_t v, const uint8_t fine)
{
	const uint8_t note = v;		//60 + (v - 60)
	const float fineRatio = 1.f + (units_x(fine) - 0.5f) * (1.05946309f - 1.f);
	const float freq = 440.f * powf(2.f, (note - 69) / 12.f) * fineRatio;
	//the edit page's note name without its spaces (" C 4" -> "C4")
	char name[4];
	menu_noteNameLong(note, name);
	char n[5];
	uint8_t len = 0;
	for(uint8_t i=0;i<4;i++)
	{
		if(name[i] != ' ')
			n[len++] = name[i];
	}
	n[len] = 0;
	//no space before Hz: the top notes need 16 characters as it is
	snprintf(buf, MENU_UNITS_LEN, "%ldHz %s", lroundf(freq), n);
	return 1;
}
//------------------------------------------------------------------------------------
//cutoff of a one-pole low-pass y += c*(x - y); "open" from the Nyquist limit up (c = 1: passes all)
static uint8_t units_onePole(char* buf, const float c)
{
	const float fc = c >= 1.f ? REAL_FS : -REAL_FS / (2.f * UNITS_PI) * logf(1.f - c);
	if(fc >= REAL_FS / 2.f)
	{
		snprintf(buf, MENU_UNITS_LEN, "open");
		return 1;
	}
	return units_print(buf, lroundf(fc), "Hz");
}
//------------------------------------------------------------------------------------
//the delay time of the FX delay from its time (P1) and range (P2), as the delay computes it
static uint8_t units_delayTime(char* buf, const uint8_t time, const uint8_t range)
{
	Delay d;
	d.delayType = activeParameters[PAR_FX_DELAY_TYPE];
	d.range = units_x(range);
	const float samples = calcDelayTime(&d, units_x(time) * d.range);
	return units_print(buf, lroundf(samples * 1000.f / REAL_FS), "ms");
}
//------------------------------------------------------------------------------------
//FX parameters P1-P4: their meaning depends on the FX type (FxBus_updateParameter)
static uint8_t units_fx(const uint8_t idx, const uint8_t v, char* buf)
{
	const float x = units_x(v);
	switch(activeParameters[PAR_FX_TYPE])
	{
	case FX_DISTORTION:
	{
		const uint8_t type = activeParameters[PAR_FX_DIST_TYPE];
		switch(idx)
		{
		case 0:		//drive: input gain
		{
			//the tube's mono path (routed to a single output) has a smaller range
			const uint8_t mono = activeParameters[PAR_FX_ROUTING] >= MIXER_ROUTING_DAC1_L;
			const float gain = type == DISTORTION_RAT ? 1.f + x * 2304.f : (type == DISTORTION_TUBE && mono) ? 1.f + x : 1.f + x * 4.f;
			return units_dB(buf, gain);
		}
		case 1:		//tube: output gain, fold: offset before folding, rat: feedback (no unit)
			if(type == DISTORTION_TUBE)
				return units_dB(buf, 1.f + 1.1f * x);
			if(type == DISTORTION_FOLD)
				return units_print(buf, lroundf(x * 100.f), "%");
			return 0;
		case 2:		//tone: one-pole low-pass
			return units_onePole(buf, 0.06537948995454451662f + x * 0.92410701734426630737f);
		default:	//volume
			return units_dB(buf, x);
		}
	}
	case FX_RING:
		return idx == 0 ? units_print(buf, lroundf(x * 880.f), "Hz") : 0;
	case FX_COMPRESSOR:
		switch(idx)
		{
		case 0:		return units_print(buf, lroundf(0.03f + x * 100.f), "ms");		//attack
		case 1:		return units_print(buf, lroundf(25.f + x * 175.f), "ms");		//release
		case 2:		return units_printSigned(buf, lroundf(-96.f + x * 96.f), "dB");	//threshold
		default:	return units_dB(buf, 1.f + x * 2.f);							//makeup gain
		}
	case FX_DELAY:
		switch(idx)
		{
		case 0:		return units_delayTime(buf, v, activeParameters[PAR_FX_P2]);	//time
		case 1:		return units_delayTime(buf, activeParameters[PAR_FX_P1], v);	//range: the resulting time
		case 2:		//tone of the feedback: at 0 the echo stands still
			if(v == 0)
			{
				snprintf(buf, MENU_UNITS_LEN, "frozen");
				return 1;
			}
			return units_onePole(buf, x * x);
		default:	return units_print(buf, lroundf(x * 100.f), "%");			//feedback
		}
	default:
		return 0;
	}
}
//------------------------------------------------------------------------------------
//parameters that don't belong to a voice
static uint8_t units_global(const uint16_t par, const uint8_t v, char* buf)
{
	const float x = units_x(v);
	switch(par)
	{
	case PAR_VOICE_DECIMATION_ALL:		//global srt: the sample rate of a voice with srt 127
		return units_print(buf, lroundf(REAL_FS * valueShaperF2F(x, UNITS_DECIMATION_SHAPER)), "Hz");
	case PAR_FX_P1:
	case PAR_FX_P2:
	case PAR_FX_P3:
	case PAR_FX_P4:
		return units_fx((uint8_t)(par - PAR_FX_P1), v, buf);
	case PAR_DJ_FILTER:
	{
		//off around the center, below it a low-pass, above it a high-pass (DjFilter.c)
		const int16_t offset = (int16_t)v - DJ_FILTER_OFF;
		const int16_t amount = (offset < 0 ? -offset : offset) - DJ_FILTER_DEAD_ZONE;
		if(amount <= 0)
		{
			snprintf(buf, MENU_UNITS_LEN, "off");
			return 1;
		}
		float pos = amount / (float)(DJ_FILTER_OFF - DJ_FILTER_DEAD_ZONE);
		if(pos > 1.f) pos = 1.f;
		const float fc = offset < 0 ? UNITS_DJ_LP_OPEN * powf(UNITS_DJ_LP_CLOSED / UNITS_DJ_LP_OPEN, pos) :
				UNITS_DJ_HP_OPEN * powf(UNITS_DJ_HP_CLOSED / UNITS_DJ_HP_OPEN, pos);
		snprintf(buf, MENU_UNITS_LEN, "%s %ld Hz", offset < 0 ? "LP" : "HP", lroundf(fc));
		return 1;
	}
	case PAR_DJ_RESO:		//resonance peak at the cutoff: 1/k
		return units_dB(buf, 1.f / (UNITS_DJ_DAMPING_MIN * powf(UNITS_DJ_DAMPING_MAX / UNITS_DJ_DAMPING_MIN, x)));
	case PAR_MORPH:			//0-255: share of the morph kit
		return units_print(buf, lroundf(v * 100.f / 256.f), "%");
	case PAR_SHUFFLE:		//swing: the second 16th of a pair is delayed by up to 2/3 of a 16th
		return units_print(buf, lroundf(50.f + 100.f / 3.f * x), "%");
	default:
		return 0;
	}
}
//------------------------------------------------------------------------------------
//filter type of a slot as the engine uses it (stored menu index + 1)
static uint8_t units_filterType(const uint8_t slot)
{
	return activeParameters[PAR_FILTER_TYPE_1 + slot] + 1;
}
//the state variable filter types; LP2 and off follow other formulas
static uint8_t units_isSvf(const uint8_t slot)
{
	const uint8_t type = units_filterType(slot);
	return type >= FILTER_LP && type < FILTER_NAIVE_2_POLE;
}
//------------------------------------------------------------------------------------
static float units_filterF(const uint8_t v)
{
	return valueShaperF2F(units_x(v), FILTER_SHAPER) * (0.5f*0.90f);
}
//------------------------------------------------------------------------------------
//engine specific parameter (role) of a slot
static uint8_t units_role(const uint8_t slot, const uint8_t role, const uint8_t v, char* buf)
{
	const float x = units_x(v);
	switch(kitEngines[slot])
	{
	case ENGINE_DRUM:
	case ENGINE_SNARE:
		if(role == 1)		//pitch EG decay
			return units_egTime(buf, DecayEg_calcTime(v), 1);
		if(role == 2)		//pitch EG amount: peak pitch factor 1 + amount
			return units_printSigned(buf, lroundf(12.f * log2f(1.f + x*x*PITCH_AMOUNT_FACTOR)), "st");
		if(kitEngines[slot] == ENGINE_DRUM)
		{
			if(role == 4)	//FM amount or mix
				return units_print(buf, lroundf(x * 100.f), "%");
			if(role == 5)	//modulator pitch (fine fixed at the middle)
				return units_pitch(buf, v, 64);
		}
		else
		{
			if(role == 4)	//noise share of the mix
				return units_print(buf, lroundf(x * 100.f), "%");
			if(role == 5)	//noise sample rate
				return units_print(buf, lroundf(x * 22000.f), "Hz");
		}
		return 0;

	case ENGINE_CYMBAL:
	case ENGINE_HIHAT:
		if(role == 2 || role == 5)	//modulator pitch
			return units_pitch(buf, v, 64);
		if(role == 3 || role == 4)	//modulator gain
			return units_print(buf, lroundf(x * 100.f), "%");
		return 0;

#if HAVE_ENGINE_MODAL
	case ENGINE_MODAL:
		switch(role)
		{
		case 1:	//damping: ring time of the first mode to -60 dB
			return units_print(buf, lroundf(30.f * powf(300.f, x)), "ms");
		case 3:	//brightness: level tilt over the modes
			return units_printSigned(buf, lroundf(-1.5f * (1.f - x) * 20.f * log10f(2.f)), "dB/oct");
		case 4:	//strike position from the edge
			return units_print(buf, lroundf((0.02f + 0.48f * x) * 100.f), "%");
		case 5:	//hardness: length of the exciter
		{
			const float soft = 1.f - x;
			const uint8_t exciter = activeParameters[slot_rolePar[slot][0]];
			const uint32_t len = exciter == MODAL_EXC_MALLET ?
					2 + (uint32_t)(soft * soft * 0.006f * MODAL_SAMPLE_RATE) :
					(uint32_t)((0.001f + soft * soft * 0.08f) * MODAL_SAMPLE_RATE);
			return units_print(buf, lroundf(len * 1000000.f / MODAL_SAMPLE_RATE), "us");
		}
		default:
			return 0;
		}
#endif
	default:
		return 0;
	}
}
//------------------------------------------------------------------------------------
uint8_t menuUnits_text(const uint16_t par, const uint8_t v, char* buf)
{
	if(units_global(par, v, buf))
		return 1;
	const uint8_t slot = kitEngines_slotOfParam(par);
	if(slot >= NUM_VOICE_SLOTS)
		return 0;
	for(uint8_t role=0;role<NUM_SLOT_ROLES;role++)
	{
		if(slot_rolePar[slot][role] == par)
			return units_role(slot, role, v, buf);
	}

	const float x = units_x(v);
	//the same parameter of slot 1 (slot 6 decay B maps to decay)
	switch(kitEngines_mapParam(par, slot, 0))
	{
	case PAR_COARSE1:
		return units_pitch(buf, v, activeParameters[PAR_FINE1 + 2*slot]);
	case PAR_FINE1:
	{
		const float ratio = 1.f + (x - 0.5f) * (1.05946309f - 1.f);
		return units_printSigned(buf, lroundf(1200.f * log2f(ratio)), "ct");
	}
	case PAR_VELOA1:
		return units_egTime(buf, slopeEg2_calcAttack(v), 1);
	case PAR_VELOD1:
		return units_egTime(buf, slopeEg2_calcDecay(v), 0);
	case PAR_FILTER_FREQ_1:
	{
		if(!units_isSvf(slot))
			return 0;
		//the filter's actual cutoff from its coefficient g = tan(pi f)
		const float g = fastTan(UNITS_PI * units_filterF(v));
		return units_print(buf, lroundf(atanf(g) / UNITS_PI * REAL_FS), "Hz");
	}
	case PAR_RESO_1:
	{
		if(!units_isSvf(slot))
			return 0;
		//resonance peak 1/(2R) as in SVF_setReso; the top cutoff forces R = 1
		float r = 1.f - x;
		if(r < 0.1f) r = 0.02f;
		if(units_filterF(activeParameters[PAR_FILTER_FREQ_1 + slot]) >= 0.4499f) r = 1.f;
		return units_dB(buf, 1.f / (2.f * r));
	}
	case PAR_FILTER_DRIVE_1:
		return units_dB(buf, 0.4f + x*x*6.f);
	case PAR_DRIVE1:
	{
		//waveshaper slope at 0 (full scale stays full scale), see setDistortionShape
		const float s = x - 0.0078125f;
		return units_dB(buf, (1.f + s) / (1.f - s));
	}
	case PAR_VOL1:
		return units_dB(buf, x);
	case PAR_TRANS1_VOL:
	{
		const uint8_t wave = activeParameters[PAR_TRANS1_WAVE + slot];
		if(wave == UNITS_TRANSIENT_SNAP)		//peak of the pitch snap
			return units_printSigned(buf, lroundf(12.f * log2f(1.f + 24.f * x)), "st");
		if(wave == UNITS_TRANSIENT_OFFSET)		//start phase of the oscillators
			return units_print(buf, lroundf(90.f * (1.f - x)), "deg");
		return units_print(buf, lroundf(x * 100.f), "%");
	}
	case PAR_TRANS1_FREQ:
	{
		const uint8_t wave = activeParameters[PAR_TRANS1_WAVE + slot];
		const float pitch = 1.f + ((v/33.9f) - 0.75f);
		if(wave == UNITS_TRANSIENT_SNAP)		//length of the pitch snap
			return units_print(buf, lroundf(ceilf(1.f / (UNITS_SNAP_REDUCTION * pitch)) * UNITS_BLOCK_MS), "ms");
		if(wave == UNITS_TRANSIENT_OFFSET)		//not used
			return 0;
		return units_printSigned(buf, lroundf(12.f * log2f(pitch)), "st");
	}
	case PAR_PWM_1:
		return units_print(buf, lroundf(x * 50.f), "%");
	case PAR_VOICE_DECIMATION1:
	{
		//sample rate of the voice, including the global srt
		const float all = valueShaperF2F(units_x(activeParameters[PAR_VOICE_DECIMATION_ALL]), UNITS_DECIMATION_SHAPER);
		return units_print(buf, lroundf(REAL_FS * valueShaperF2F(x, UNITS_DECIMATION_SHAPER) * all), "Hz");
	}
	case PAR_PAN1:
	{
		//position as the number shows it: -63 = all left, 0 = center, +64 = all right
		const int n = v - 63;
		if(n == 0)
			snprintf(buf, MENU_UNITS_LEN, "center");
		else
			snprintf(buf, MENU_UNITS_LEN, "%ld%% %5s", lroundf(n < 0 ? -n * 100.f / 63.f : n * 100.f / 64.f), n < 0 ? "left" : "right");
		return 1;
	}
	case PAR_VELO_MOD_AMT_1:
	case PAR_AMOUNT_LFO1:
		//up and down around the set value (velocity, LFO)
		snprintf(buf, MENU_UNITS_LEN, "+-%ld %%", lroundf(x * 100.f));
		return 1;
	case PAR_FREQ_LFO1:
	{
		//synced to the tempo: this value isn't used
		if(activeParameters[PAR_SYNC_LFO1 + slot])
			return 0;
		//lfo_setFreq: (v+1)/128 cubed; in Hz with two decimals (the only fractional unit), as most
		//of the range is below 1 Hz
		const float f = (1.f + v) / 128.f;
		const long centiHz = lroundf(f * f * f * UNITS_LFO_MAX_F * 100.f);
		snprintf(buf, MENU_UNITS_LEN, "%ld.%02ld Hz", centiHz / 100, centiHz % 100);
		return 1;
	}
	case PAR_OFFSET_LFO1:		//start phase on a retrigger
		return units_print(buf, lroundf(x * 360.f), "deg");
	default:
		return 0;
	}
}
//------------------------------------------------------------------------------------
//the row: the number in its 3 columns, then the unit right-aligned between brackets in fixed
//columns, so nothing moves while the value changes: "  1 (     1 ms)"
#define UNITS_FIELD		10		//characters between the brackets
void menuUnits_appendToRow(const uint16_t par, const uint8_t v, char* row)
{
	char unit[MENU_UNITS_LEN];
	if(!menuUnits_text(par, v, unit))
		return;
	//too long (the pitch of the top notes "11843Hz F#9", the DJ filter "LP 18011 Hz"): without
	//its spaces, the last one first
	size_t len = strlen(unit);
	for(size_t i=len;i>0 && len > UNITS_FIELD;i--)
	{
		if(unit[i-1] == ' ')
		{
			memmove(&unit[i-1], &unit[i], len - i + 1);
			len--;
		}
	}
	if(len > UNITS_FIELD)
		return;		//the number alone, as without a unit

	//the number as the value switch wrote it: right-aligned in the last 3 columns
	char num[3];
	memcpy(num, &row[13], 3);
	memset(row, ' ', 16);
	memcpy(row, num, 3);
	row[4] = '(';
	memcpy(&row[5 + UNITS_FIELD - len], unit, len);
	row[5 + UNITS_FIELD] = ')';
}

/*
 *  libjpeg-xt-facing half of the decoder - see jxt_decode.h.
 *
 *  This file is part of the Bevara filters, GPL-3.0-or-later.
 */

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "interface/types.hpp"
#include "interface/hooks.hpp"
#include "interface/tagitem.hpp"
#include "interface/parameters.hpp"
#include "interface/jpeg.hpp"
#include "tools/traits.hpp"

#include "jxt_decode.h"

/* (more than any JPEG of a browser page; and a 32-bit address space) */
#define JXT_MAX_PIXELS (128u * 1024 * 1024)

struct Source
{
	const unsigned char *data;
	size_t size, at;
};

static JPG_LONG read_hook(struct JPG_Hook *hook, struct JPG_TagItem *tags)
{
	struct Source *s = (struct Source *)hook->hk_pData;
	switch (tags->GetTagData(JPGTAG_FIO_ACTION))
	{
	case JPGFLAG_ACTION_READ:
	{
		UBYTE *buffer = (UBYTE *)tags->GetTagPtr(JPGTAG_FIO_BUFFER);
		size_t n = (size_t)tags->GetTagData(JPGTAG_FIO_SIZE);
		if (n > s->size - s->at)
			n = s->size - s->at;
		memcpy(buffer, s->data + s->at, n);
		s->at += n;
		return (JPG_LONG)n;
	}
	case JPGFLAG_ACTION_SEEK:
	{
		long long to = (long long)(JPG_LONG)tags->GetTagData(JPGTAG_FIO_OFFSET);
		switch ((JPG_LONG)tags->GetTagData(JPGTAG_FIO_SEEKMODE))
		{
		case JPGFLAG_OFFSET_CURRENT:
			to += (long long)s->at;
			break;
		case JPGFLAG_OFFSET_END:
			to += (long long)s->size;
			break;
		}
		if (to < 0 || to > (long long)s->size)
			return -1;
		s->at = (size_t)to;
		return 0;
	}
	}
	return 0;
}

struct Frame
{
	void *samples, *alpha;
	unsigned int width, height; /* (the height rounded up to whole stripes) */
	int components, size, alpha_size;
	UBYTE type, alpha_type;
};

/* The whole frame is in memory: every request gets the same rows, addressed
 * from the top of the picture. Its height is that of whole stripes of eight
 * lines: the library writes the last one in full, and given a frame that
 * stops at the last line it gets that stripe of a residual wrong. */
static JPG_LONG frame_hook(struct JPG_Hook *hook, struct JPG_TagItem *tags)
{
	struct Frame *f = (struct Frame *)hook->hk_pData;
	if (tags->GetTagData(JPGTAG_BIO_ACTION) == JPGFLAG_BIO_REQUEST)
	{
		const UWORD comp = (UWORD)tags->GetTagData(JPGTAG_BIO_COMPONENT);
		tags->SetTagPtr(JPGTAG_BIO_MEMORY, (UBYTE *)f->samples + (size_t)comp * f->size);
		tags->SetTagData(JPGTAG_BIO_WIDTH, f->width);
		tags->SetTagData(JPGTAG_BIO_HEIGHT, f->height);
		tags->SetTagData(JPGTAG_BIO_BYTESPERROW, (JPG_LONG)f->width * f->components * f->size);
		tags->SetTagData(JPGTAG_BIO_BYTESPERPIXEL, f->components * f->size);
		tags->SetTagData(JPGTAG_BIO_PIXELTYPE, f->type);
	}
	return 0;
}

static JPG_LONG alpha_hook(struct JPG_Hook *hook, struct JPG_TagItem *tags)
{
	struct Frame *f = (struct Frame *)hook->hk_pData;
	if (tags->GetTagData(JPGTAG_BIO_ACTION) == JPGFLAG_BIO_REQUEST)
	{
		tags->SetTagPtr(JPGTAG_BIO_MEMORY, f->alpha);
		tags->SetTagData(JPGTAG_BIO_WIDTH, f->width);
		tags->SetTagData(JPGTAG_BIO_HEIGHT, f->height);
		tags->SetTagData(JPGTAG_BIO_BYTESPERROW, (JPG_LONG)f->width * f->alpha_size);
		tags->SetTagData(JPGTAG_BIO_BYTESPERPIXEL, f->alpha_size);
		tags->SetTagData(JPGTAG_BIO_PIXELTYPE, f->alpha_type);
	}
	return 0;
}

/* the library's own choice of sample type, as its command-line tool makes it */
static void sample_type(int precision, bool is_float, bool convert, JXTSampleType *type, UBYTE *ctype, int *size)
{
	if (is_float && !convert)
		*type = JXT_SAMPLES_FLOAT, *ctype = CTYP_FLOAT, *size = sizeof(FLOAT);
	else if (precision > 8)
		*type = is_float ? JXT_SAMPLES_FLOAT : JXT_SAMPLES_16, *ctype = CTYP_UWORD, *size = sizeof(UWORD);
	else
		*type = JXT_SAMPLES_8, *ctype = CTYP_UBYTE, *size = sizeof(UBYTE);
}

static float half_to_float(UWORD h)
{
	const int exponent = (h >> 10) & 0x1f, mantissa = h & 0x3ff;
	float v = exponent == 0 ? ldexpf((float)mantissa, -24) : exponent == 31 ? (mantissa ? NAN : INFINITY) : ldexpf((float)(mantissa | 0x400), exponent - 25);
	return h & 0x8000 ? -v : v;
}

/* half-floats, which the library gives when it converts floating point
 * samples itself, become floats in place */
static void *halves_to_floats(void *halves, size_t count)
{
	float *f = (float *)malloc(count * sizeof(float));
	size_t i;
	if (f)
		for (i = 0; i < count; i++)
			f[i] = half_to_float(((UWORD *)halves)[i]);
	free(halves);
	return f;
}

static int decode(const unsigned char *data, size_t size, JXTPicture *out, class JPEG *jpeg)
{
	struct Source source = {data, size, 0};
	struct JPG_Hook io(read_hook, &source);
	struct JPG_TagItem read_tags[] = {JPG_PointerTag(JPGTAG_HOOK_IOHOOK, &io), JPG_EndTag};
	UBYTE subx[4], suby[4];
	struct JPG_TagItem alpha_tags[] = {
		JPG_ValueTag(JPGTAG_IMAGE_PRECISION, 0), JPG_ValueTag(JPGTAG_IMAGE_IS_FLOAT, false), JPG_ValueTag(JPGTAG_IMAGE_OUTPUT_CONVERSION, true),
		JPG_ValueTag(JPGTAG_ALPHA_MATTE(0), 0), JPG_ValueTag(JPGTAG_ALPHA_MATTE(1), 0), JPG_ValueTag(JPGTAG_ALPHA_MATTE(2), 0), JPG_EndTag};
	struct JPG_TagItem info[] = {
		JPG_ValueTag(JPGTAG_IMAGE_WIDTH, 0), JPG_ValueTag(JPGTAG_IMAGE_HEIGHT, 0), JPG_ValueTag(JPGTAG_IMAGE_DEPTH, 0),
		JPG_ValueTag(JPGTAG_IMAGE_PRECISION, 0), JPG_ValueTag(JPGTAG_IMAGE_IS_FLOAT, false), JPG_ValueTag(JPGTAG_IMAGE_OUTPUT_CONVERSION, true),
		JPG_ValueTag(JPGTAG_ALPHA_MODE, JPGFLAG_ALPHA_OPAQUE), JPG_PointerTag(JPGTAG_ALPHA_TAGLIST, alpha_tags),
		JPG_PointerTag(JPGTAG_IMAGE_SUBX, subx), JPG_PointerTag(JPGTAG_IMAGE_SUBY, suby), JPG_ValueTag(JPGTAG_IMAGE_SUBLENGTH, 4), JPG_EndTag};
	const char *why = NULL;
	struct Frame f;
	JXTSampleType type;
	int i, ok;

	if (!jpeg->Read(read_tags) || !jpeg->GetInformation(info))
	{
		jpeg->LastError(why);
		if (why)
			strncpy(out->message, why, sizeof(out->message) - 1);
		return JXT_ERR_BITSTREAM;
	}
	memset(&f, 0, sizeof(f));
	f.width = (unsigned int)info[0].ti_Data.ti_lData;
	f.height = (unsigned int)info[1].ti_Data.ti_lData;
	f.components = (int)info[2].ti_Data.ti_lData;
	out->precision = (int)info[3].ti_Data.ti_lData;
	if (f.width == 0 || f.height == 0 || f.width > JXT_MAX_PIXELS / f.height || (f.components != 1 && f.components != 3) || out->precision < 1 || out->precision > 16)
		return JXT_ERR_UNSUPPORTED;
	sample_type(out->precision, info[4].ti_Data.ti_lData != 0, info[5].ti_Data.ti_lData != 0, &out->type, &f.type, &f.size);
	out->alpha_mode = (int)info[6].ti_Data.ti_lData;
	if (out->alpha_mode)
	{
		out->alpha_precision = (int)alpha_tags[0].ti_Data.ti_lData;
		if (out->alpha_precision < 1 || out->alpha_precision > 16)
			out->alpha_mode = 0;
		else
		{
			sample_type(out->alpha_precision, alpha_tags[1].ti_Data.ti_lData != 0, alpha_tags[2].ti_Data.ti_lData != 0, &out->alpha_type, &f.alpha_type, &f.alpha_size);
			for (i = 0; i < 3; i++)
				out->matte[i] = (float)alpha_tags[3 + i].ti_Data.ti_lData;
		}
	}
	out->width = f.width;
	out->height = f.height;
	out->components = f.components;

	f.height = (f.height + 7) & ~7u;
	f.samples = calloc((size_t)f.width * f.height, (size_t)f.components * f.size);
	if (out->alpha_mode)
		f.alpha = calloc((size_t)f.width * f.height, (size_t)f.alpha_size);
	if (!f.samples || (out->alpha_mode && !f.alpha))
	{
		free(f.samples);
		free(f.alpha);
		return JXT_ERR_MEMORY;
	}
	{
		/* eight lines at a time: given the whole picture at once, the library
		 * only fills the first stripe of a hierarchical frame, and leaves the
		 * last one of a residual undone when the height is not a multiple of 8 */
		struct JPG_Hook frame(frame_hook, &f), opacity(alpha_hook, &f);
		struct JPG_TagItem tags[] = {
			JPG_PointerTag(JPGTAG_BIH_HOOK, &frame), JPG_PointerTag(JPGTAG_BIH_ALPHAHOOK, &opacity),
			JPG_ValueTag(JPGTAG_DECODER_MINY, 0), JPG_ValueTag(JPGTAG_DECODER_MAXY, 7),
			JPG_ValueTag(JPGTAG_DECODER_UPSAMPLE, true), JPG_ValueTag(JPGTAG_DECODER_INCLUDE_ALPHA, out->alpha_mode != 0), JPG_EndTag};
		unsigned int y = 0;
		do
		{
			const unsigned int last = out->height - y > 8 ? y + 8 : out->height;
			tags[2].ti_Data.ti_lData = y;
			tags[3].ti_Data.ti_lData = last - 1;
			ok = jpeg->DisplayRectangle(tags) != 0;
			y = last;
		} while (ok && y < out->height);
	}
	out->samples = f.samples;
	out->alpha = f.alpha;
	if (!ok)
	{
		jpeg->LastError(why);
		if (why)
			strncpy(out->message, why, sizeof(out->message) - 1);
		return JXT_ERR_BITSTREAM;
	}
	/* half-floats when the library converted them */
	type = out->type;
	if (type == JXT_SAMPLES_FLOAT && f.type == CTYP_UWORD && !(out->samples = halves_to_floats(out->samples, (size_t)f.width * out->height * f.components)))
		return JXT_ERR_MEMORY;
	if (out->alpha_mode && out->alpha_type == JXT_SAMPLES_FLOAT && f.alpha_type == CTYP_UWORD && !(out->alpha = halves_to_floats(out->alpha, (size_t)f.width * out->height)))
		return JXT_ERR_MEMORY;
	return JXT_OK;
}

int jxt_decode(const unsigned char *data, size_t size, JXTPicture *out)
{
	class JPEG *jpeg;
	int ret;

	memset(out, 0, sizeof(*out));
	jpeg = JPEG::Construct(NULL);
	if (!jpeg)
		return JXT_ERR_MEMORY;
	ret = decode(data, size, out, jpeg);
	JPEG::Destruct(jpeg);
	if (ret != JXT_OK)
		jxt_free(out);
	return ret;
}

void jxt_free(JXTPicture *picture)
{
	free(picture->samples);
	free(picture->alpha);
	picture->samples = picture->alpha = NULL;
}

/* one sample on [0, 1] */
static float sample(JXTSampleType type, int precision, const void *base, size_t i)
{
	switch (type)
	{
	case JXT_SAMPLES_8:
		return ((const unsigned char *)base)[i] / 255.0f;
	case JXT_SAMPLES_16:
		return ((const unsigned short *)base)[i] / (float)((1u << precision) - 1);
	default:
	{
		const float v = ((const float *)base)[i];
		return v > 0 ? v : 0; /* (and NaN) */
	}
	}
}

static unsigned char to_byte(float v, int linear)
{
	if (!(v > 0))
		return 0;
	if (v >= 1)
		return 255;
	if (linear)
		v = v <= 0.0031308f ? 12.92f * v : 1.055f * powf(v, 1 / 2.4f) - 0.055f;
	return (unsigned char)(v * 255 + 0.5f);
}

unsigned char *jxt_to_rgb(const JXTPicture *p)
{
	const size_t count = (size_t)p->width * p->height;
	const int linear = p->type == JXT_SAMPLES_FLOAT;
	unsigned char *rgb = (unsigned char *)malloc(count * 3);
	size_t i;
	int c;

	if (!rgb)
		return NULL;
	for (i = 0; i < count; i++)
	{
		const float a = p->alpha_mode ? sample(p->alpha_type, p->alpha_precision, p->alpha, i) : 1;
		const float opacity = a < 1 ? a : 1;
		for (c = 0; c < 3; c++)
		{
			float v = sample(p->type, p->precision, p->samples, i * p->components + (p->components == 3 ? c : 0));
			/* on white: the colour that was coded, then what shows through */
			switch (p->alpha_mode)
			{
			case 1:
				v = v * opacity + (1 - opacity);
				break;
			case 2:
				v = v + (1 - opacity);
				break;
			case 3:
				v = v - (1 - opacity) * sample(p->type, p->precision, &p->matte[c], 0) + (1 - opacity);
				break;
			}
			rgb[i * 3 + c] = to_byte(v, linear);
		}
	}
	return rgb;
}

/*
 *  Minimal C surface over libjpeg-xt (Thomas Richter's JPEG and JPEG XT
 *  codec), free of both its types and GPAC's: jxt_decode.cpp is the only file
 *  that sees the library, and it builds natively too.
 *
 *  This file is part of the Bevara filters, GPL-3.0-or-later.
 */

#ifndef _JXT_DECODE_H_
#define _JXT_DECODE_H_

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum
{
	JXT_SAMPLES_8,     /* unsigned char */
	JXT_SAMPLES_16,    /* unsigned short, of 'precision' bits */
	JXT_SAMPLES_FLOAT  /* float, linear light, 1.0 being diffuse white */
} JXTSampleType;

typedef struct
{
	unsigned int width, height;
	int components;      /* 1 grey, 3 RGB */
	int precision;       /* bits of the integer samples */
	JXTSampleType type;
	void *samples;       /* components interleaved, rows without padding */
	/* opacity, when the file has some: a single channel of the same type */
	int alpha_mode;      /* 0 none, 1 regular, 2 premultiplied, 3 matte removal */
	int alpha_precision;
	JXTSampleType alpha_type;
	void *alpha;
	float matte[3];      /* for matte removal, in the scale of the samples */
	char message[128];   /* the library's error, when it fails */
} JXTPicture;

/* Returns 0, or one of the codes below after releasing what it allocated. */
int jxt_decode(const unsigned char *data, size_t size, JXTPicture *out);
void jxt_free(JXTPicture *picture);

/* The picture as 8-bit RGB, on white when it has an opacity. Integer samples
 * are scaled to 8 bits; floating-point ones, which are linear, are clamped to
 * [0, 1] and given the sRGB curve, as an image viewer shows HDR at exposure 0.
 * The caller frees the result. */
unsigned char *jxt_to_rgb(const JXTPicture *picture);

#define JXT_OK              0
#define JXT_ERR_MEMORY     -1
#define JXT_ERR_BITSTREAM  -2   /* not a JPEG file, or a broken one */
#define JXT_ERR_UNSUPPORTED -3  /* more than three components, or of another shape */

#ifdef __cplusplus
}
#endif

#endif

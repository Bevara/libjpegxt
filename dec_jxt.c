/*
 *			GPAC - Multimedia Framework C SDK
 *
 *  This file is part of GPAC / JPEG XT decoder filter, based on libjpeg-xt
 *  (https://github.com/thorfdbg/libjpeg), Thomas Richter's reference
 *  implementation of ISO/IEC 18477 (JPEG XT) and ITU-T T.81 (JPEG).
 *
 *  Takes a whole JPEG file and outputs one raw RGB frame, with what the
 *  extension layers add: more bits, an HDR picture, lossless coding, an
 *  opacity - and the JPEG processes that are not baseline (12 bits, lossless,
 *  hierarchical). The library calls live in jxt_decode.cpp, which sees none
 *  of GPAC - see jxt_decode.h.
 *
 *  It also takes a JPEG stream from a demultiplexer (a DICOM frame), whose
 *  properties it keeps; when that source declares 16-bit grey, grey
 *  pictures leave as such, with all their bits, for a windowing filter.
 */

#include <gpac/filters.h>
#include <gpac/constants.h>
#include <string.h>
#include <stdlib.h>

#include "jxt_decode.h"

/* 16-bit grey, little endian, the stored value right-aligned: GPAC has no
 * such format, the DICOM demultiplexer and the windowing filter share it by
 * this value */
#ifndef GF_PIXEL_GREY16
#define GF_PIXEL_GREY16 GF_4CC('G', 'R', '1', '6')
#endif

typedef struct
{
	GF_FilterPid *ipid, *opid;
	/* fed by a demultiplexer rather than a file, and asked for 16-bit grey */
	Bool stream, grey16;
} GF_JXTDecCtx;

static GF_Err jxtdec_configure_pid(GF_Filter *filter, GF_FilterPid *pid, Bool is_remove)
{
	GF_JXTDecCtx *ctx = (GF_JXTDecCtx *)gf_filter_get_udta(filter);
	const GF_PropertyValue *p;

	if (is_remove)
	{
		if (ctx->opid)
		{
			gf_filter_pid_remove(ctx->opid);
			ctx->opid = NULL;
		}
		ctx->ipid = NULL;
		return GF_OK;
	}
	if (!gf_filter_pid_check_caps(pid))
		return GF_NOT_SUPPORTED;

	ctx->ipid = pid;
	gf_filter_pid_set_framing_mode(pid, GF_TRUE);

	if (!ctx->opid)
		ctx->opid = gf_filter_pid_new(filter);

	p = gf_filter_pid_get_property(pid, GF_PROP_PID_STREAM_TYPE);
	ctx->stream = (p && p->value.uint == GF_STREAM_VISUAL) ? GF_TRUE : GF_FALSE;
	if (ctx->stream)
	{
		/* the size and the display properties of the source go on: the graph
		 * is resolved from what the pid says now */
		u32 width;
		gf_filter_pid_copy_properties(ctx->opid, pid);
		p = gf_filter_pid_get_property(pid, GF_PROP_PID_PIXFMT);
		ctx->grey16 = (p && p->value.uint == GF_PIXEL_GREY16) ? GF_TRUE : GF_FALSE;
		p = gf_filter_pid_get_property(pid, GF_PROP_PID_WIDTH);
		width = p ? p->value.uint : 0;
		gf_filter_pid_set_property(ctx->opid, GF_PROP_PID_STRIDE, &PROP_UINT(width * (ctx->grey16 ? 2 : 3)));
	}
	gf_filter_pid_set_property(ctx->opid, GF_PROP_PID_STREAM_TYPE, &PROP_UINT(GF_STREAM_VISUAL));
	gf_filter_pid_set_property(ctx->opid, GF_PROP_PID_CODECID, &PROP_UINT(GF_CODECID_RAW));
	gf_filter_pid_set_property(ctx->opid, GF_PROP_PID_PIXFMT, &PROP_UINT(ctx->grey16 ? GF_PIXEL_GREY16 : GF_PIXEL_RGB));

	return GF_OK;
}

static GF_Err jxtdec_process(GF_Filter *filter)
{
	GF_FilterPacket *pck, *dst_pck;
	u8 *data, *output;
	u32 size;
	unsigned char *rgb;
	JXTPicture picture;
	int res;
	GF_JXTDecCtx *ctx = (GF_JXTDecCtx *)gf_filter_get_udta(filter);

	pck = gf_filter_pid_get_packet(ctx->ipid);
	if (!pck)
	{
		if (gf_filter_pid_is_eos(ctx->ipid))
		{
			gf_filter_pid_set_eos(ctx->opid);
			return GF_EOS;
		}
		return GF_OK;
	}
	data = (u8 *)gf_filter_pck_get_data(pck, &size);
	if (!data)
	{
		gf_filter_pid_drop_packet(ctx->ipid);
		return GF_IO_ERR;
	}

	res = jxt_decode(data, size, &picture);
	gf_filter_pid_drop_packet(ctx->ipid);

	switch (res)
	{
	case JXT_OK:
		break;
	case JXT_ERR_MEMORY:
		return GF_OUT_OF_MEM;
	case JXT_ERR_UNSUPPORTED:
		GF_LOG(GF_LOG_ERROR, GF_LOG_CODEC, ("[JXTDec] Unsupported picture: neither grey nor RGB, or too large\n"));
		return GF_NOT_SUPPORTED;
	default:
		GF_LOG(GF_LOG_ERROR, GF_LOG_CODEC, ("[JXTDec] Not a valid JPEG stream%s%s\n", picture.message[0] ? ": " : "", picture.message));
		return GF_NON_COMPLIANT_BITSTREAM;
	}

	if (ctx->grey16 && picture.components == 1 && picture.type != JXT_SAMPLES_FLOAT && !picture.alpha)
	{
		/* the samples as they are, little endian */
		u32 i, n = picture.width * picture.height;
		gf_filter_pid_set_property(ctx->opid, GF_PROP_PID_WIDTH, &PROP_UINT(picture.width));
		gf_filter_pid_set_property(ctx->opid, GF_PROP_PID_HEIGHT, &PROP_UINT(picture.height));
		gf_filter_pid_set_property(ctx->opid, GF_PROP_PID_STRIDE, &PROP_UINT(picture.width * 2));
		dst_pck = gf_filter_pck_new_alloc(ctx->opid, n * 2, &output);
		if (!dst_pck)
		{
			jxt_free(&picture);
			return GF_OUT_OF_MEM;
		}
		for (i = 0; i < n; i++)
		{
			unsigned int v = (picture.type == JXT_SAMPLES_16) ? ((unsigned short *)picture.samples)[i] : ((unsigned char *)picture.samples)[i];
			output[2 * i] = (u8)(v & 0xFF);
			output[2 * i + 1] = (u8)(v >> 8);
		}
		jxt_free(&picture);
		gf_filter_pck_set_cts(dst_pck, 0);
		gf_filter_pck_set_sap(dst_pck, GF_FILTER_SAP_1);
		gf_filter_pck_send(dst_pck);
		gf_filter_pid_set_eos(ctx->opid);
		return GF_EOS;
	}
	if (ctx->grey16)
	{
		/* not a grey picture after all: RGB, which the windowing filter does
		 * not take - the graph has to be resolved again */
		ctx->grey16 = GF_FALSE;
	}

	if (picture.type == JXT_SAMPLES_FLOAT)
		GF_LOG(GF_LOG_INFO, GF_LOG_CODEC, ("[JXTDec] High dynamic range picture, shown at exposure 0\n"));
	rgb = jxt_to_rgb(&picture);
	jxt_free(&picture);
	if (!rgb)
		return GF_OUT_OF_MEM;

	gf_filter_pid_set_property(ctx->opid, GF_PROP_PID_WIDTH, &PROP_UINT(picture.width));
	gf_filter_pid_set_property(ctx->opid, GF_PROP_PID_HEIGHT, &PROP_UINT(picture.height));
	gf_filter_pid_set_property(ctx->opid, GF_PROP_PID_STRIDE, &PROP_UINT(picture.width * 3));
	gf_filter_pid_set_property(ctx->opid, GF_PROP_PID_PIXFMT, &PROP_UINT(GF_PIXEL_RGB));

	dst_pck = gf_filter_pck_new_alloc(ctx->opid, picture.width * picture.height * 3, &output);
	if (!dst_pck)
	{
		free(rgb);
		return GF_OUT_OF_MEM;
	}
	memcpy(output, rgb, picture.width * picture.height * 3);
	free(rgb);

	gf_filter_pck_set_cts(dst_pck, 0);
	gf_filter_pck_set_sap(dst_pck, GF_FILTER_SAP_1);
	gf_filter_pck_send(dst_pck);

	gf_filter_pid_set_eos(ctx->opid);
	return GF_EOS;
}

static void jxtdec_finalize(GF_Filter *filter)
{
}

static const GF_FilterCapability JXTDecCaps[] =
	{
		CAP_UINT(GF_CAPS_INPUT, GF_PROP_PID_STREAM_TYPE, GF_STREAM_FILE),
		CAP_STRING(GF_CAPS_INPUT, GF_PROP_PID_FILE_EXT, "jpg|jpeg|jpe|jfif|jxt"),
		CAP_STRING(GF_CAPS_INPUT, GF_PROP_PID_MIME, "image/jpeg|image/jxt"),
		CAP_UINT(GF_CAPS_OUTPUT, GF_PROP_PID_STREAM_TYPE, GF_STREAM_VISUAL),
		CAP_UINT(GF_CAPS_OUTPUT, GF_PROP_PID_CODECID, GF_CODECID_RAW),
		{0},
		/* a JPEG stream, one picture per packet: what a DICOM demultiplexer sends */
		CAP_UINT(GF_CAPS_INPUT, GF_PROP_PID_STREAM_TYPE, GF_STREAM_VISUAL),
		CAP_UINT(GF_CAPS_INPUT, GF_PROP_PID_CODECID, GF_CODECID_JPEG),
		CAP_BOOL(GF_CAPS_INPUT_EXCLUDED, GF_PROP_PID_UNFRAMED, GF_TRUE),
		CAP_UINT(GF_CAPS_OUTPUT, GF_PROP_PID_STREAM_TYPE, GF_STREAM_VISUAL),
		CAP_UINT(GF_CAPS_OUTPUT, GF_PROP_PID_CODECID, GF_CODECID_RAW),
};

GF_FilterRegister JXTDecoderRegister = {
	.name = "jxtdec",
	GF_FS_SET_DESCRIPTION("JPEG XT decoder")
		GF_FS_SET_HELP("This filter decodes JPEG XT (ISO/IEC 18477) images, with their HDR, lossless and opacity layers, and the JPEG processes beyond baseline (12 bits, lossless, hierarchical), using libjpeg-xt.")
			.private_size = sizeof(GF_JXTDecCtx),
	SETCAPS(JXTDecCaps),
	.configure_pid = jxtdec_configure_pid,
	.process = jxtdec_process,
	.finalize = jxtdec_finalize,
};

const GF_FilterRegister *EMSCRIPTEN_KEEPALIVE jxtdec_register(GF_FilterSession *session)
{
	return &JXTDecoderRegister;
}

#include "filter_register.h"
__attribute__((constructor))
void register_jxtdec(void) {
    gf_filter_auto_register("jxtdec", jxtdec_register);
}

#include "xenos_init.h"
#include "dvd.h"
#include "smc.h"
#include "usb.h"

/* M111 (the user's decision, 4 December 2026, "Oui, écris M111"): the
 * screen set up by XenonOS itself with libxenon's own code (Free60,
 * drivers/xenos/xenos.c and what it calls), the first step of starting
 * without XeLL (docs/DEMARRAGE-SANS-XELL.md). XeLL runs this very code at
 * every power-on.
 *
 * Between the LIBXENON-BEGIN and LIBXENON-END marks: libxenon's text,
 * brought over by scripts/xenos_from_libxenon.py, never edited by hand.
 * Above it, the layer it stands on (registers, the controller's messages,
 * delays); below it, the trial, started by a button of the graphics
 * chip's page and, since M119 (the user's decision), once at power-on
 * (kernel/main.c, video_prepare).
 *
 * The flash (NAND) is never read: libxenon would read it in two places,
 * the AV region of the settings (only for a standard-definition cable) and
 * the kind of flash of a Corona (only with a bridge 0x70 or later); the
 * trial refuses both cases before anything is written, and the layer
 * answers without touching the flash. A wait that never ends ends after
 * WAIT_MOST reads of the same register; the controller's messages are
 * refused after MESSAGES_MOST, and outside the trial (kernel/smc.c). */

/* ---- LAYER-BEGIN */
typedef unsigned char uint8_t;
typedef unsigned short uint16_t;
typedef unsigned int uint32_t;
typedef unsigned short u16;
typedef int BOOL;
#define TRUE 1
#define FALSE 0
#ifndef NULL
#define NULL ((void *)0)
#endif

#define WAIT_MOST 200000u
#define MESSAGES_MOST 20000u

static struct {
    u32 pvr, writes, messages, refused, stuck, failed, flash;
    u32 last, same, sent;
    u8 query[16];
} xs;

#define printf(...) ((void)0)
#define uprintf(...) ((void)0)
#define assert(x) ((x) ? (void)0 : (void)xs.failed++)
#define exit layer_exit
#define malloc layer_malloc
#define free layer_free
#define memset layer_memset
#define memcpy layer_memcpy
#define xenos_id layer_xenos_id          /* kernel/xe_edram.c has its own (the 3D steps). */

static u32 edid_taken;

static void layer_start(u32 pvr) {
    xs.pvr = pvr;
    xs.writes = xs.messages = xs.refused = xs.stuck = xs.failed = xs.flash = 0;
    xs.last = xs.same = xs.sent = 0;
    edid_taken = 0;                 /* libxenon keeps the last EDID: each trial reads it again. */
}

static void layer_exit(int code) {
    (void)code;
    xs.failed++;
}

static void udelay(int us) { xo_delay_ms(us <= 0 ? 0u : ((u32)us + 999u) / 1000u); }

/* The same register read again and again: a wait. One that never ends
 * ends here, counted, with every bit set. */
static u32 watch(u32 address, u32 value) {
    if (address != xs.last) {
        xs.last = address;
        xs.same = 0;
        return value;
    }
    if (++xs.same < WAIT_MOST) return value;
    xs.stuck++;
    xs.same = 0;
    return 0xffffffffu;
}

/* libxenon's io.h: read32n/write32n the chip's own order (big-endian),
 * read32/write32 reversed (the PCI devices' order). */
static uint32_t read32n(long address) { return watch((u32)address, xo_mmio_read32be((u32)address)); }
static uint32_t read32(long address) { return watch((u32)address, xo_mmio_read32le((u32)address)); }

static void write32n(long address, uint32_t value) {
    xs.writes++;
    xs.last = 0;
    xo_mmio_write32be((u32)address, value);
}

static void write32(long address, uint32_t value) {
    xs.writes++;
    xs.last = 0;
    xo_mmio_write32le((u32)address, value);
}

static void *layer_memset(void *to, int value, unsigned int count) {
    u8 *p = to;
    while (count--) *p++ = (u8)value;
    return to;
}

static void *layer_memcpy(void *to, const void *from, unsigned int count) {
    u8 *p = to;
    const u8 *q = from;
    while (count--) *p++ = *q++;
    return to;
}

/* The EDID's room (xenos_get_edid): one at a time. */
static u8 edid_room[128u * 5u];

static void *layer_malloc(unsigned int size) {
    if (edid_taken || size > sizeof(edid_room)) return 0;
    edid_taken = 1;
    return edid_room;
}

static void layer_free(void *p) {
    if (p == (void *)edid_room) edid_taken = 0;
}

/* The controller: libxenon sends, then waits for the answer; here the two
 * make one question of kernel/smc.c, which lets through only the cable's
 * question and, during the trial, the ANA and I2C messages. Refused or
 * unanswered: an answer saying so (libxenon then gives up that step). */
static void xenon_smc_send_message(const unsigned char *msg) {
    for (u32 i = 0; i < 16u; ++i) xs.query[i] = msg[i];
    xs.sent = 1;
}

#ifndef XO_IN_LOADER
/* V1.62.0: a stop before MESSAGES_MOST, for the reading of the screen's EDID (edid_byte, below); 0: none. */
static u32 messages_stop;
#define MESSAGES_LEFT (xs.messages < MESSAGES_MOST && (!messages_stop || xs.messages < messages_stop))
#else
#define MESSAGES_LEFT (xs.messages < MESSAGES_MOST)
#endif

static int xenon_smc_receive_response(unsigned char *msg) {
    u8 answer[16];
    u32 code = 5;
    if (xs.sent && MESSAGES_LEFT) {
        xs.messages++;
        code = xo_smc_bridge(xs.query, answer);
    }
    xs.sent = 0;
    for (u32 i = 0; i < 16u; ++i) msg[i] = code ? 0u : answer[i];
    if (code) {
        xs.refused++;
        msg[0] = xs.query[0];
        msg[1] = 0xff;
    }
    return 0;
}

/* Never the flash. */
#define SFCX_PHISON 0xfc
static u32 sfcx_readreg(int reg) {
    (void)reg;
    xs.flash++;
    return 0;
}

static void xenon_config_init(void) {}
static int xenon_config_get_avregion(void) { return 4; }   /* AVREGION_PAL60: used only for an SD cable, refused. */
static unsigned int xenon_get_CPU_PVR(void) { return xs.pvr; }
/* ---- LAYER-END */

/* LIBXENON-BEGIN: generated by scripts/xenos_from_libxenon.py, never edit by hand. */
/* ---- libxenon drivers/xenos/xenos_videomodes.h */
#ifndef __xenos_videomodes_h
#define __xenos_videomodes_h

#define VIDEO_MODE_AUTO			 -1
#define VIDEO_MODE_PAL50         0
#define VIDEO_MODE_PAL60         1
#define VIDEO_MODE_NTSC          2
#define VIDEO_MODE_YUV_480P      3
#define VIDEO_MODE_YUV_720P      4
#define VIDEO_MODE_HDMI_720P     5
#define VIDEO_MODE_VGA_640x480   6
#define VIDEO_MODE_VGA_1024x768  7
#define VIDEO_MODE_VGA_1280x720  8
#define VIDEO_MODE_VGA_1280x768  9
#define VIDEO_MODE_VGA_1280x1024 10
#define VIDEO_MODE_VGA_1360x768  11
#define VIDEO_MODE_VGA_1440x900  12
#define VIDEO_MODE_COUNT		 13

#endif
/* ---- libxenon drivers/xenos/xenos.h */

#ifndef __xenos_xenos_h
#define __xenos_xenos_h


#ifdef __cplusplus
extern "C" {
#endif

#define D1CRTC_UPDATE_LOCK             0x60e8
#define DCP_LB_DATA_GAP_BETWEEN_CHUNK  0x6cbc
#define D1CRTC_DOUBLE_BUFFER_CONTROL   0x60ec
#define D1CRTC_V_TOTAL                 0x6020
#define D1CRTC_H_TOTAL                 0x6000
#define D1CRTC_H_SYNC_B                0x6010
#define D1CRTC_H_BLANK_START_END       0x6004
#define D1CRTC_H_SYNC_B_CNTL           0x6014
#define D1CRTC_H_SYNC_A                0x6008
#define D1CRTC_V_SYNC_B                0x6030
#define D1CRTC_H_SYNC_A_CNTL           0x600c
#define D1CRTC_MVP_INBAND_CNTL_CAP     0x604c
#define D1CRTC_MVP_INBAND_CNTL_INSERT  0x6050
#define D1CRTC_MVP_FIFO_STATUS         0x6044
#define D1CRTC_MVP_SLAVE_STATUS        0x6048
#define	D1GRPH_UPDATE                  0x6144
#define	D1GRPH_PITCH                   0x6120
#define	D1GRPH_CONTROL                 0x6104
#define	D1GRPH_LUT_SEL                 0x6108
#define	D1GRPH_SURFACE_OFFSET_X        0x6124
#define	D1GRPH_SURFACE_OFFSET_Y        0x6128
#define	D1GRPH_X_START                 0x612c
#define	D1GRPH_Y_START                 0x6130
#define	D1GRPH_X_END                   0x6134
#define	D1GRPH_Y_END                   0x6138
#define	D1GRPH_PRIMARY_SURFACE_ADDRESS 0x6110  
#define	D1GRPH_ENABLE                  0x6100
#define DC_LUT_PWL_DATA                0x6490
#define	AVIVO_D1SCL_UPDATE             0x65cc
#define	AVIVO_D1SCL_SCALER_ENABLE      0x6590
#define AVIVO_D1MODE_VIEWPORT_START    0x6580
#define AVIVO_D1MODE_VIEWPORT_SIZE     0x6584
#define AVIVO_D1MODE_DATA_FORMAT       0x6528
#define D1GRPH_FLIP_CONTROL            0x6148
#define AVIVO_D1SCL_SCALER_TAP_CONTROL 0x6594
#define DC_LUTA_CONTROL                0x64C0
#define DC_LUT_RW_INDEX	               0x6488
#define DC_LUT_RW_MODE                 0x6484
#define DC_LUT_WRITE_EN_MASK	       0x649C
#define DC_LUT_AUTOFILL      	       0x64a0
#define D1CRTC_MVP_CONTROL1		       0x6038
#define D1CRTC_MVP_CONTROL2		       0x603c
#define D1CRTC_MVP_FIFO_CONTROL        0x6040
#define AVIVO_D1CRTC_V_BLANK_START_END 0x6024
#define D1CRTC_MVP_INBAND_CNTL_INSERT_TIMER	 0x6054
#define D1CRTC_MVP_BLACK_KEYER	       0x6058
#define D1CRTC_TRIGA_CNTL	           0x6060
#define D1CRTC_TRIGA_MANUAL_TRIG	   0x6064
#define D1CRTC_TRIGB_CNTL	           0x6068
#define AVIVO_D1MODE_DESKTOP_HEIGHT    0x652c
#define	D1GRPH_COLOR_MATRIX_TRANSFORMATION_CNTL   0x6380
#define D1COLOR_MATRIX_COEF_1_1        0x6384
#define	D1COLOR_MATRIX_COEF_1_2        0x6388
#define	D1COLOR_MATRIX_COEF_1_3        0x638c
#define	D1COLOR_MATRIX_COEF_1_4        0x6390
#define	D1COLOR_MATRIX_COEF_2_1        0x6394
#define	D1COLOR_MATRIX_COEF_2_2        0x6398
#define	D1COLOR_MATRIX_COEF_2_3        0x639c
#define	D1COLOR_MATRIX_COEF_2_4        0x63a0
#define	D1COLOR_MATRIX_COEF_3_1        0x63a4
#define	D1COLOR_MATRIX_COEF_3_2        0x63a8
#define	D1COLOR_MATRIX_COEF_3_3        0x63ac
#define	D1COLOR_MATRIX_COEF_3_4        0x63b0

int xenos_is_initialized();
void xenos_init(int videoMode);
int xenos_is_overscan();

#ifdef __cplusplus
};
#endif

#endif      

/* ---- libxenon drivers/xenon_smc/xenon_smc.h */
enum avpack_types {
    AV_NONE = 0b111,
    AV_VGA = 0b110,
    AV_COMPOSITE = 0b101,
    AV_AUDIO_ONLY = 0b100,
    AV_COMPONENT_HD = 0b011,
    AV_SVIDEO = 0b010,
    AV_SCART_RGB = 0b001,
    AV_COMPONENT_TV = 0b000
};
#define xenon_avpack_type(pack) ((pack >> 2) & 7)

// do not use on Xenon/ANA (DVE version 0x01 / < 0x11)
#define xenon_avpack_is_hdmi(pack) (!((pack >> 6) & 1))

/* ---- libxenon drivers/xb360/xb360.h */
#define REV_XENON 0
#define REV_ZEPHYR 1
#define REV_FALCON 2
#define REV_JASPER 3
#define REV_TRINITY 4
#define REV_CORONA 5
#define REV_CORONA_PHISON 6
#define REV_WINCHESTER 7
#define REV_WINCHESTER_MMC 8
#define REV_UNKNOWN (-1)

/* ---- libxenon drivers/xenon_nand/xenon_config.h */
#define AVREGION_NTSCM   1
#define AVREGION_NTSCJ   2
#define AVREGION_PAL50   3
#define AVREGION_PAL60   4
#define AVREGION_INVALID 0

/* ---- libxenon drivers/xenos/xenos_edid.h */
/*
 * Copyright © 2007-2008 Intel Corporation
 *   Jesse Barnes <jesse.barnes@intel.com>
 *
 * Permission is hereby granted, free of charge, to any person obtaining a
 * copy of this software and associated documentation files (the "Software"),
 * to deal in the Software without restriction, including without limitation
 * the rights to use, copy, modify, merge, publish, distribute, sublicense,
 * and/or sell copies of the Software, and to permit persons to whom the
 * Software is furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT.  IN NO EVENT SHALL
 * THE COPYRIGHT HOLDER(S) OR AUTHOR(S) BE LIABLE FOR ANY CLAIM, DAMAGES OR
 * OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE,
 * ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR
 * OTHER DEALINGS IN THE SOFTWARE.
 */

/* edited to fit in libxenon */

#ifndef __DRM_EDID_H__
#define __DRM_EDID_H__


typedef unsigned short __le16;

#define EDID_LENGTH 128
#define DDC_ADDR 0x50

struct est_timings {
	u8 t1;
	u8 t2;
	u8 mfg_rsvd;
} __attribute__((packed));

/* 00=16:10, 01=4:3, 10=5:4, 11=16:9 */
#define EDID_TIMING_ASPECT_SHIFT 6
#define EDID_TIMING_ASPECT_MASK  (0x3 << EDID_TIMING_ASPECT_SHIFT)

/* need to add 60 */
#define EDID_TIMING_VFREQ_SHIFT  0
#define EDID_TIMING_VFREQ_MASK   (0x3f << EDID_TIMING_VFREQ_SHIFT)

struct std_timing {
	u8 hsize; /* need to multiply by 8 then add 248 */
	u8 vfreq_aspect;
} __attribute__((packed));

#define DRM_EDID_PT_HSYNC_POSITIVE (1 << 1)
#define DRM_EDID_PT_VSYNC_POSITIVE (1 << 2)
#define DRM_EDID_PT_SEPARATE_SYNC  (3 << 3)
#define DRM_EDID_PT_STEREO         (1 << 5)
#define DRM_EDID_PT_INTERLACED     (1 << 7)

/* If detailed data is pixel timing */
struct detailed_pixel_timing {
	u8 hactive_lo;
	u8 hblank_lo;
	u8 hactive_hblank_hi;
	u8 vactive_lo;
	u8 vblank_lo;
	u8 vactive_vblank_hi;
	u8 hsync_offset_lo;
	u8 hsync_pulse_width_lo;
	u8 vsync_offset_pulse_width_lo;
	u8 hsync_vsync_offset_pulse_width_hi;
	u8 width_mm_lo;
	u8 height_mm_lo;
	u8 width_height_mm_hi;
	u8 hborder;
	u8 vborder;
	u8 misc;
} __attribute__((packed));

/* If it's not pixel timing, it'll be one of the below */
struct detailed_data_string {
	u8 str[13];
} __attribute__((packed));

struct detailed_data_monitor_range {
	u8 min_vfreq;
	u8 max_vfreq;
	u8 min_hfreq_khz;
	u8 max_hfreq_khz;
	u8 pixel_clock_mhz; /* need to multiply by 10 */
	__le16 sec_gtf_toggle; /* A000=use above, 20=use below */
	u8 hfreq_start_khz; /* need to multiply by 2 */
	u8 c; /* need to divide by 2 */
	__le16 m;
	u8 k;
	u8 j; /* need to divide by 2 */
} __attribute__((packed));

struct detailed_data_wpindex {
	u8 white_yx_lo; /* Lower 2 bits each */
	u8 white_x_hi;
	u8 white_y_hi;
	u8 gamma; /* need to divide by 100 then add 1 */
} __attribute__((packed));

struct detailed_data_color_point {
	u8 windex1;
	u8 wpindex1[3];
	u8 windex2;
	u8 wpindex2[3];
} __attribute__((packed));

struct cvt_timing {
	u8 code[3];
} __attribute__((packed));

struct detailed_non_pixel {
	u8 pad1;
	u8 type; /* ff=serial, fe=string, fd=monitor range, fc=monitor name
		    fb=color point data, fa=standard timing data,
		    f9=undefined, f8=mfg. reserved */
	u8 pad2;
	union {
		struct detailed_data_string str;
		struct detailed_data_monitor_range range;
		struct detailed_data_wpindex color;
		struct std_timing timings[5];
		struct cvt_timing cvt[4];
	} data;
} __attribute__((packed));

#define EDID_DETAIL_EST_TIMINGS 0xf7
#define EDID_DETAIL_CVT_3BYTE 0xf8
#define EDID_DETAIL_COLOR_MGMT_DATA 0xf9
#define EDID_DETAIL_STD_MODES 0xfa
#define EDID_DETAIL_MONITOR_CPDATA 0xfb
#define EDID_DETAIL_MONITOR_NAME 0xfc
#define EDID_DETAIL_MONITOR_RANGE 0xfd
#define EDID_DETAIL_MONITOR_STRING 0xfe
#define EDID_DETAIL_MONITOR_SERIAL 0xff

struct detailed_timing {
	__le16 pixel_clock; /* need to multiply by 10 KHz */
	union {
		struct detailed_pixel_timing pixel_data;
		struct detailed_non_pixel other_data;
	} data;
} __attribute__((packed));

#define DRM_EDID_INPUT_SERRATION_VSYNC (1 << 0)
#define DRM_EDID_INPUT_SYNC_ON_GREEN   (1 << 1)
#define DRM_EDID_INPUT_COMPOSITE_SYNC  (1 << 2)
#define DRM_EDID_INPUT_SEPARATE_SYNCS  (1 << 3)
#define DRM_EDID_INPUT_BLANK_TO_BLACK  (1 << 4)
#define DRM_EDID_INPUT_VIDEO_LEVEL     (3 << 5)
#define DRM_EDID_INPUT_DIGITAL         (1 << 7) /* bits below must be zero if set */

#define DRM_EDID_FEATURE_DEFAULT_GTF      (1 << 0)
#define DRM_EDID_FEATURE_PREFERRED_TIMING (1 << 1)
#define DRM_EDID_FEATURE_STANDARD_COLOR   (1 << 2)
#define DRM_EDID_FEATURE_DISPLAY_TYPE     (3 << 3) /* 00=mono, 01=rgb, 10=non-rgb, 11=unknown */
#define DRM_EDID_FEATURE_PM_ACTIVE_OFF    (1 << 5)
#define DRM_EDID_FEATURE_PM_SUSPEND       (1 << 6)
#define DRM_EDID_FEATURE_PM_STANDBY       (1 << 7)

struct edid {
	u8 header[8];
	/* Vendor & product info */
	u8 mfg_id[2];
	u8 prod_code[2];
	u32 serial; /* FIXME: byte order */
	u8 mfg_week;
	u8 mfg_year;
	/* EDID version */
	u8 version;
	u8 revision;
	/* Display info: */
	u8 input;
	u8 width_cm;
	u8 height_cm;
	u8 gamma;
	u8 features;
	/* Color characteristics */
	u8 red_green_lo;
	u8 black_white_lo;
	u8 red_x;
	u8 red_y;
	u8 green_x;
	u8 green_y;
	u8 blue_x;
	u8 blue_y;
	u8 white_x;
	u8 white_y;
	/* Est. timings and mfg rsvd timings*/
	struct est_timings established_timings;
	/* Standard timings 1-8*/
	struct std_timing standard_timings[8];
	/* Detailing timings 1-4 */
	struct detailed_timing detailed_timings[4];
	/* Number of 128 byte ext. blocks */
	u8 extensions;
	/* Checksum */
	u8 checksum;
} __attribute__((packed));

#define EDID_PRODUCT_ID(e) ((e)->prod_code[0] | ((e)->prod_code[1] << 8))

struct edid *xenos_get_edid();
BOOL xenos_detect_hdmi_monitor(struct edid *edid);


#endif /* __DRM_EDID_H__ */

/* ---- libxenon drivers/xenos/xenos_videomodesdata.h */
#ifndef __xenos_videomodesdata_h
#define __xenos_videomodesdata_h


uint32_t ana_vga_640x480 [] = {
0x0000004f, 0x00000003, 0x00000000, 0x00000000, 0x00000000, 0xffffffff, 0x00000000, 0x00000000,  // 00
0x00060001, 0x00000000, 0x00000000, 0xffffffff, 0xac0000d0, 0x00000009, 0x1c0ffc00, 0x00000000,  // 08
0x24900000, 0x00087400, 0xf8461778, 0x48280320, 0x002c1061, 0x4601120d, 0x00000000, 0x02064f2e,  // 10
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 18
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0xc0000000, 0x00000000,  // 20
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000,  // 28
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x81612c88, 0x00000000, 0x10b3c8c3,  // 30
0x00000000, 0x00080c0b, 0x00000000, 0x07e7d5dc, 0x00000000, 0x07bfb3d4, 0x00000000, 0x0014180e,  // 38
0x00000000, 0x0000fe00, 0x0000fffd, 0xfd000000, 0x81612c88, 0x00000000, 0x10b3c8c3, 0x00000000,  // 40
0x00080c0b, 0x00000000, 0x07e7d5dc, 0x00000000, 0x07bfb3d4, 0x00000000, 0x0014180e, 0x00000000,  // 48
0x0000fe00, 0x0000fffd, 0xfd000000, 0x40000000, 0x00000000, 0x00000000, 0x00000000, 0x40000000,  // 50
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 58
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 60
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xdeadbeef, 0x00000000, 0x00000000,  // 68
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x0f897040, 0x00b85b53, 0xffffffff,  // 70
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 78
0xffffffff, 0xffffffff, 0x00000000, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 80
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 88
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 90
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 98
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // a0
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // a8
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // b0
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // b8
0xffffffff, 0xffffffff, 0x00000000, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // c0
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // c8
0x000562de, 0x001162de, 0x002cfe1f, 0x00205218, 0x00115a17, 0x00000060, 0x00000060, 0x00000000,  // d0
0x0000000f, 0x0001ee60, 0x00000002, 0x00000003, 0x000042aa, 0xffffffff, 0xffffffff, 0xffffffff,  // d8
0x000086d7, 0x00000000, 0x00000000, 0x8436f666, 0x0000001b, 0xffffffff, 0xffffffff, 0xffffffff,  // e0
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // e8
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // f0
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0x00000001, 0x00000000,  // f8
};

uint32_t ana_vga_1024x768 [] = {
0x0000004f, 0x00000003, 0x00000000, 0x00000000, 0x00000000, 0xffffffff, 0x00000000, 0x00000000,  // 00
0x00060001, 0x00000000, 0x00000000, 0xffffffff, 0x8c0000d0, 0x00000009, 0x1c0ffc00, 0x00000000,  // 08
0x24900000, 0x00087400, 0xf8c89778, 0x94400540, 0x004b9089, 0x46018326, 0x00000000, 0x020ffe5d,  // 10
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 18
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0xc0000000, 0x00000000,  // 20
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000,  // 28
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0xc9500000, 0x00000000, 0x1e300000,  // 30
0x00000000, 0x002c0000, 0x00000000, 0x07580000, 0x00000000, 0x06d00000, 0x00000000, 0x00580000,  // 38
0x00000000, 0x00000000, 0x0000fb00, 0x00000000, 0xc9500000, 0x00000000, 0x1e300000, 0x00000000,  // 40
0x002c0000, 0x00000000, 0x07580000, 0x00000000, 0x06d00000, 0x00000000, 0x00580000, 0x00000000,  // 48
0x00000000, 0x0000fb00, 0x00000000, 0x40000000, 0x00000000, 0x00000000, 0x00000000, 0x40000000,  // 50
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 58
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 60
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xdeadbeef, 0x00000000, 0x00000000,  // 68
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x1a9894ee, 0x001db0a9, 0xffffffff,  // 70
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 78
0xffffffff, 0xffffffff, 0x00000000, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 80
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 88
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 90
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 98
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // a0
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // a8
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // b0
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // b8
0xffffffff, 0xffffffff, 0x00000000, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // c0
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // c8
0x000551d4, 0x000551d4, 0x002cfe1f, 0x00205218, 0x00115a17, 0x00000060, 0x000000f0, 0x00000000,  // d0
0x00000007, 0x0001ee60, 0x00000002, 0x00000004, 0x000042aa, 0xffffffff, 0xffffffff, 0xffffffff,  // d8
0x00000000, 0x00000000, 0x00000000, 0x8436f666, 0x0000001b, 0xffffffff, 0xffffffff, 0xffffffff,  // e0
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // e8
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // f0
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0x00000001, 0x00000000,  // f8
};

uint32_t ana_pal60[] = {
0x0000005f, 0x00000003, 0x00000000, 0x00000007, 0x00000000, 0xffffffff, 0xe880a916, 0x07001482,  // 00
0x00060001, 0x00000029, 0x00000000, 0xffffffff, 0xd8000002, 0x00000001, 0x1c0ffc40, 0x06cf00d8,  // 08
0x24900000, 0x1789e000, 0x90674700, 0x74a8030c, 0x00299039, 0x2651b20d, 0x88773443, 0x0300ebff,  // 10
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 18
0x02540f38, 0x0e600002, 0x02540409, 0x00000002, 0x02540000, 0x03310002, 0x83713c67, 0x081268b2,  // 20
0x106408f9, 0x0ed370c8, 0x00381c0e, 0x00341809, 0x0783b7d7, 0x0753a9d6, 0x00841dfd, 0x07bfc7db,  // 28
0x079fdbf4, 0x07e80005, 0xfdfdfdfe, 0xff010c0a, 0x09060402, 0x80c09c47, 0x069234b1, 0x13b4d123,  // 30
0x1103ccd3, 0x00040606, 0x0024180e, 0x07f3e9eb, 0x078bb3d2, 0x07d7c7d7, 0x073f9bce, 0x000c120d,  // 38
0x003c2010, 0x000000fe, 0xfefd00fe, 0xfdfcfcfd, 0x80c09c45, 0x067228ad, 0x1344b11d, 0x1083b4cf,  // 40
0x00040606, 0x0024180e, 0x07f3e9eb, 0x078bb5d3, 0x07d7c9d8, 0x07479dcf, 0x000c120d, 0x003c200f,  // 48
0x000000ff, 0xfefd00fe, 0xfdfcfcfd, 0x40001f18, 0x0e030d0c, 0x79566e05, 0x56793e3e, 0x4000056e,  // 50
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 58
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 60
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xdeadbeef, 0x00000000, 0x00000000,  // 68
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x78870305, 0x00314733, 0xffffffff,  // 70
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 78
0xffffffff, 0xffffffff, 0x00000000, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 80
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 88
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 90
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 98
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // a0
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // a8
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // b0
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // b8
0xffffffff, 0xffffffff, 0x00000000, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // c0
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // c8
0x00055a9d, 0x001f4a9f, 0x002cfe1f, 0x00205218, 0x00115a17, 0x00000000, 0x00000060, 0x00000000,  // d0
0x0000000f, 0x0001ee60, 0x00000002, 0x00000004, 0x000042aa, 0xffffffff, 0xffffffff, 0xffffffff,  // d8
0x00000000, 0x00000000, 0x00000000, 0x8436f666, 0x0000001b, 0xffffffff, 0xffffffff, 0xffffffff,  // e0
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // e8
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // f0
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0x00000001, 0x00000000,  // f8
};

uint32_t ana_yuv_480p[] = {
0x0000005f, 0x00000003, 0x00000000, 0x00000007, 0x00000000, 0xffffffff, 0xe880a916, 0x07001482,  // 00
0x00060001, 0x00000029, 0x00000000, 0xffffffff, 0xd8000002, 0x00000001, 0x1c0ffc40, 0x06cf00d8,  // 08
0x24900000, 0x1789e000, 0x90674700, 0x74a8030c, 0x00299039, 0x2651b20d, 0x88773443, 0x0300ebff,  // 10
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 18
0x02540f38, 0x0e600002, 0x02540409, 0x00000002, 0x02540000, 0x03310002, 0x83713c67, 0x081268b2,  // 20
0x106408f9, 0x0ed370c8, 0x00381c0e, 0x00341809, 0x0783b7d7, 0x0753a9d6, 0x00841dfd, 0x07bfc7db,  // 28
0x079fdbf4, 0x07e80005, 0xfdfdfdfe, 0xff010c0a, 0x09060402, 0x80c09c47, 0x069234b1, 0x13b4d123,  // 30
0x1103ccd3, 0x00040606, 0x0024180e, 0x07f3e9eb, 0x078bb3d2, 0x07d7c7d7, 0x073f9bce, 0x000c120d,  // 38
0x003c2010, 0x000000fe, 0xfefd00fe, 0xfdfcfcfd, 0x80c09c45, 0x067228ad, 0x1344b11d, 0x1083b4cf,  // 40
0x00040606, 0x0024180e, 0x07f3e9eb, 0x078bb5d3, 0x07d7c9d8, 0x07479dcf, 0x000c120d, 0x003c200f,  // 48
0x000000ff, 0xfefd00fe, 0xfdfcfcfd, 0x40001f18, 0x0e030d0c, 0x79566e05, 0x56793e3e, 0x4000056e,  // 50
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 58
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 60
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xdeadbeef, 0x00000000, 0x00000000,  // 68
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x78870305, 0x00314733, 0xffffffff,  // 70
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 78
0xffffffff, 0xffffffff, 0x00000000, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 80
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 88
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 90
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 98
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // a0
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // a8
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // b0
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // b8
0xffffffff, 0xffffffff, 0x00000000, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // c0
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // c8
0x00055a9d, 0x001f4a9f, 0x002cfe1f, 0x00205218, 0x00115a17, 0x00000060, 0x00000060, 0x00000000,  // d0
0x0000000f, 0x0001ee60, 0x00000002, 0x00000004, 0x000042aa, 0xffffffff, 0xffffffff, 0xffffffff,  // d8
0x00000000, 0x00000000, 0x00000000, 0x8436f666, 0x0000001b, 0xffffffff, 0xffffffff, 0xffffffff,  // e0
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // e8
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // f0
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0x00000001, 0x00000000,  // f8
};


uint32_t ana_pal50[] = {
0x0000005f, 0x00000003, 0x00000000, 0x00000007, 0x00000000, 0xffffffff, 0x4bc44112, 0x08c001c6,  // 00
0x00000008, 0x00000029, 0x00000000, 0xffffffff, 0xd800002a, 0x00000001, 0x1c0ffc40, 0x06cf00d8,  // 08
0x24900000, 0x1539e000, 0x90574700, 0x7f280310, 0x0029e03a, 0x2c5d2271, 0x66573423, 0x050093d4,  // 10
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 18
0x02540f38, 0x0e600002, 0x02540409, 0x00000002, 0x02540000, 0x03310002, 0x8281085e, 0x07b264b5,  // 20
0x11a4550b, 0x0fb39cd0, 0x00301c10, 0x00442410, 0x07a3c1d9, 0x0753a1cf, 0x0047fbec, 0x0783add1,  // 28
0x07c3f1ff, 0x0014140e, 0xfcfcfbfb, 0xfbfc0906, 0x0401fffd, 0x80c09c47, 0x069234b1, 0x13b4d123,  // 30
0x1103ccd3, 0x00040606, 0x0024180e, 0x07f3e9eb, 0x078bb3d2, 0x07d7c7d7, 0x073f9bce, 0x000c120d,  // 38
0x003c2010, 0x000000fe, 0xfefd00fe, 0xfdfcfcfd, 0x80c09c45, 0x067228ad, 0x1344b11d, 0x1083b4cf,  // 40
0x00040606, 0x0024180e, 0x07f3e9eb, 0x078bb5d3, 0x07d7c9d8, 0x07479dcf, 0x000c120d, 0x003c200f,  // 48
0x000000ff, 0xfefd00fe, 0xfdfcfcfd, 0x40001f18, 0x0e030d0c, 0x79566e05, 0x56793e3e, 0x4000056e,  // 50
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 58
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 60
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xdeadbeef, 0x00000000, 0x00000000,  // 68
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x711bb61b, 0x00ecd9c7, 0xffffffff,  // 70
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 78
0xffffffff, 0xffffffff, 0x00000000, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 80
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 88
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 90
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 98
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // a0
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // a8
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // b0
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // b8
0xffffffff, 0xffffffff, 0x00000000, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // c0
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // c8
0x00056a14, 0x001a3154, 0x002cfe1f, 0x00205218, 0x00115a17, 0x00000060, 0x00000060, 0x00000000,  // d0
0x0000000f, 0x0001ee60, 0x00000002, 0x00000004, 0x000042aa, 0xffffffff, 0xffffffff, 0xffffffff,  // d8
0x946b0000, 0x00000000, 0x00000000, 0x8436f666, 0x0000001b, 0xffffffff, 0xffffffff, 0xffffffff,  // e0
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // e8
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // f0
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0x00000001, 0x00000000,  // f8
};

uint32_t ana_vga_1280x768[] = {
0x0000004f, 0x00000003, 0x00000000, 0x00000000, 0x00000000, 0xffffffff, 0x00000000, 0x00000000,  // 00
0x00180005, 0x00000000, 0x00000000, 0xffffffff, 0x8c0000d0, 0x00000009, 0x1c0ffc00, 0x00000000,  // 08
0x24900000, 0x00087400, 0xf8e81770, 0xa0500680, 0x00601081, 0x3601831e, 0x00000000, 0x020ffe5d,  // 10
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 18
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0xc0000000, 0x00000000,  // 20
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000,  // 28
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0xc9500000, 0x00000000, 0x1e300000,  // 30
0x00000000, 0x002c0000, 0x00000000, 0x07580000, 0x00000000, 0x06d00000, 0x00000000, 0x00580000,  // 38
0x00000000, 0x00000000, 0x0000fb00, 0x00000000, 0xc9500000, 0x00000000, 0x1e300000, 0x00000000,  // 40
0x002c0000, 0x00000000, 0x07580000, 0x00000000, 0x06d00000, 0x00000000, 0x00580000, 0x00000000,  // 48
0x00000000, 0x0000fb00, 0x00000000, 0x40000000, 0x00000000, 0x00000000, 0x00000000, 0x40000000,  // 50
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 58
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 60
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xdeadbeef, 0x00000000, 0x00000000,  // 68
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x5594e543, 0x00ddb0a9, 0xffffffff,  // 70
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 78
0xffffffff, 0xffffffff, 0x00000000, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 80
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 88
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 90
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 98
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // a0
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // a8
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // b0
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // b8
0xffffffff, 0xffffffff, 0x00000000, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // c0
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // c8
0x000582d8, 0x000582d8, 0x002cfe1f, 0x00205218, 0x00115a17, 0x00000060, 0x00000060, 0x00000000,  // d0
0x0000000f, 0x0001ee60, 0x00000002, 0x00000004, 0x000042aa, 0xffffffff, 0xffffffff, 0xffffffff,  // d8
0x00000000, 0x00000000, 0x00000000, 0x8436f666, 0x0000001b, 0xffffffff, 0xffffffff, 0xffffffff,  // e0
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // e8
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // f0
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0x00000001, 0x00000000,  // f8
};

uint32_t ana_vga_1360x768[] = {
0x0000004f, 0x00000003, 0x00000000, 0x00000000, 0x00000000, 0xffffffff, 0x00000000, 0x00000000,  // 00
0x00180005, 0x00000000, 0x00000000, 0xffffffff, 0x840000d0, 0x00000009, 0x1c0ffc00, 0x00000000,  // 08
0x00000000, 0x00087400, 0xf8c71750, 0xb8550700, 0x00691071, 0x3001831b, 0x00000000, 0x010fff26,  // 10
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 18
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0xc0000000, 0x00000000,  // 20
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000,  // 28
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x90f00000, 0x00000000, 0x00000000,  // 30
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000,  // 38
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x90f00000, 0x00000000, 0x00000000, 0x00000000,  // 40
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000,  // 48
0x00000000, 0x00000000, 0x00000000, 0x40000000, 0x00000000, 0x00000000, 0x00000000, 0x40000000,  // 50
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 58
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 60
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xdeadbeef, 0x00000000, 0x00000000,  // 68
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x519d02fb, 0x00885b53, 0xffffffff,  // 70
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 78
0xffffffff, 0xffffffff, 0x00000000, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 80
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 88
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 90
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 98
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // a0
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // a8
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // b0
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // b8
0xffffffff, 0xffffffff, 0x00000000, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // c0
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // c8
0x00095a9c, 0x00045a9c, 0x002cfe1f, 0x00205218, 0x00115a17, 0x00000060, 0x00000060, 0x00000000,  // d0
0x0000000f, 0x0001ee60, 0x00000002, 0x00000004, 0x000042aa, 0xffffffff, 0xffffffff, 0xffffffff,  // d8
0x00000000, 0x00000000, 0x00000000, 0x8436f666, 0x0000001b, 0xffffffff, 0xffffffff, 0xffffffff,  // e0
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // e8
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // f0
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0x00000001, 0x00000000,  // f8
};

uint32_t ana_vga_1280x720[] = {
0x0000004f, 0x00000003, 0x00000000, 0x00000000, 0x00000000, 0xffffffff, 0x00000000, 0x00000000,  // 00
0x00180005, 0x00000000, 0x00000000, 0xffffffff, 0x8e0000d0, 0x00000009, 0x1ffffc00, 0x066c0000,  // 08
0x24900000, 0x0009d800, 0xf8a29750, 0x82500672, 0x0064b029, 0x320282ee, 0x00000000, 0x020ffe5d,  // 10
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 18
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0xc0000000, 0x00000000,  // 20
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000,  // 28
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x85700000, 0x00000000, 0x11a00000,  // 30
0x00000000, 0x00180000, 0x00000000, 0x079c0000, 0x00000000, 0x07500000, 0x00000000, 0x00340000,  // 38
0x00000000, 0x00000000, 0x0000fd00, 0x00000000, 0x85700000, 0x00000000, 0x11a00000, 0x00000000,  // 40
0x00180000, 0x00000000, 0x079c0000, 0x00000000, 0x07500000, 0x00000000, 0x00340000, 0x00000000,  // 48
0x00000000, 0x0000fd00, 0x00000000, 0x40000000, 0x00000000, 0x00000000, 0x00000000, 0x40000000,  // 50
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 58
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 60
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xdeadbeef, 0x00000000, 0x00000000,  // 68
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x6485e4e9, 0x00adb0a9, 0x00000001,  // 70
0x351f2e53, 0x4400f126, 0xdeadbeef, 0x00000000, 0x00000000, 0xffffffff, 0xffffffff, 0x4455002a,  // 78
0xffffffff, 0xffffffff, 0x00000000, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 80
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 88
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 90
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 98
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // a0
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // a8
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // b0
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // b8
0xffffffff, 0xffffffff, 0x00000000, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // c0
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0x020c804e, 0x08e84014, 0x00000014,  // c8
0x00069b18, 0x00069b18, 0x002cfe1f, 0x09832017, 0x0990e00e, 0x00000060, 0x00000060, 0x00000008,  // d0
0x00000007, 0x00000020, 0x00000002, 0x00000002, 0x000042aa, 0xffffffff, 0xffffffff, 0x00000001,  // d8
0x00000000, 0x00000000, 0x00000000, 0x8436f666, 0x0000001b, 0xffffffff, 0xffffffff, 0xffffffff,  // e0
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // e8
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // f0
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0x00000000, 0x00000000, 0x00010001, 0x00000000,  // f8
};

uint32_t ana_vga_1440x900[] = {
0x0000004f, 0x00000003, 0x00000000, 0x00000000, 0x00000000, 0xffffffff, 0x00000000, 0x00000000,  // 00
0x00180005, 0x00000000, 0x00000000, 0xffffffff, 0x860000d0, 0x00000009, 0x1ffffc00, 0x066c0000,  // 08
0x00000000, 0x0009d800, 0xf8c99770, 0xc05a0770, 0x006d9099, 0x3e0183a6, 0x00000000, 0x010fff26,  // 10
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 18
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0xc0000000, 0x00000000,  // 20
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000,  // 28
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x93c00000, 0x00000000, 0x00000000,  // 30
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000,  // 38
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x93c00000, 0x00000000, 0x00000000, 0x00000000,  // 40
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000,  // 48
0x00000000, 0x00000000, 0x00000000, 0x40000000, 0x00000000, 0x00000000, 0x00000000, 0x40000000,  // 50
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 58
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 60
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xdeadbeef, 0x00000000, 0x00000000,  // 68
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x37b632da, 0x007305fe, 0x00000001,  // 70
0x351f2e53, 0x4400f126, 0xdeadbeef, 0x00000000, 0x00000000, 0xffffffff, 0xffffffff, 0xa44100cd,  // 78
0xffffffff, 0xffffffff, 0x00000000, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 80
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 88
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 90
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 98
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // a0
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // a8
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // b0
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // b8
0xffffffff, 0xffffffff, 0x00000000, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // c0
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0x020c804e, 0x08e84014, 0x00000014,  // c8
0x0005531b, 0x0002531b, 0x002cfe1f, 0x09832017, 0x0990e00e, 0x00000060, 0x00000060, 0x00000008,  // d0
0x00000007, 0x00000020, 0x00000002, 0x00000005, 0x000042aa, 0xffffffff, 0xffffffff, 0x00000001,  // d8
0x00000000, 0x0000a987, 0x00000000, 0x8436f666, 0x0000001b, 0xffffffff, 0xffffffff, 0xffffffff,  // e0
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // e8
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // f0
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0x00000000, 0x00000000, 0x00010001, 0x00000000,  // f8
};

uint32_t ana_vga_1280x1024[] = {
0x0000004f, 0x00000003, 0x00000000, 0x00000000, 0x00000000, 0xffffffff, 0x00000000, 0x00000000,  // 00
0x00060001, 0x00000000, 0x00000000, 0xffffffff, 0x860000d0, 0x00000009, 0x1ffffc00, 0x066c0000,  // 08
0x00000000, 0x0009d800, 0xf8671750, 0xb4500698, 0x00629071, 0x5200842a, 0x00000000, 0x010fff26,  // 10
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 18
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0xc0000000, 0x00000000,  // 20
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000,  // 28
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x93c00000, 0x00000000, 0x00000000,  // 30
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000,  // 38
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x93c00000, 0x00000000, 0x00000000, 0x00000000,  // 40
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000,  // 48
0x00000000, 0x00000000, 0x00000000, 0x40000000, 0x00000000, 0x00000000, 0x00000000, 0x40000000,  // 50
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 58
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 60
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xdeadbeef, 0x00000000, 0x00000000,  // 68
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x38a911a2, 0x00f305fe, 0x00000001,  // 70
0x351f2e53, 0x4400f126, 0xdeadbeef, 0x00000000, 0x00000000, 0xffffffff, 0xffffffff, 0xf1d30073,  // 78
0xffffffff, 0xffffffff, 0x00000000, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 80
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 88
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 90
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 98
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // a0
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // a8
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // b0
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // b8
0xffffffff, 0xffffffff, 0x00000000, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // c0
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0x020c804e, 0x08e84014, 0x00000014,  // c8
0x00075a17, 0x00035a17, 0x002cfe1f, 0x09832017, 0x0990e00e, 0x00000060, 0x00000060, 0x00000008,  // d0
0x00000007, 0x00000020, 0x00000002, 0x00000002, 0x000042aa, 0xffffffff, 0xffffffff, 0x00000001,  // d8
0x00000000, 0x00000000, 0x00000000, 0x8436f666, 0x0000001b, 0xffffffff, 0xffffffff, 0xffffffff,  // e0
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // e8
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // f0
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0x00000000, 0x00000000, 0x00010001, 0x00000000,  // f8
};

uint32_t ana_hdmi_720p[] = {
0x000000c1, 0x0000000b, 0x00000000, 0x00000000, 0x00000000, 0xffffffff, 0x00000000, 0x00000000,  // 00
0x00000000, 0x00000000, 0x00000000, 0xffffffff, 0x860000d0, 0x00000009, 0x1ffffc00, 0x066c0000,  // 08
0x00000000, 0x00087400, 0xf8529700, 0x82500672, 0x0064b029, 0x320282ee, 0x00000000, 0x00000000,  // 10
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 18
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000,  // 20
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000,  // 28
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000,  // 30
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000,  // 38
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000,  // 40
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000,  // 48
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000,  // 50
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 58
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 60
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xdeadbeef, 0x00000000, 0x00000000,  // 68
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00001001, 0x00011a78, 0x00000001,  // 70
0x351f2e53, 0x4400f126, 0xdeadbeef, 0x00000000, 0x00000000, 0xffffffff, 0xffffffff, 0x906600de,  // 78
0xffffffff, 0xffffffff, 0x00000000, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 80
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 88
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 90
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 98
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // a0
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // a8
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // b0
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // b8
0xffffffff, 0xffffffff, 0x00000000, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // c0
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0x020c804e, 0x08e84014, 0x00000014,  // c8
0x000d9b18, 0x00069b18, 0x002cfe1f, 0x09832017, 0x0990e00e, 0x00000000, 0x00000000, 0x0000000f,  // d0
0x0000000f, 0x00000020, 0x00000002, 0x00000005, 0x000042aa, 0xffffffff, 0xffffffff, 0x00000000,  // d8
0x00000000, 0x00000000, 0x00000000, 0x8436f666, 0x0000001b, 0xffffffff, 0xffffffff, 0xffffffff,  // e0
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // e8
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // f0
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0x00000000, 0x00000000, 0x00010001, 0x00000000,  // f8
};

uint32_t ana_yuv_720p[] = {
0x0000004f, 0x00000003, 0x00000000, 0x00000000, 0x00000000, 0xffffffff, 0x4c00a915, 0x22800730,  // 00
0x0024000d, 0x00000029, 0x00000000, 0xffffffff, 0x88000090, 0x00000001, 0x3c0ffc40, 0x00000000,  // 08
0x24900000, 0xd789e029, 0x90a2a728, 0x96500672, 0x0012d62d, 0x320282ee, 0x00a00000, 0x030273fe,  // 10
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 18
0x02540f38, 0x0e600002, 0x02540409, 0x00000002, 0x02540000, 0x03310002, 0xc0000000, 0x00000000,  // 20
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000,  // 28
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x85700000, 0x00000000, 0x11900000,  // 30
0x00000000, 0x00180000, 0x00000000, 0x07a00000, 0x00000000, 0x07500000, 0x00000000, 0x00340000,  // 38
0x00000000, 0x00000000, 0x0000fd00, 0x00000000, 0x85500000, 0x00000000, 0x11300000, 0x00000000,  // 40
0x00180000, 0x00000000, 0x07a00000, 0x00000000, 0x07540000, 0x00000000, 0x00340000, 0x00000000,  // 48
0x00000000, 0x0000fd00, 0x00000000, 0x40000000, 0x00000000, 0x00000000, 0x00000000, 0x40000000,  // 50
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 58
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 60
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xdeadbeef, 0x00000000, 0x00000000,  // 68
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x70ad61bd, 0x003db0a9, 0x00000000,  // 70
0x00000000, 0x00000000, 0xdeadbeef, 0x00000000, 0x00000000, 0xffffffff, 0xffffffff, 0x00000036,  // 78
0xffffffff, 0xffffffff, 0x00000000, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 80
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 88
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 90
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 98
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // a0
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // a8
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // b0
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // b8
0xffffffff, 0xffffffff, 0x00000000, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // c0
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0x020c804e, 0x08e84014, 0x00000014,  // c8
0x00069b18, 0x00069b18, 0x002cfe1f, 0x09832017, 0x0990e00e, 0x00000060, 0x00000060, 0x00000008,  // d0
0x00000007, 0x00000020, 0x00000002, 0x00000001, 0x000042aa, 0xffffffff, 0xffffffff, 0x00000001,  // d8
0x00000000, 0x00000000, 0x00008301, 0x8436f666, 0x0000001b, 0xffffffff, 0xffffffff, 0xffffffff,  // e0
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // e8
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // f0
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0x00000000, 0x00000000, 0x00010001, 0x00000000,  // f8
};

uint32_t ana_ntsc[] = {
0x00000051, 0x00000003, 0x00000000, 0x00000007, 0x00000000, 0xffffffff, 0xe880a916, 0x07001482,  // 00
0x00180005, 0x00000029, 0x00000000, 0xffffffff, 0xd8000000, 0x00000001, 0x3c0ffc40, 0x064b0000,  // 08
0x24900300, 0x9789e029, 0x00674700, 0x74a8030c, 0x00299039, 0x2651b20d, 0x67672323, 0x0300ebff,  // 10
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 18
0x02540f38, 0x0e600002, 0x02540409, 0x00000002, 0x02540000, 0x03310002, 0xc68250c3, 0x0f348d50,  // 20
0x1f07a1d7, 0x1bf6817a, 0x0068361b, 0x00642c10, 0x071375b2, 0x06bb5bb2, 0x00f835fa, 0x077f95bb,  // 28
0x0743b9e9, 0x07d7fe09, 0xfafafbfc, 0xfe011714, 0x100c0804, 0xc0000000, 0x00000000, 0x00000000,  // 30
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000,  // 38
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0xc0000000, 0x00000000, 0x00000000, 0x00000000,  // 40
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000,  // 48
0x00000000, 0x00000000, 0x00000000, 0x40001e18, 0x0e030e0c, 0x09636439, 0x63093737, 0x40003964,  // 50
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 58
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 60
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xdeadbeef, 0x00000000, 0x00000000,  // 68
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x638fe262, 0x00385b53, 0x00000000,  // 70
0x00000000, 0x00000000, 0xdeadbeef, 0x00000000, 0x00000000, 0xffffffff, 0xffffffff, 0x00000034,  // 78
0xffffffff, 0xffffffff, 0x00000000, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 80
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 88
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 90
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 98
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // a0
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // a8
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // b0
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // b8
0xffffffff, 0xffffffff, 0x00000000, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // c0
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0x020c804e, 0x08e84014, 0x00000014,  // c8
0x00055a9d, 0x001f4a9f, 0x002cfe1f, 0x09832017, 0x0990e00e, 0x00000060, 0x00000060, 0x00000004,  // d0
0x0000000f, 0x00000020, 0x00000002, 0x00000004, 0x000042aa, 0xffffffff, 0xffffffff, 0x00000000,  // d8
0x89250000, 0x00000000, 0x00000000, 0x8436f666, 0x0000001b, 0xffffffff, 0xffffffff, 0xffffffff,  // e0
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // e8
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // f0
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0x00000000, 0x00000000, 0x00010001, 0x00000000,  // f8
};

uint32_t ana_vga_640x480_corona[] = { //Corona dump
0x0000004f, 0x00000003, 0x00000000, 0x00000000, 0x00000000, 0xffffffff, 0x00000000, 0x00000000,  // 00
0x00060001, 0x00000000, 0x00000000, 0xffffffff, 0xae0000d0, 0x00000009, 0x1ffffc00, 0x066c0000,  // 08
0x24900000, 0x00087400, 0xf8461778, 0x48280320, 0x002c1061, 0x4601120d, 0x00000000, 0x02064f2e,  // 10
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0xffffffff,  // 18
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0xc0000000, 0x00000000,  // 20
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000,  // 28
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x81612c88, 0x00000000, 0x10b3c8c3,  // 30
0x00000000, 0x00080c0b, 0x00000000, 0x07e7d5dc, 0x00000000, 0x07bfb3d4, 0x00000000, 0x0014180e,  // 38
0x00000000, 0x0000fe00, 0x0000fffd, 0xfd000000, 0x81612c88, 0x00000000, 0x10b3c8c3, 0x00000000,  // 40
0x00080c0b, 0x00000000, 0x07e7d5dc, 0x00000000, 0x07bfb3d4, 0x00000000, 0x0014180e, 0x00000000,  // 48
0x0000fe00, 0x0000fffd, 0xfd000000, 0x40000000, 0x00000000, 0x00000000, 0x00000000, 0x40000000,  // 50
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 58
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 60
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xdeadbeef, 0x00000000, 0x00000000,  // 68
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x4287126e, 0x00e85b53, 0x00000001,  // 70
0x351f2e53, 0x4400f126, 0xdeadbeef, 0x00000000, 0x00000000, 0xffffffff, 0xffffffff, 0x35a400e8,  // 78
0xffffffff, 0xffffffff, 0x00000000, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 80
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 88
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 90
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 98
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // a0
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // a8
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // b0
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // b8
0xffffffff, 0xffffffff, 0x00000000, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // c0
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0x0000b332, 0x1c7890e7, 0x0054acc0,  // c8
0x44904830, 0x008f0510, 0x02d90e38, 0x1b02659d, 0x00000000, 0x00000000, 0x00000000, 0x00000000,  // d0
0x00000000, 0x00000000, 0x00000002, 0x01f001f0, 0x000001f0, 0x00ffafff, 0x00001000, 0x00000001,  // d8
0x04040808, 0x00000000, 0x00000000, 0x80217005, 0x00000000, 0x02000063, 0x02000063, 0x02000063,  // e0
0x00000000, 0x00000000, 0x00000000, 0x041b0404, 0x00000410, 0x000003e2, 0x02000063, 0x0000019a,  // e8
0x0291028e, 0x028e0285, 0x00000000, 0x00000000, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // f0
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0x00000000, 0x00000000, 0x00020003, 0x00000000,  // f8
};

uint32_t ana_vga_1024x768_corona[] = { // Corona dump
0x0000004f, 0x00000003, 0x00000000, 0x00000000, 0x00000000, 0xffffffff, 0x00000000, 0x00000000,  // 00
0x00060001, 0x00000000, 0x00000000, 0xffffffff, 0x8e0000d0, 0x00000009, 0x1ffffc00, 0x066c0000,  // 08
0x24900000, 0x00087400, 0xf8c89778, 0x94400540, 0x004b9089, 0x46018326, 0x00000000, 0x020ffe5d,  // 10
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0xffffffff,  // 18
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0xc0000000, 0x00000000,  // 20
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000,  // 28
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0xc9500000, 0x00000000, 0x1e300000,  // 30
0x00000000, 0x002c0000, 0x00000000, 0x07580000, 0x00000000, 0x06d00000, 0x00000000, 0x00580000,  // 38
0x00000000, 0x00000000, 0x0000fb00, 0x00000000, 0xc9500000, 0x00000000, 0x1e300000, 0x00000000,  // 40
0x002c0000, 0x00000000, 0x07580000, 0x00000000, 0x06d00000, 0x00000000, 0x00580000, 0x00000000,  // 48
0x00000000, 0x0000fb00, 0x00000000, 0x40000000, 0x00000000, 0x00000000, 0x00000000, 0x40000000,  // 50
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 58
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 60
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xdeadbeef, 0x00000000, 0x00000000,  // 68
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x30ab8399, 0x00e305fe, 0x00000001,  // 70
0x351f2e53, 0x4400f126, 0xdeadbeef, 0x00000000, 0x00000000, 0xffffffff, 0xffffffff, 0x0af90042,  // 78
0xffffffff, 0xffffffff, 0x00000000, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 80
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 88
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 90
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 98
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // a0
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // a8
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // b0
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // b8
0xffffffff, 0xffffffff, 0x00000000, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // c0
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0x00015332, 0x1c7890e7, 0x0054acc0,  // c8
0x44d02852, 0x009201da, 0x02d9822d, 0x1b02659d, 0x00000000, 0x00000000, 0x00000000, 0x00000000,  // d0
0x00000000, 0x00000000, 0x00000002, 0x01f001f0, 0x000001f0, 0x00ffafff, 0x00001000, 0x00000001,  // d8
0x00000000, 0x00000000, 0x00000000, 0x80217005, 0x00000000, 0x02000063, 0x02000063, 0x02000063,  // e0
0x00000000, 0x03ef07df, 0x00000000, 0x04320419, 0x00000425, 0x000003f0, 0x02000063, 0x0000019a,  // e8
0x0291028e, 0x028e0285, 0x00000000, 0x00000000, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // f0
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0x00000000, 0x00000000, 0x00020003, 0x00000000,  // f8
};

uint32_t ana_vga_1280x720_corona[] = { // Corona dump
0x0000004f, 0x00000003, 0x00000000, 0x00000000, 0x00000000, 0xffffffff, 0x00000000, 0x00000000,  // 00
0x00180005, 0x00000000, 0x00000000, 0xffffffff, 0x8e0000d0, 0x00000009, 0x1ffffc00, 0x066c0000,  // 08
0x24900000, 0x00087400, 0xf8a29750, 0x82500672, 0x0064b029, 0x320282ee, 0x00000000, 0x020ffe5d,  // 10
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0xffffffff,  // 18
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0xc0000000, 0x00000000,  // 20
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000,  // 28
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0xc9500000, 0x00000000, 0x1e300000,  // 30
0x00000000, 0x002c0000, 0x00000000, 0x07580000, 0x00000000, 0x06d00000, 0x00000000, 0x00580000,  // 38
0x00000000, 0x00000000, 0x0000fb00, 0x00000000, 0xc9500000, 0x00000000, 0x1e300000, 0x00000000,  // 40
0x002c0000, 0x00000000, 0x07580000, 0x00000000, 0x06d00000, 0x00000000, 0x00580000, 0x00000000,  // 48
0x00000000, 0x0000fb00, 0x00000000, 0x40000000, 0x00000000, 0x00000000, 0x00000000, 0x40000000,  // 50
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 58
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 60
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xdeadbeef, 0x00000000, 0x00000000,  // 68
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x3ea5c51d, 0x00ddb0a9, 0x00000001,  // 70
0x351f2e53, 0x4400f126, 0xdeadbeef, 0x00000000, 0x00000000, 0xffffffff, 0xffffffff, 0xc31e00b2,  // 78
0xffffffff, 0xffffffff, 0x00000000, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 80
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 88
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 90
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 98
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // a0
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // a8
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // b0
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // b8
0xffffffff, 0xffffffff, 0x00000000, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // c0
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0x0000d332, 0x1c7890e7, 0x0054acc0,  // c8
0x44bc2040, 0x00b60870, 0x02d91462, 0x1b02659d, 0x00000000, 0x00000000, 0x00000000, 0x00000000,  // d0
0x00000000, 0x00000000, 0x00000002, 0x01f001f0, 0x000001f0, 0x00ffafff, 0x00001000, 0x00000001,  // d8
0x00000000, 0x043c0878, 0x042f085e, 0x80217005, 0x00000000, 0x02000063, 0x02000063, 0x02000063,  // e0
0x00000000, 0x00000000, 0x00000000, 0x043c0422, 0x0000042f, 0x000003f6, 0x02000063, 0x0000019a,  // e8
0x0291028e, 0x028e0285, 0x00000000, 0x00000000, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // f0
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0x00000000, 0x00000000, 0x00020003, 0x00000000,  // f8
};

uint32_t ana_vga_1280x768_corona[] = { // Corona dump
0x0000004f, 0x00000003, 0x00000000, 0x00000000, 0x00000000, 0xffffffff, 0x00000000, 0x00000000,  // 00
0x00180005, 0x00000000, 0x00000000, 0xffffffff, 0x8e0000d0, 0x00000009, 0x1ffffc00, 0x066c0000,  // 08
0x24900000, 0x00087400, 0xf8e81770, 0xa0500680, 0x00601081, 0x3601831e, 0x00000000, 0x020ffe5d,  // 10
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0xffffffff,  // 18
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0xc0000000, 0x00000000,  // 20
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000,  // 28
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0xc9500000, 0x00000000, 0x1e300000,  // 30
0x00000000, 0x002c0000, 0x00000000, 0x07580000, 0x00000000, 0x06d00000, 0x00000000, 0x00580000,  // 38
0x00000000, 0x00000000, 0x0000fb00, 0x00000000, 0xc9500000, 0x00000000, 0x1e300000, 0x00000000,  // 40
0x002c0000, 0x00000000, 0x07580000, 0x00000000, 0x06d00000, 0x00000000, 0x00580000, 0x00000000,  // 48
0x00000000, 0x0000fb00, 0x00000000, 0x40000000, 0x00000000, 0x00000000, 0x00000000, 0x40000000,  // 50
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 58
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 60
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xdeadbeef, 0x00000000, 0x00000000,  // 68
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x138012d6, 0x00985b53, 0x00000001,  // 70
0x351f2e53, 0x4400f126, 0xdeadbeef, 0x00000000, 0x00000000, 0xffffffff, 0xffffffff, 0x3daa0073,  // 78
0xffffffff, 0xffffffff, 0x00000000, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 80
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 88
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 90
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 98
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // a0
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // a8
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // b0
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // b8
0xffffffff, 0xffffffff, 0x00000000, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // c0
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0x00019332, 0x1c7890e7, 0x0054acc0,  // c8
0x45002852, 0x00f603d3, 0x02d98a7a, 0x1b02659d, 0x00000000, 0x00000000, 0x00000000, 0x00000000,  // d0
0x00000000, 0x00000000, 0x00000002, 0x01f001f0, 0x000001f0, 0x00ffafff, 0x00001000, 0x00000001,  // d8
0x00000000, 0x00000000, 0x00000000, 0x80217005, 0x00000000, 0x02000063, 0x02000063, 0x02000063,  // e0
0x00000000, 0x00000000, 0x00000000, 0x0436041c, 0x00000429, 0x000003f1, 0x02000063, 0x0000019a,  // e8
0x0291028e, 0x028e0285, 0x00000000, 0x00000000, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // f0
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0x00000000, 0x00000000, 0x00020003, 0x00000000,  // f8
};

uint32_t ana_vga_1280x1024_corona[] = { // Corona dump
0x0000004f, 0x00000003, 0x00000000, 0x00000000, 0x00000000, 0xffffffff, 0x00000000, 0x00000000,  // 00
0x00060001, 0x00000000, 0x00000000, 0xffffffff, 0x860000d0, 0x00000009, 0x1ffffc00, 0x066c0000,  // 08
0x00000000, 0x00087400, 0xf8671750, 0xb4500698, 0x00629071, 0x5200842a, 0x00000000, 0x010fff26,  // 10
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0xffffffff,  // 18
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0xc0000000, 0x00000000,  // 20
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000,  // 28
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x90f00000, 0x00000000, 0x00000000,  // 30
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000,  // 38
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x90f00000, 0x00000000, 0x00000000, 0x00000000,  // 40
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000,  // 48
0x00000000, 0x00000000, 0x00000000, 0x40000000, 0x00000000, 0x00000000, 0x00000000, 0x40000000,  // 50
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 58
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 60
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xdeadbeef, 0x00000000, 0x00000000,  // 68
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x13ac3439, 0x007305fe, 0x00000001,  // 70
0x351f2e53, 0x4400f126, 0xdeadbeef, 0x00000000, 0x00000000, 0xffffffff, 0xffffffff, 0x79000008,  // 78
0xffffffff, 0xffffffff, 0x00000000, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 80
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 88
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 90
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 98
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // a0
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // a8
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // b0
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // b8
0xffffffff, 0xffffffff, 0x00000000, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // c0
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0x00015332, 0x1c7890e7, 0x0054acc0,  // c8
0x44d01860, 0x0069054f, 0x02d9890d, 0x1b02659d, 0x00000000, 0x00000000, 0x00000000, 0x00000000,  // d0
0x00000000, 0x00000000, 0x00000002, 0x01f001f0, 0x000001f0, 0x00ffafff, 0x00001000, 0x00000001,  // d8
0x00000000, 0x00000000, 0x00000000, 0x80217005, 0x00000000, 0x02000063, 0x02000063, 0x02000063,  // e0
0x00000000, 0x00000000, 0x00000000, 0x043c0423, 0x0000042f, 0x000003f7, 0x02000063, 0x0000019a,  // e8
0x0291028e, 0x028e0285, 0x00000000, 0x00000000, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // f0
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0x00000000, 0x00000000, 0x00020003, 0x00000000,  // f8
};

uint32_t ana_vga_1360x768_corona[] = { // Corona dump
0x0000004f, 0x00000003, 0x00000000, 0x00000000, 0x00000000, 0xffffffff, 0x00000000, 0x00000000,  // 00
0x00180005, 0x00000000, 0x00000000, 0xffffffff, 0x860000d0, 0x00000009, 0x1ffffc00, 0x066c0000,  // 08
0x00000000, 0x00087400, 0xf8c71750, 0xb8550700, 0x00691071, 0x3001831b, 0x00000000, 0x010fff26,  // 10
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0xffffffff,  // 18
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0xc0000000, 0x00000000,  // 20
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000,  // 28
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x90f00000, 0x00000000, 0x00000000,  // 30
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000,  // 38
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x90f00000, 0x00000000, 0x00000000, 0x00000000,  // 40
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000,  // 48
0x00000000, 0x00000000, 0x00000000, 0x40000000, 0x00000000, 0x00000000, 0x00000000, 0x40000000,  // 50
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 58
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 60
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xdeadbeef, 0x00000000, 0x00000000,  // 68
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x5cb04272, 0x00e305fe, 0x00000001,  // 70
0x351f2e53, 0x4400f126, 0xdeadbeef, 0x00000000, 0x00000000, 0xffffffff, 0xffffffff, 0xf153005d,  // 78
0xffffffff, 0xffffffff, 0x00000000, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 80
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 88
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 90
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 98
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // a0
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // a8
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // b0
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // b8
0xffffffff, 0xffffffff, 0x00000000, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // c0
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0x0000d332, 0x1c7890e7, 0x0054acc0,  // c8
0x44a41860, 0x00b20720, 0x02d98091, 0x1b02659d, 0x00000000, 0x00000000, 0x00000000, 0x00000000,  // d0
0x00000000, 0x00000000, 0x00000002, 0x01f001f0, 0x000001f0, 0x00ffafff, 0x00001000, 0x00000001,  // d8
0x00000000, 0x00000000, 0x042e085c, 0x80217005, 0x00000000, 0x02000063, 0x02000063, 0x02000063,  // e0
0x00000000, 0x03f407e8, 0x00000000, 0x043c0422, 0x0000042e, 0x000003f4, 0x02000063, 0x0000019a,  // e8
0x0291028e, 0x028e0285, 0x00000000, 0x00000000, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // f0
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0x00000000, 0x00000000, 0x00020003, 0x00000000,  // f8
};

uint32_t ana_vga_1440x900_corona[] = { // Corona dump
0x0000004f, 0x00000003, 0x00000000, 0x00000000, 0x00000000, 0xffffffff, 0x00000000, 0x00000000,  // 00
0x00180005, 0x00000000, 0x00000000, 0xffffffff, 0x860000d0, 0x00000009, 0x1ffffc00, 0x066c0000,  // 08
0x00000000, 0x00087400, 0xf8c99770, 0xc05a0770, 0x006d9099, 0x3e0183a6, 0x00000000, 0x010fff26,  // 10
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0xffffffff,  // 18
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0xc0000000, 0x00000000,  // 20
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000,  // 28
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x90f00000, 0x00000000, 0x00000000,  // 30
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000,  // 38
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x90f00000, 0x00000000, 0x00000000, 0x00000000,  // 40
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000,  // 48
0x00000000, 0x00000000, 0x00000000, 0x40000000, 0x00000000, 0x00000000, 0x00000000, 0x40000000,  // 50
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 58
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 60
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xdeadbeef, 0x00000000, 0x00000000,  // 68
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x6998910d, 0x001db0a9, 0x00000001,  // 70
0x351f2e53, 0x4400f126, 0xdeadbeef, 0x00000000, 0x00000000, 0xffffffff, 0xffffffff, 0x7eb500c1,  // 78
0xffffffff, 0xffffffff, 0x00000000, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 80
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 88
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 90
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 98
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // a0
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // a8
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // b0
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // b8
0xffffffff, 0xffffffff, 0x00000000, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // c0
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0x0001b332, 0x1c7890e7, 0x0054acc0,  // c8
0x45102083, 0x007f0169, 0x02d90699, 0x1b02659d, 0x00000000, 0x00000000, 0x00000000, 0x00000000,  // d0
0x00000000, 0x00000000, 0x00000002, 0x01f001f0, 0x000001f0, 0x00ffafff, 0x00001000, 0x00000001,  // d8
0x00000000, 0x04380870, 0x00000000, 0x80217005, 0x00000000, 0x02000063, 0x02000063, 0x02000063,  // e0
0x00000000, 0x00000000, 0x00000000, 0x0438041f, 0x0000042b, 0x000003f7, 0x02000063, 0x0000019a,  // e8
0x0291028e, 0x028e0285, 0x00000000, 0x00000000, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // f0
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0x00000000, 0x00000000, 0x00020003, 0x00000000,  // f8
};

uint32_t ana_pal60_corona[] = { // Corona Dump PAL 60
0x0000005f, 0x00000003, 0x00000000, 0x00000007, 0x00000000, 0xffffffff, 0xe880a916, 0x07001482,  // 00
0x00060001, 0x00000029, 0x00000000, 0xffffffff, 0xd8000002, 0x00000001, 0x3c0ffc40, 0x06cf00d8,  // 08
0x24900000, 0xd789e029, 0x90674700, 0x74a8030c, 0x00299039, 0x2651b20d, 0x88773443, 0x0300ebff,  // 10
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0xffffffff,  // 18
0x02540f38, 0x0e600002, 0x02540409, 0x00000002, 0x02540000, 0x03310002, 0x83713c67, 0x081268b2,  // 20
0x106408f9, 0x0ed370c8, 0x00381c0e, 0x00341809, 0x0783b7d7, 0x0753a9d6, 0x00841dfd, 0x07bfc7db,  // 28
0x079fdbf4, 0x07e80005, 0xfdfdfdfe, 0xff010c0a, 0x09060402, 0x80c09c47, 0x069234b1, 0x13b4d123,  // 30
0x1103ccd3, 0x00040606, 0x0024180e, 0x07f3e9eb, 0x078bb3d2, 0x07d7c7d7, 0x073f9bce, 0x000c120d,  // 38
0x003c2010, 0x000000fe, 0xfefd00fe, 0xfdfcfcfd, 0x80c09c45, 0x067228ad, 0x1344b11d, 0x1083b4cf,  // 40
0x00040606, 0x0024180e, 0x07f3e9eb, 0x078bb5d3, 0x07d7c9d8, 0x07479dcf, 0x000c120d, 0x003c200f,  // 48
0x000000ff, 0xfefd00fe, 0xfdfcfcfd, 0x40001f18, 0x0e030d0c, 0x79566e05, 0x56793e3e, 0x4000056e,  // 50
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 58
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 60
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xdeadbeef, 0x00000000, 0x00000000,  // 68
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x6a81440c, 0x003a09ac, 0x00000000,  // 70
0x00000000, 0x00000000, 0xdeadbeef, 0x00000000, 0x00000000, 0xffffffff, 0xffffffff, 0x00000055,  // 78
0xffffffff, 0xffffffff, 0x00000000, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 80
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 88
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 90
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 98
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // a0
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // a8
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // b0
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // b8
0xffffffff, 0xffffffff, 0x00000000, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // c0
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0x00015332, 0x1c7890e7, 0x0054acc0,  // c8
0x44ecf050, 0x006e0654, 0x02d98327, 0x1b02659d, 0x00000000, 0x00000000, 0x00000000, 0x00000000,  // d0
0x00000000, 0x00000000, 0x00000002, 0x01f001f0, 0x000001f0, 0x00ffafff, 0x00001000, 0x00000001,  // d8
0x00000000, 0x00000000, 0x00000000, 0x80217005, 0x00000000, 0x02000063, 0x02000063, 0x02000063,  // e0
0x00000000, 0x03df07bf, 0x00000000, 0x041103f8, 0x00000407, 0x000003e0, 0x02000063, 0x0000019a,  // e8
0x0291028e, 0x028e0285, 0x00000000, 0x00000000, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // f0
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0x00000000, 0x00000000, 0x00020003, 0x00000000,  // f8
};

uint32_t ana_pal50_corona[] = { // Corona Dump PAL 50
0x00000051, 0x00000003, 0x00000000, 0x00000007, 0x00000000, 0xffffffff, 0x4bc44112, 0x08c001c6,  // 00
0x00000008, 0x00000029, 0x00000000, 0xffffffff, 0xd800002a, 0x00000001, 0x3c0ffc40, 0x06cf00d8,  // 08
0x24900300, 0xd789e029, 0x80574700, 0x7f280310, 0x0029e03a, 0x2c5d2271, 0x66573423, 0x050093d4,  // 10
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0xffffffff,  // 18
0x02540f38, 0x0e600002, 0x02540409, 0x00000002, 0x02540000, 0x03310002, 0x8281085e, 0x07b264b5,  // 20
0x11a4550b, 0x0fb39cd0, 0x00301c10, 0x00442410, 0x07a3c1d9, 0x0753a1cf, 0x0047fbec, 0x0783add1,  // 28
0x07c3f1ff, 0x0014140e, 0xfcfcfbfb, 0xfbfc0906, 0x0401fffd, 0xc0000000, 0x00000000, 0x00000000,  // 30
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000,  // 38
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0xc0000000, 0x00000000, 0x00000000, 0x00000000,  // 40
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000,  // 48
0x00000000, 0x00000000, 0x00000000, 0x40001f18, 0x0e030d0c, 0x79566e05, 0x56793e3e, 0x4000056e,  // 50
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 58
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 60
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xdeadbeef, 0x00000000, 0x00000000,  // 68
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x0222d35b, 0x00137d23, 0x00000000,  // 70
0x00000000, 0x00000000, 0xdeadbeef, 0x00000000, 0x00000000, 0xffffffff, 0xffffffff, 0x000000b0,  // 78
0xffffffff, 0xffffffff, 0x00000000, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 80
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 88
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 90
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 98
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // a0
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // a8
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // b0
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // b8
0xffffffff, 0xffffffff, 0x00000000, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // c0
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0x00019332, 0x1c7890e7, 0x0054acc0,  // c8
0x44ecf050, 0x006405be, 0x02d986f1, 0x1b02659d, 0x00000000, 0x00000000, 0x00000000, 0x00000000,  // d0
0x00000000, 0x00000000, 0x00000002, 0x01f001f0, 0x000001f0, 0x00ffafff, 0x00001000, 0x00000001,  // d8
0x041b0836, 0x00000000, 0x00000000, 0x80217005, 0x00000000, 0x02000063, 0x02000063, 0x02000063,  // e0
0x00000000, 0x00000000, 0x00000000, 0x0433041b, 0x00000427, 0x000003f0, 0x02000063, 0x0000019a,  // e8
0x0291028e, 0x028e0285, 0x00000000, 0x00000000, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // f0
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0x00000000, 0x00000000, 0x00020003, 0x00000000,  // f8
};

uint32_t ana_yuv_480p_corona[] = {
0x0000004f, 0x00000003, 0x00000000, 0x00000000, 0x00000000, 0xffffffff, 0x5180a920, 0x22c008cd,  // 00
0x00060001, 0x00000029, 0x00000000, 0xffffffff, 0xa8000050, 0x00000001, 0x3c0ffc40, 0x00000000,  // 08
0x24900000, 0xd789e029, 0x90c73700, 0x76a8030c, 0x005a7073, 0x4c03820d, 0x00000000, 0x0401dbf3,  // 10
0x51043920, 0x2f00014d, 0x1008804d, 0x00000e08, 0x00000000, 0x00000000, 0x00000053, 0xffffffff,  // 18
0x02540f38, 0x0e600002, 0x02540409, 0x00000002, 0x02540000, 0x03310002, 0xc0000000, 0x00000000,  // 20
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000,  // 28
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x81915c9e, 0x00000000, 0x13946ce3,  // 30
0x00000000, 0x00080e0d, 0x00000000, 0x07e3cdd6, 0x00000000, 0x07b3a7cd, 0x00000000, 0x00181c10,  // 38
0x00000000, 0x00fffe00, 0x0000fefd, 0xfd000000, 0x8191589b, 0x00000000, 0x13244cdf, 0x00000000,  // 40
0x00080e0c, 0x00000000, 0x07e3cfd7, 0x00000000, 0x07b3a9ce, 0x00000000, 0x00181c0f, 0x00000000,  // 48
0x00fffe00, 0x0000fefd, 0xfd000000, 0x40000000, 0x00000000, 0x00000000, 0x00000000, 0x40000000,  // 50
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 58
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 60
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xdeadbeef, 0x00000000, 0x00000000,  // 68
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x4b96c4ac, 0x00885b53, 0x00000000,  // 70
0x00000000, 0x00000000, 0xdeadbeef, 0x00000000, 0x00000000, 0xffffffff, 0xffffffff, 0x00000070,  // 78
0xffffffff, 0xffffffff, 0x00000000, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 80
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 88
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 90
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 98
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // a0
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // a8
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // b0
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // b8
0xffffffff, 0xffffffff, 0x00000000, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // c0
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0x00019332, 0x1c7890e7, 0x0054acc0,  // c8
0x44ec7850, 0x006e0654, 0x02d98327, 0x1b02659d, 0x00000000, 0x00000000, 0x00000000, 0x00000000,  // d0
0x00000000, 0x00000000, 0x00000002, 0x01f001f0, 0x000001f0, 0x00ffafff, 0x00001000, 0x00000001,  // d8
0x0415082a, 0x00000000, 0x00000000, 0x80217005, 0x00000000, 0x02000063, 0x02000063, 0x02000063,  // e0
0x00000000, 0x03f007e0, 0x00000000, 0x042d0415, 0x00000421, 0x000003f0, 0x02000063, 0x0000019a,  // e8
0x0291028e, 0x028e0285, 0x00000000, 0x00000000, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // f0
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0x00000000, 0x00000000, 0x00020003, 0x00000000,  // f8
};

uint32_t ana_yuv_720p_corona[] = { // Corona dump
0x0000004f, 0x00000003, 0x00000000, 0x00000000, 0x00000000, 0xffffffff, 0x4c00a915, 0x22800730,  // 00
0x0024000d, 0x00000029, 0x00000000, 0xffffffff, 0x88000090, 0x00000001, 0x3c0ffc40, 0x00000000,  // 08
0x24900000, 0xd789e029, 0x90a2a728, 0x96500672, 0x0012d62d, 0x320282ee, 0x00a00000, 0x030273fe,  // 10
0x4b843915, 0x2ea000f0, 0x1108804d, 0x00000e04, 0x00000000, 0x00000000, 0x0000000f, 0xffffffff,  // 18
0x02540f38, 0x0e600002, 0x02540409, 0x00000002, 0x02540000, 0x03310002, 0xc0000000, 0x00000000,  // 20
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000,  // 28
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x85700000, 0x00000000, 0x11900000,  // 30
0x00000000, 0x00180000, 0x00000000, 0x07a00000, 0x00000000, 0x07500000, 0x00000000, 0x00340000,  // 38
0x00000000, 0x00000000, 0x0000fd00, 0x00000000, 0x85500000, 0x00000000, 0x11300000, 0x00000000,  // 40
0x00180000, 0x00000000, 0x07a00000, 0x00000000, 0x07540000, 0x00000000, 0x00340000, 0x00000000,  // 48
0x00000000, 0x0000fd00, 0x00000000, 0x40000000, 0x00000000, 0x00000000, 0x00000000, 0x40000000,  // 50
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 58
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 60
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xdeadbeef, 0x00000000, 0x00000000,  // 68
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x6ea63397, 0x00f85b53, 0x00000000,  // 70
0x00000000, 0x00000000, 0xdeadbeef, 0x00000000, 0x00000000, 0xffffffff, 0xffffffff, 0x00000070,  // 78
0xffffffff, 0xffffffff, 0x00000000, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 80
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 88
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 90
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 98
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // a0
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // a8
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // b0
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // b8
0xffffffff, 0xffffffff, 0x00000000, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // c0
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0x00019332, 0x1c7890e7, 0x0054acc0,  // c8
0x44ec2850, 0x00b60a8c, 0x02d90bd4, 0x1b02659d, 0x00000000, 0x00000000, 0x00000000, 0x00000000,  // d0
0x00000000, 0x00000000, 0x00000002, 0x01f001f0, 0x000001f0, 0x00ffafff, 0x00001000, 0x00000001,  // d8
0x00000000, 0x00000000, 0x00000000, 0x80217005, 0x00000000, 0x02000063, 0x02000063, 0x02000063,  // e0
0x00000000, 0x00000000, 0x00000000, 0x043a0421, 0x0000042d, 0x000003f5, 0x02000063, 0x0000019a,  // e8
0x0291028e, 0x028e0285, 0x00000000, 0x00000000, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // f0
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0x00000000, 0x00000000, 0x00020003, 0x00000000,  // f8
};

uint32_t ana_hdmi_720p_corona[] = { // Corona dump
0x000002c1, 0x0000001b, 0x00000000, 0x00000000, 0x00000000, 0xffffffff, 0x00000000, 0x00000000,  // 00
0x00000000, 0x00000000, 0x00000000, 0xffffffff, 0x860000d0, 0x00000009, 0x1ffffc00, 0x066c0000,  // 08
0x00000000, 0x00087400, 0xf8529750, 0x82500672, 0x0064b029, 0x320282ee, 0x00000000, 0x00000000,  // 10
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0xffffffff,  // 18
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000,  // 20
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000,  // 28
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000,  // 30
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000,  // 38
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000,  // 40
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000,  // 48
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000,  // 50
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 58
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 60
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xdeadbeef, 0x00000000, 0x00000000,  // 68
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00001001, 0x00011a78, 0x00000001,  // 70
0x351f2e53, 0x4400f126, 0xdeadbeef, 0x00000000, 0x00000000, 0xffffffff, 0xffffffff, 0x911e0037,  // 78
0xffffffff, 0xffffffff, 0x00000000, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 80
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 88
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 90
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 98
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // a0
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // a8
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // b0
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // b8
0xffffffff, 0xffffffff, 0x00000000, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // c0
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0x00019332, 0x1c7890e7, 0x0054acc0,  // c8
0x44ec28a1, 0x00b60546, 0x02d90bc1, 0x1b02659d, 0x00000000, 0x00000000, 0x00000000, 0x0000007f,  // d0
0x0000007f, 0x00000000, 0x00000002, 0x01f001f0, 0x000001f0, 0x00ffafff, 0x00001000, 0x00000001,  // d8
0x00000000, 0x00000000, 0x00000000, 0x80217005, 0x00000000, 0x02000063, 0x02000063, 0x02000063,  // e0
0x00000000, 0x00000000, 0x00000000, 0x041f0406, 0x00000412, 0x000003de, 0x02000063, 0x0000019a,  // e8
0x026b026b, 0x026b026b, 0x00000000, 0x00000000, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // f0
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0x00000000, 0x00000000, 0x00020003, 0x00000000,  // f8
};

uint32_t ana_ntsc_corona[] = {
0x00000051, 0x00000003, 0x00000000, 0x00000007, 0x00000000, 0xffffffff, 0xe880a916, 0x07001482,  // 00
0x00060001, 0x00000029, 0x00000000, 0xffffffff, 0xd8000000, 0x00000001, 0x3c0ffc40, 0x066c0000,  // 08
0x24900300, 0xd789e029, 0x00674700, 0x74a8030c, 0x00299039, 0x2651b20d, 0x67672323, 0x0300ebff,  // 10
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0xffffffff,  // 18
0x02540f38, 0x0e600002, 0x02540409, 0x00000002, 0x02540000, 0x03310002, 0x8381406a, 0x084274b6,  // 20
0x10c420ff, 0x0f2384cd, 0x00381e0f, 0x00381809, 0x0783b5d6, 0x074fa7d5, 0x00881dfc, 0x07bbc7db,  // 28
0x079bd9f3, 0x07e80005, 0xfdfdfdfe, 0xff000c0b, 0x09060402, 0xc0000000, 0x00000000, 0x00000000,  // 30
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000,  // 38
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0xc0000000, 0x00000000, 0x00000000, 0x00000000,  // 40
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000,  // 48
0x00000000, 0x00000000, 0x00000000, 0x40001e18, 0x0e030e0c, 0x0a616139, 0x610a3b3b, 0x40003961,  // 50
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 58
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 60
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xdeadbeef, 0x00000000, 0x00000000,  // 68
0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x6c8d8255, 0x00685b53, 0x00000000,  // 70
0x00000000, 0x00000000, 0xdeadbeef, 0x00000000, 0x00000000, 0xffffffff, 0xffffffff, 0x000000f7,  // 78
0xffffffff, 0xffffffff, 0x00000000, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 80
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 88
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 90
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // 98
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // a0
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // a8
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // b0
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // b8
0xffffffff, 0xffffffff, 0x00000000, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // c0
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0x00015332, 0x1c7890e7, 0x0054acc0,  // c8
0x44ecf050, 0x006e0654, 0x02d98327, 0x1b02659d, 0x00000000, 0x00000000, 0x00000000, 0x00000000,  // d0
0x00000000, 0x00000000, 0x00000002, 0x01f001f0, 0x000001f0, 0x00ffafff, 0x00001000, 0x00000001,  // d8
0x04000800, 0x041b0836, 0x00000000, 0x80217005, 0x00000000, 0x02000063, 0x02000063, 0x02000063,  // e0
0x00000000, 0x00000000, 0x00000000, 0x041b0400, 0x0000040f, 0x000003d1, 0x02000063, 0x0000019a,  // e8
0x0291028e, 0x028e0285, 0x00000000, 0x00000000, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff,  // f0
0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, 0x00000000, 0x00000000, 0x00020003, 0x00000000,  // f8
};

struct mode_s
{
	char* name;
	uint32_t* ana;
	int height;
	int total_height;
	int active_height;
	int width;
	int total_width;
	int real_active_width;
	int hsync_offset;	
	int vsync_offset;		
	int composite_sync;
	int is_progressive;
	int rgb;
	int hdmi;
	int overscan;
} xenos_modes[] = {
	{
		.name = "PAL50",
		.ana = ana_pal50,
		.height = 288,
		.total_height = 625,
		.active_height = 288,
		.width = 640,
		.total_width = 784,
		.real_active_width = 640,
		.hsync_offset = 91,
		.vsync_offset = 44,
		.composite_sync = 1,
		.is_progressive = 0,
		.rgb = 0,
		.hdmi = 0,
		.overscan = 1,
	},
	{
		.name = "PAL60",
		.ana = ana_pal60,
		.height = 240,
		.total_height = 525,
		.active_height = 240,
		.width = 640,
		.total_width = 780,
		.real_active_width = 640,
		.hsync_offset = 80,		
		.vsync_offset = 38,		
		.composite_sync = 1,
		.is_progressive = 0,
		.rgb = 0,
		.hdmi = 0,
		.overscan = 1,
	},
	{
		.name = "NTSC",
		.ana = ana_ntsc,
		.height = 240,
		.total_height = 525,
		.active_height = 240,
		.width = 640,
		.total_width = 780,
		.real_active_width = 640,
		.hsync_offset = 80,
		.vsync_offset = 38,
		.composite_sync = 1,
		.is_progressive = 0,
		.rgb = 0,
		.hdmi = 0,
		.overscan = 1,
	},
	{
		.name = "Component 480p",
		.ana = ana_yuv_480p,
		.height = 480,
		.total_height = 525,
		.active_height = 480,
		.width = 640,
		.total_width = 780,
		.real_active_width = 640,
		.hsync_offset = 82,		
		.vsync_offset = 38,
		.composite_sync = 1,
		.is_progressive = 1,
		.rgb = 0,
		.hdmi = 0,
		.overscan = 1,		
	},
	{
		.name = "Component 720p",
		.ana = ana_yuv_720p,
		.height = 720,
		.total_height = 750,
		.active_height = 720,
		.width = 1280,
		.total_width = 1650,
		.real_active_width = 1280,
		.hsync_offset = 245,
		.vsync_offset = 25,
		.composite_sync = 1,
		.is_progressive = 1,
		.rgb = 0,
		.hdmi = 0,
		.overscan = 1,
	},
	{	
		.name = "HDMI 720p",
		.ana = ana_hdmi_720p,
		.height = 720,
		.total_height = 750,
		.active_height = 720,
		.width = 1280,
		.total_width = 1650,
		.real_active_width = 1280,
		.hsync_offset = 259,
		.vsync_offset = 25,
		.composite_sync = 0,
		.is_progressive = 1,
		.rgb = 1,
		.hdmi = 1,
		.overscan = 1,
	},
	{
		.name = "VGA 640x480",
		.ana = ana_vga_640x480,
		.height = 480,
		.total_height = 525,
		.active_height = 480,
		.width = 640,
		.total_width = 800,
		.real_active_width = 640,
		.hsync_offset = 86,		
		.vsync_offset = 35,
		.composite_sync = 0,
		.is_progressive = 1,		
		.rgb = 1,
		.hdmi = 0,
		.overscan = 0,
	}, 
	{
		.name = "VGA 1024x768",
		.ana = ana_vga_1024x768,
		.height = 768,
		.total_height = 806,
		.active_height = 768,
		.width = 1024,
		.total_width = 1344,
		.real_active_width = 1024,
		.hsync_offset = 235,
		.vsync_offset = 35,
		.composite_sync = 0,
		.is_progressive = 1,
		.rgb = 1,
		.hdmi = 0,
		.overscan = 0,
	},
	{
		.name = "VGA 1280x720",
		.ana = ana_vga_1280x720,
		.height = 720,
		.total_height = 750,
		.active_height = 720,
		.width = 1280,
		.total_width = 1650,
		.real_active_width = 1280,
		.hsync_offset = 199,
		.vsync_offset = 25,
		.composite_sync = 0,
		.is_progressive = 1,
		.rgb = 1,
		.hdmi = 0,
		.overscan = 0,		
	},
	{
		.name = "VGA 1280x768",
		.ana = ana_vga_1280x768,
		.height = 768,
		.total_height = 798,
		.active_height = 768,
		.width = 1280,
		.total_width = 1664,
		.real_active_width = 1280,		
		.hsync_offset = 259,
		.vsync_offset = 27,
		.composite_sync = 0,
		.is_progressive = 1,
		.rgb = 1,
		.hdmi = 0,
		.overscan = 0,
	},
	{	
		.name = "VGA 1280x1024",
		.ana = ana_vga_1280x1024,
		.height = 1024,
		.total_height = 1066,
		.active_height = 1024,
		.width = 1280,
		.total_width = 1688,
		.real_active_width = 1280,
		.hsync_offset = 293,
		.vsync_offset = 41,
		.composite_sync = 0,
		.is_progressive = 1,
		.rgb = 1,
		.hdmi = 0,
		.overscan = 0,
	},
	{
		.name = "VGA 1360x768",
		.ana = ana_vga_1360x768,
		.height = 768,
		.total_height = 795,
		.active_height = 768,
		.width = 1376,
		.total_width = 1792,
		.real_active_width = 1360,
		.hsync_offset = 301,
		.vsync_offset = 24,
		.composite_sync = 0,
		.is_progressive = 1,
		.rgb = 1,
		.hdmi = 0,
		.overscan = 0,
	},	
	{	
		.name = "VGA 1440x900",
		.ana = ana_vga_1440x900,
		.height = 896, //FIXME: EDRAM isn't big enough to render 1440*900
		.total_height = 934,
		.active_height = 900,
		.width = 1440,
		.total_width = 1904,
		.real_active_width = 1440,
		.hsync_offset = 317,
		.vsync_offset = 31,
		.composite_sync = 0,
		.is_progressive = 1,
		.rgb = 1,
		.hdmi = 0,
		.overscan = 0,
	},
};

struct mode_s xenos_modes_corona[] = {
	{
		.name = "PAL50",
		.ana = ana_pal50_corona,
		.height = 288,
		.total_height = 625,
		.active_height = 288,
		.width = 640,
		.total_width = 784,
		.real_active_width = 640,
		.hsync_offset = 91,
		.vsync_offset = 44,
		.composite_sync = 1,
		.is_progressive = 0,
		.rgb = 0,
		.hdmi = 0,
		.overscan = 1,
	},
	{
		.name = "PAL60",
		.ana = ana_pal60_corona,
		.height = 240,
		.total_height = 525,
		.active_height = 240,
		.width = 640,
		.total_width = 780,
		.real_active_width = 640,
		.hsync_offset = 80,		
		.vsync_offset = 38,		
		.composite_sync = 1,
		.is_progressive = 0,
		.rgb = 0,
		.hdmi = 0,
		.overscan = 1,
	},
	{
		.name = "NTSC",
		.ana = ana_ntsc_corona,
		.height = 240,
		.total_height = 525,
		.active_height = 240,
		.width = 640,
		.total_width = 780,
		.real_active_width = 640,
		.hsync_offset = 80,
		.vsync_offset = 38,
		.composite_sync = 1,
		.is_progressive = 0,
		.rgb = 0,
		.hdmi = 0,
		.overscan = 1,
	},
	{
		.name = "Component 480p",
		.ana = ana_yuv_480p_corona,
		.height = 480,
		.total_height = 525,
		.active_height = 480,
		.width = 640,
		.total_width = 780,
		.real_active_width = 640,
		.hsync_offset = 82,		
		.vsync_offset = 38,
		.composite_sync = 1,
		.is_progressive = 1,
		.rgb = 0,
		.hdmi = 0,
		.overscan = 1,		
	},
	{
		.name = "Component 720p",
		.ana = ana_yuv_720p_corona,
		.height = 720,
		.total_height = 750,
		.active_height = 720,
		.width = 1280,
		.total_width = 1650,
		.real_active_width = 1280,
		.hsync_offset = 245,
		.vsync_offset = 25,
		.composite_sync = 1,
		.is_progressive = 1,
		.rgb = 0,
		.hdmi = 0,
		.overscan = 1,
	},
	{	
		.name = "HDMI 720p",
		.ana = ana_hdmi_720p_corona,
		.height = 720,
		.total_height = 750,
		.active_height = 720,
		.width = 1280,
		.total_width = 1650,
		.real_active_width = 1280,
		.hsync_offset = 259,
		.vsync_offset = 25,
		.composite_sync = 0,
		.is_progressive = 1,
		.rgb = 1,
		.hdmi = 1,
		.overscan = 1,
	},
	{
		.name = "VGA 640x480",
		.ana = ana_vga_640x480_corona,
		.height = 480,
		.total_height = 525,
		.active_height = 480,
		.width = 640,
		.total_width = 800,
		.real_active_width = 640,
		.hsync_offset = 86,		
		.vsync_offset = 35,
		.composite_sync = 0,
		.is_progressive = 1,		
		.rgb = 1,
		.hdmi = 0,
		.overscan = 0,
	}, 
	{
		.name = "VGA 1024x768",
		.ana = ana_vga_1024x768_corona,
		.height = 768,
		.total_height = 806,
		.active_height = 768,
		.width = 1024,
		.total_width = 1344,
		.real_active_width = 1024,
		.hsync_offset = 235,
		.vsync_offset = 35,
		.composite_sync = 0,
		.is_progressive = 1,
		.rgb = 1,
		.hdmi = 0,
		.overscan = 0,
	},
	{
		.name = "VGA 1280x720",
		.ana = ana_vga_1280x720_corona,
		.height = 720,
		.total_height = 750,
		.active_height = 720,
		.width = 1280,
		.total_width = 1650,
		.real_active_width = 1280,
		.hsync_offset = 199,
		.vsync_offset = 25,
		.composite_sync = 0,
		.is_progressive = 1,
		.rgb = 1,
		.hdmi = 0,
		.overscan = 0,		
	},
	{
		.name = "VGA 1280x768",
		.ana = ana_vga_1280x768_corona,
		.height = 768,
		.total_height = 798,
		.active_height = 768,
		.width = 1280,
		.total_width = 1664,
		.real_active_width = 1280,		
		.hsync_offset = 259,
		.vsync_offset = 27,
		.composite_sync = 0,
		.is_progressive = 1,
		.rgb = 1,
		.hdmi = 0,
		.overscan = 0,
	},
	{	
		.name = "VGA 1280x1024",
		.ana = ana_vga_1280x1024_corona,
		.height = 1024,
		.total_height = 1066,
		.active_height = 1024,
		.width = 1280,
		.total_width = 1688,
		.real_active_width = 1280,
		.hsync_offset = 293,
		.vsync_offset = 41,
		.composite_sync = 0,
		.is_progressive = 1,
		.rgb = 1,
		.hdmi = 0,
		.overscan = 0,
	},
	{
		.name = "VGA 1360x768",
		.ana = ana_vga_1360x768_corona,
		.height = 768,
		.total_height = 795,
		.active_height = 768,
		.width = 1376,
		.total_width = 1792,
		.real_active_width = 1360,
		.hsync_offset = 301,
		.vsync_offset = 24,
		.composite_sync = 0,
		.is_progressive = 1,
		.rgb = 1,
		.hdmi = 0,
		.overscan = 0,
	},	
	{	
		.name = "VGA 1440x900",
		.ana = ana_vga_1440x900_corona,
		.height = 896, //FIXME: EDRAM isn't big enough to render 1440*900
		.total_height = 934,
		.active_height = 900,
		.width = 1440,
		.total_width = 1904,
		.real_active_width = 1440,
		.hsync_offset = 317,
		.vsync_offset = 31,
		.composite_sync = 0,
		.is_progressive = 1,
		.rgb = 1,
		.hdmi = 0,
		.overscan = 0,
	},
};

#endif
/* ---- libxenon drivers/xenon_smc/xenon_smc.c */
int xenon_smc_ana_write(uint8_t addr, uint32_t val)
{
	uint8_t buf[16];
	
	memset(buf, 0, 16);
	
	buf[0] = 0x11;
	buf[1] = 0x60;
	buf[3] = 0x80 | 0x70;
	
	buf[6] = addr;
	
	buf[8] = val;
	buf[9] = val >> 8;
	buf[10] = val >> 16;
	buf[11] = val >> 24;

	xenon_smc_send_message(buf);

	xenon_smc_receive_response(buf);
	if (buf[1] != 0)
	{
		uprintf("xenon_smc_ana_write failed, addr=%02x, err=%d\n", addr, buf[1]);
		return -1;
	}
	
	return 0;
}

int xenon_smc_ana_read(uint8_t addr, uint32_t *val)
{
	uint8_t buf[16];
	memset(buf, 0, 16);

	buf[0] = 0x11;
	buf[1] = 0x10;
	buf[2] = 5;
	buf[3] = 0x80 | 0x70;
	buf[5] = 0xF0;
	buf[6] = addr;
	
	xenon_smc_send_message(buf);
	xenon_smc_receive_response(buf);
	if (buf[1] != 0)
	{
		uprintf("xenon_smc_ana_read failed, addr=%02x, err=%d\n", addr, buf[1]);
		return -1;
	}
	*val = buf[4] | (buf[5] << 8) | (buf[6] << 16) | (buf[7] << 24);
	return 0;
}

int xenon_smc_i2c_ddc_lock(int lock)
{
	uint8_t buf[16];
    memset(buf, 0, 16);
	
	buf[0] = 0x11;
	buf[1] = (lock)?3:5;

	xenon_smc_send_message(buf);

	xenon_smc_receive_response(buf);
	if (buf[1] != 0)
	{
		uprintf("xenon_smc_i2c_ddc_lock failed, err=%d\n", buf[1]);
		return -1;
	}
	
	return 0;
}

int xenon_smc_i2c_write(uint16_t addr, uint8_t val)
{
	uint8_t buf[16];
    memset(buf, 0, 16);
	
	int tmp=(addr>=0x200)?0x3d:0x39;
	int ddc=(addr>=0x1d0 && addr<=0x1f5);

    buf[0] = 0x11;
	buf[1] = (ddc)?0x21:0x20;
	buf[3] = tmp | 0x80; //3d
	
	buf[6] = addr & 0xff; //3a
	buf[7] = val;

	xenon_smc_send_message(buf);

	xenon_smc_receive_response(buf);
	if (buf[1] != 0)
	{
		uprintf("xenon_smc_i2c_write failed, addr=%04x, err=%d\n", addr, buf[1]);
		return -1;
	}
	
	return 0;
}

int xenon_smc_i2c_read(uint16_t addr, uint8_t *val)
{
	uint8_t buf[16];
	memset(buf, 0, 16);

    int tmp=(addr>=0x200)?0x3d:0x39;
	int ddc=(addr>=0x1d0 && addr<=0x1f5);

	buf[0] = 0x11; //40
	buf[1] = (ddc)?0x11:0x10;//3f
	buf[2] = 1; //3e
	buf[3] = buf[5] = tmp | 0x80; //3d 3b
    buf[6] = addr & 0xff; //3a
	
	xenon_smc_send_message(buf);
	xenon_smc_receive_response(buf);
	if (buf[1] != 0)
	{
		uprintf("xenon_smc_i2c_read failed, addr=%04x, err=%d\n", addr, buf[1]);
		return -1;
	}
	*val = buf[3];
	return 0;
}

int xenon_smc_read_avpack(void)
{
	uint8_t buf[16] = {0x0f};
	xenon_smc_send_message(buf);
	xenon_smc_receive_response(buf);
	return buf[1];
}

/* ---- libxenon drivers/xb360/xb360.c */
unsigned int xenon_get_DVE()
{
	unsigned int DVEversion, tmp;
	xenon_smc_ana_read(0xfe, &DVEversion);
	tmp = DVEversion;
	tmp = (tmp & ~0xF0) | ((DVEversion >> 12) & 0xF0);
	return (tmp & 0xFF);
}

unsigned int xenon_get_PCIBridgeRevisionID()
{
	return ((read32(0xd0000008) << 24) >> 24);
}

unsigned int xenon_get_XenosID()
{
	return ((read32(0xd0010000) >> 16) & 0xFFFF);
}

int xenon_get_console_type()
{
	unsigned int PVR, PCIBridgeRevisionID, DVEversion;

	PCIBridgeRevisionID = xenon_get_PCIBridgeRevisionID();
	DVEversion = xenon_get_DVE();
	PVR = xenon_get_CPU_PVR();

	if(PVR <= 0x710300) // DD3 or older CPU, must be a Xenon or Zephyr
	{
		if(DVEversion >= 0x11) // We've got HANA, this must be a zephyr
		{
			return REV_ZEPHYR;
		}
		else
		{
			return REV_XENON;
		}
	}
	else if(PVR <= 0x710500) // Loki CPU, must be a Falcon or Jasper
	{
		if(PCIBridgeRevisionID >= 0x60)
		{
			return REV_JASPER;
		}
		else
		{
			return REV_FALCON;
		}
	}
	else if(PVR <= 0x710800) // Vejle CPU, must be Trinity or Corona
	{
		if (DVEversion >= 0x20)
		{
			if (PCIBridgeRevisionID >= 0x70 && sfcx_readreg(SFCX_PHISON) != 0)
				return REV_CORONA_PHISON;
			return REV_CORONA;
		}
		else
			return REV_TRINITY;
	}
	else if(PVR <= 0x710A00) // Oban CPU, must be Winchester
	{
		if (PCIBridgeRevisionID >= 0x70 && sfcx_readreg(SFCX_PHISON) != 0)
			return REV_WINCHESTER_MMC;
		return REV_WINCHESTER;
	}

	return REV_UNKNOWN;
}

/* ---- libxenon drivers/xenon_smc/xenon_gpio.c */
#define SMC_BASE 0xea001000
void xenon_gpio_set_oe(uint32_t clear, uint32_t set)
{
	write32(SMC_BASE + 0x20, (read32(SMC_BASE + 0x20) &~ clear) | set);
}

void xenon_gpio_set(uint32_t clear, uint32_t set)
{
	write32(SMC_BASE + 0x34, (read32(SMC_BASE + 0x34) &~ clear) | set);
}

/* ---- libxenon drivers/xenos/xenos_edid.c */
/*
 * Copyright (c) 2006 Luc Verhaegen (quirks list)
 * Copyright (c) 2007-2008 Intel Corporation
 *   Jesse Barnes <jesse.barnes@intel.com>
 *
 * DDC probing routines (drm_ddc_read & drm_do_probe_ddc_edid) originally from
 * FB layer.
 *   Copyright (C) 2006 Dennis Munsie <dmunsie@cecropia.com>
 *
 * Permission is hereby granted, free of charge, to any person obtaining a
 * copy of this software and associated documentation files (the "Software"),
 * to deal in the Software without restriction, including without limitation
 * the rights to use, copy, modify, merge, publish, distribute, sub license,
 * and/or sell copies of the Software, and to permit persons to whom the
 * Software is furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice (including the
 * next paragraph) shall be included in all copies or substantial portions
 * of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NON-INFRINGEMENT. IN NO EVENT SHALL
 * THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING
 * FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER
 * DEALINGS IN THE SOFTWARE.
 */

/* edited to fit in libxenon */


/* define the number of Extension EDID block */
#define MAX_EDID_EXT_NUM 4

/* Valid EDID header has these bytes */
static const u8 edid_header[] = {
	0x00, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0x00
};

/**
 * edid_is_valid - sanity check EDID data
 * @edid: EDID data
 *
 * Sanity check the EDID block by looking at the header, the version number
 * and the checksum.  Return 0 if the EDID doesn't check out, or 1 if it's
 * valid.
 */
static BOOL edid_is_valid(struct edid *edid)
{
	int i, score = 0;
	u8 csum = 0;
	u8 *raw_edid = (u8 *)edid;

	for (i = 0; i < sizeof(edid_header); i++)
		if (raw_edid[i] == edid_header[i])
			score++;

	if (score == 8) ;
	else if (score >= 6) {
		printf("Fixing EDID header\n");
		memcpy(raw_edid, edid_header, sizeof(edid_header));
	} else
		goto bad;

	for (i = 0; i < EDID_LENGTH; i++)
		csum += raw_edid[i];
	if (csum) {
		printf("EDID checksum is invalid, remainder is %d\n", csum);
		goto bad;
	}

	if (edid->version != 1) {
		printf("EDID has major version %d, instead of 1\n", edid->version);
		goto bad;
	}

	if (edid->revision > 4)
		printf("EDID minor > 4, assuming backward compatibility\n");

	return 1;

bad:
	return 0;
}

static int ddc_init(){
	int ret=0;
	
	xenon_smc_i2c_ddc_lock(1);

	ret=xenon_smc_i2c_write(0x1ec, 0);
	if(ret) goto err;

	// address
	ret=xenon_smc_i2c_write(0x1ed, 0xa0);
	if(ret) goto err;	
		
	// 1 byte at a time
	ret=xenon_smc_i2c_write(0x1f0, 1); 
	if(ret) goto err;	
	ret=xenon_smc_i2c_write(0x1f1, 0);
	if(ret) goto err;	
	ret=xenon_smc_i2c_write(0x1f5, 1);
	if(ret) goto err;	
	
	// reset
	ret=xenon_smc_i2c_write(0x1f3, 0xf);
	if(ret) goto err;	
	ret=xenon_smc_i2c_write(0x1f3, 0xa);
	if(ret) goto err;	
	ret=xenon_smc_i2c_write(0x1f3, 9);
	if(ret) goto err;	
	ret=xenon_smc_i2c_write(0x1f2, 0x60);

err:
	xenon_smc_i2c_ddc_lock(0);
	return ret;
}

static int ddc_read_byte(int offset,unsigned char *b){
	int ret=0;
	unsigned char bb;
	
	xenon_smc_i2c_ddc_lock(1);
	
	// offset
	ret=xenon_smc_i2c_write(0x1ee, offset>>8);
	if(ret) goto err;	
	ret=xenon_smc_i2c_write(0x1ef, offset&0xff);
	if(ret) goto err;	
	
	// start
	ret=xenon_smc_i2c_write(0x1f3, 4);
	if(ret) goto err;	
	
	// wait for end
	for(;;){
		ret=xenon_smc_i2c_read(0x1f2, &bb);
		if(ret) goto err;	
		if(!(bb&0x10)) break;
		udelay(10);
	}
	
	// read result
	ret=xenon_smc_i2c_read(0x1f4, b);
	if(ret) goto err;	
	
err:
	xenon_smc_i2c_ddc_lock(0);
	return ret;
}


/**
 * Get EDID information via I2C.
 *
 * \param adapter : i2c device adaptor
 * \param buf     : EDID data buffer to be filled
 * \param len     : EDID data buffer length
 * \return 0 on success or -1 on failure.
 *
 * Try to fetch EDID information by calling i2c driver function.
 */
int xenos_do_probe_ddc_edid(unsigned char *buf, int len)
{
	int i;
	
	if(ddc_init()) return -1;
	
	for(i=0;i<len;++i) if (ddc_read_byte(i,&buf[i])) return -1;
	
//	buffer_dump(buf,len);
	return 0;
}

static int xenos_ddc_read_edid(unsigned char *buf, int len)
{
	int i;

	for (i = 0; i < 4; i++) {
		if (xenos_do_probe_ddc_edid(buf, len))
			return -1;
		if (edid_is_valid((struct edid *)buf))
			return 0;
	}

	/* repeated checksum failures; warn, but carry on */
	printf("EDID invalid.\n");
	return -1;
}

/**
 * drm_get_edid - get EDID data, if available
 * @connector: connector we're probing
 * @adapter: i2c adapter to use for DDC
 *
 * Poke the given connector's i2c channel to grab EDID data if possible.
 *
 * Return edid data or NULL if we couldn't find any.
 */
struct edid *xenos_get_edid()
{
	int ret;
	struct edid *edid;

	edid = malloc(EDID_LENGTH * (MAX_EDID_EXT_NUM + 1));
	if (edid == NULL) {
		printf("Failed to allocate EDID\n");
		goto end;
	}

	/* Read first EDID block */
	ret = xenos_ddc_read_edid((unsigned char *)edid, EDID_LENGTH);
	if (ret != 0)
		goto clean_up;

	/* There are EDID extensions to be read */
	if (edid->extensions != 0) {
		int edid_ext_num = edid->extensions;

		if (edid_ext_num > MAX_EDID_EXT_NUM) {
			printf(
				 "The number of extension(%d) is "
				 "over max (%d), actually read number (%d)\n",
				 edid_ext_num, MAX_EDID_EXT_NUM,
				 MAX_EDID_EXT_NUM);
			/* Reset EDID extension number to be read */
			edid_ext_num = MAX_EDID_EXT_NUM;
		}
		/* Read EDID including extensions too */
		ret = xenos_ddc_read_edid((unsigned char *)edid, EDID_LENGTH * (edid_ext_num + 1));
		if (ret != 0)
			goto clean_up;

	}

	goto end;

clean_up:
	free(edid);
	edid = NULL;
end:
	return edid;

}

#define HDMI_IDENTIFIER 0x000C03
#define VENDOR_BLOCK    0x03
/**
 * drm_detect_hdmi_monitor - detect whether monitor is hdmi.
 * @edid: monitor EDID information
 *
 * Parse the CEA extension according to CEA-861-B.
 * Return true if HDMI, false if not or unknown.
 */
BOOL xenos_detect_hdmi_monitor(struct edid *edid)
{
	char *edid_ext = NULL;
	int i, hdmi_id, edid_ext_num;
	int start_offset, end_offset;
	BOOL is_hdmi = FALSE;

	/* No EDID or EDID extensions */
	if (edid == NULL || edid->extensions == 0)
		goto end;

	/* Chose real EDID extension number */
	edid_ext_num = edid->extensions > MAX_EDID_EXT_NUM ?
		       MAX_EDID_EXT_NUM : edid->extensions;

	/* Find CEA extension */
	for (i = 0; i < edid_ext_num; i++) {
		edid_ext = (char *)edid + EDID_LENGTH * (i + 1);
		/* This block is CEA extension */
		if (edid_ext[0] == 0x02)
			break;
	}

	if (i == edid_ext_num)
		goto end;

	/* Data block offset in CEA extension block */
	start_offset = 4;
	end_offset = edid_ext[2];

	/*
	 * Because HDMI identifier is in Vendor Specific Block,
	 * search it from all data blocks of CEA extension.
	 */
	for (i = start_offset; i < end_offset;
		/* Increased by data block len */
		i += ((edid_ext[i] & 0x1f) + 1)) {
		/* Find vendor specific block */
		if ((edid_ext[i] >> 5) == VENDOR_BLOCK) {
			hdmi_id = edid_ext[i + 1] | (edid_ext[i + 2] << 8) |
				  edid_ext[i + 3] << 16;
			/* Find HDMI identifier */
			if (hdmi_id == HDMI_IDENTIFIER)
				is_hdmi = TRUE;
			break;
		}
	}

end:
	return is_hdmi;
}
/* ---- libxenon drivers/xenos/xenos.c */


#define require(x, label) if (!(x)) { printf("%s:%d [%s]\n", __FILE__, __LINE__, #x); goto label; }

#define FB_BASE 0x1e000000

u32 xenos_id = 0; // 5841=slim, 5831=jasper, 5821=zephyr/falcon?, 5811=xenon?
int xenos_is_hdmi = 0, xenos_is_corona = 0;
static struct edid * xenos_edid = NULL;


void xenos_write32(int reg, uint32_t val)
{
	write32n(0xec800000 + reg, val);
//	printf("set reg %4x %08x, read %08x\n", reg, val, read32n(0x200ec800000 + reg));
}

uint32_t xenos_read32(int reg)
{
	return read32n(0xec800000 + reg);
}

static void xenos_ana_write(int addr, uint32_t reg)
{
	xenos_write32(0x7950, addr);
	xenos_read32(0x7950);
	xenos_write32(0x7954, reg);
	uint32_t cycle = 0;
	while (xenos_read32(0x7950) == addr && cycle < 1000) {
		if (!(cycle % 250)) printf(".");
		cycle++;
	}
	if (cycle == 1000)
		printf("\nxenos_ana_write - addr: 0x%X reg: 0x%X - FAILED!\n");
}

static int isCoronaOrWinchester()
{
	int type = xenon_get_console_type();
	if (type >= REV_CORONA)
		return 1;
	return 0;
}

static struct mode_s * xenos_current_mode = NULL;

void xenos_init_ana_new(uint32_t *mode_ana, int hdmi)
{
	uint32_t tmp;
	int i;
	
	require(!xenon_smc_ana_read(0xfe, &tmp), ana_error);
	
	require(!xenon_smc_ana_read(0xD9, &tmp), ana_error);
	tmp &= ~(1<<18);
	require(!xenon_smc_ana_write(0xD9, tmp), ana_error);

	xenon_smc_ana_write(0, 0);

	if (xenos_is_corona)
	{
		// pll stuff
		// all reads from the video_mode are 4 byte ints
		xenon_smc_ana_write(0xCD, 0x62);
 
		xenon_smc_ana_write(0xD0, mode_ana[0xD0]&~0x04000000);
 
		xenon_smc_ana_write(0xD1, mode_ana[0xD1]);

		u32 rd;
		uint32_t r9, r11, r4, r30;

		xenon_smc_ana_read(0xD2,&rd);
		r9 = rd & 0xFFFF0000;
		r11 = mode_ana[0xD2]& 0x0000FFFF;
		r4 = r11 | r9;
		xenon_smc_ana_write(0xD2, r4);
 
		xenon_smc_ana_write(0xCF, 0x854ACC0);
		udelay(1000);
		xenon_smc_ana_read(0xCD,&rd);
		xenon_smc_ana_write(0xCD, rd | 0x10);
		udelay(1000);
		xenon_smc_ana_read(0xCD,&rd);
		xenon_smc_ana_write(0xCD, rd & ~0x40);
		udelay(1000);
		xenon_smc_ana_write(0xD3, 0x1B0A659D);
		udelay(1000);
		xenon_smc_ana_write(0xD3, 0x1B02659D);
 
		xenon_smc_ana_read(0xCF,&rd);
 
		r30 = rd | 0x40000000;
		xenon_smc_ana_write(0xCF, r30);
		udelay(1000);
		xenon_smc_ana_write(0xCF, r30 & 0xBFFFFFFF);
		xenon_smc_ana_write(0xCF, r30 & 0xF7FFFFFF);
 
		if(mode_ana[0xD0]&0x04000000)
		{
			xenon_smc_ana_read(0xD0,&rd);
			xenon_smc_ana_write(0xD0, rd | 0x04000000);
		}

		// dac stuff
		xenon_smc_ana_write(0, 0);
		xenon_smc_ana_write(0xD7, 0xFF);
		xenon_smc_ana_write(0xF0, 0x291028E);
		xenon_smc_ana_write(0xF1, 0x28E0285);
		xenon_smc_ana_read(0xF0,&rd);
		xenon_smc_ana_write(0xF0, rd | 0x80000000);
		xenon_smc_ana_read(0xF0,&rd);
		xenon_smc_ana_write(0xF0, rd & 0x7FFFFFFF);
		xenon_smc_ana_read(0xD8,&rd);
		xenon_smc_ana_write(0xD8, rd | 0x60);
		xenon_smc_ana_read(0xD7,&rd);
		xenon_smc_ana_write(0xD7, rd | 0x80);
		udelay(1000);
		xenon_smc_ana_read(0xD8,&rd);
		xenon_smc_ana_write(0xD8, rd | 0x80);
		xenon_smc_ana_write(0xD8, 0x1F);
	}

	int addr_0[] = {0xD5, 0xD0, 0xD1, 0xD6, 0xD8, 0xD, 0xC};

	for (i = 1; i < 7; ++i)
	{
		require(!xenon_smc_ana_write(addr_0[i], mode_ana[addr_0[i]]), ana_error);
		if (addr_0[i] == 0xd6){
			udelay(1000);

			if (hdmi){
				xenon_smc_ana_write(0x000,0x00000181);
				udelay(5000);
				xenon_smc_ana_write(0x000,0x00000081);
			}
		}
	}
	
	require(!xenon_smc_ana_write(0, 0x60), ana_error);
	
	uint32_t old;
	xenos_write32(0x7938, (old = xenos_read32(0x7938)) & ~1);
	xenos_write32(0x7910, 1);
	xenos_write32(0x7900, 1);

	// fixed stuff

	int fixed_addr[] = {2, 0x20, 0x21, 0x22, 0x23, 0x24, 0x25, 0x6d, 0x6e, 0x6f, 0x70, 0x71, 0x72, 0x73, 0x74, 0x75, 0x76};
	int fixed_val[] = {0, 0x2540F38, 0xE600002, 0x2540409,2, 0x2540000, 0x3310002,0,0,0,0,0,0,0,0,0,0};
	
	for (i = 0; i < 0x11; ++i)
		xenos_ana_write(fixed_addr[i], fixed_val[i]);

	// levels stuff

	for (i = 0x26; i <= 0x34; ++i)
		xenos_ana_write(i, mode_ana[i]);

	for (i = 0x35; i <= 0x43; ++i)
		xenos_ana_write(i, mode_ana[i]);

	for (i = 0x44; i <= 0x52; ++i)
		xenos_ana_write(i, mode_ana[i]);
	
	for (i = 0x53; i <= 0x54; ++i)
		xenos_ana_write(i, mode_ana[i]);
	
	for (i = 0x55; i <= 0x57; ++i)
		xenos_ana_write(i, mode_ana[i]);

	// digital video stuff

	int addr_1[] = {3, 6, 7, 8, 0xc, 0xd, 0xe, 0xf, 0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17};

	for (i = 0; i < sizeof(addr_1)/sizeof(int); ++i)
		xenos_ana_write(addr_1[i], mode_ana[addr_1[i]]);

	xenos_write32(0x7938, old);

	xenon_smc_ana_write(0, mode_ana[0]);

	return;
	
ana_error:
	printf("error reading/writing ana\n");
}



void xenos_init_phase0(void)
{
	xenos_write32(0xe0, 0x10000000);
	xenos_write32(0xec, 0xffffffff);

	xenos_write32(0x1724, 0);
	int i;
	for (i = 0; i < 8; ++i)
	{
		int addr[] = {0x8000, 0x8c60, 0x8008, 0x8004, 0x800c, 0x8010, 0x8014, 0x880c, 0x8800, 0x8434, 0x8820, 0x8804, 0x8824, 0x8828, 0x882c, 0x8420, 0x841c, 0x841c, 0x8418, 0x8414, 0x8c78, 0x8c7c, 0x8c80};
		int j;
		for (j = 0; j < 23; ++j)
			xenos_write32(addr[j] + i * 0x1000, 0);
	}
}

void xenos_init_phase1(void)
{
	if (xenos_id>=0x5841){
		uint32_t v,v2;
		
		v = xenos_read32(0x0218) & 0xFE7FFFFF;
		xenos_write32(0x0218,v);
		xenos_read32(0x0218);

		v2 = 0xa058a34;

		xenos_write32(0x244,v2);

		v &= 0xFFFFF803;
		v |= 0x388;
		xenos_write32(0x0218,v);
		xenos_read32(0x0218);
		udelay(1000);

		v2 |= 1;
		xenos_write32(0x244,v2);
		xenos_read32(0x244);
		udelay(1000);

		v |= 0x1000000;
		xenos_write32(0x0218,v);
		xenos_read32(0x0218);

		xenos_write32(0x0218,xenos_read32(0x0218) & 0xFFFFFFFE);
	}else{
		uint32_t v;
		xenos_write32(0x0244, 0x20000000); //
		v = 0x200c0011;
		xenos_write32(0x0244, v);
		udelay(1000);
		v &=~ 0x20000000;
		xenos_write32(0x0244, v);
		udelay(1000);

		assert(xenos_read32(0x0244) == 0xc0011);

		xenos_write32(0x0218, 0);
	}

	xenos_write32(0x3c04, 0xe);
	xenos_write32(0x00f4, 4);
	
	if (xenos_id>=0x5841){
		xenos_write32(0x0204, 0x947FF386);
		xenos_write32(0x0208, 0x3FC7C2);
	}else{
		int gpu_clock = xenos_read32(0x0210);
		int mem_clock = xenos_read32(0x284);
		int edram_clock = xenos_read32(0x244);
		int fsb_clock = xenos_read32(0x248);
		assert(gpu_clock == 9);
		printf("GPU Clock at %d MHz\n", 50 * ((gpu_clock & 0xfff)+1) / (((gpu_clock >> 12) & 0x3f)+1));
		printf("MEM Clock at %d MHz\n", 50 * ((mem_clock & 0xfff)+1) / (((mem_clock >> 12) & 0x3f)+1));
		printf("EDRAM Clock at %d MHz\n", 100 * ((edram_clock & 0xfff)+1) / (((edram_clock >> 12) & 0x3f)+1));
		printf("FSB Clock at %d MHz\n", 100 * ((fsb_clock & 0xfff)+1) / (((fsb_clock >> 12) & 0x3f)+1));

		xenos_write32(0x0204, (xenos_id<0x5821)?0x4000300:0x4400380);
		xenos_write32(0x0208, 0x180002);
	}
	
	xenos_write32(0x01a8, 0);
	xenos_write32(0x0e6c, 0x0c0f0000);
	xenos_write32(0x3400, 0x40401);
	udelay(1000);
	xenos_write32(0x3400, 0x40400);
	xenos_write32(0x3300, 0x3a22);
	xenos_write32(0x340c, 0x1003f1f);
	xenos_write32(0x00f4, 0x1e);
	
	
	xenos_write32(0x2800, 0);
	xenos_write32(0x2804, 0x20000000);
	xenos_write32(0x2808, 0x20000000);
	xenos_write32(0x280c, 0);
	xenos_write32(0x2810, 0x20000000);
	xenos_write32(0x2814, 0);

	udelay(1000);	
	xenos_write32(0x6548, 0);
	
		// resetgui
		// initcp
		
	xenos_write32(0x04f0, (xenos_read32(0x04f0) &~ 0xf0000) | 0x40100);
}

static void xenos_ana_stop_display(void)
{
	uint32_t tmp;
	xenon_smc_ana_read(0, &tmp);
	tmp &= ~0x1e;
	xenon_smc_ana_write(0, tmp);
}

void xenos_ana_preinit(void)
{
	xenos_ana_stop_display();
	uint32_t v;
	xenos_write32(0x6028, v = (xenos_read32(0x6028) | 0x01000000));
	while (!(xenos_read32(0x281c) & 2));
	xenon_smc_ana_write(0, 0);
	xenon_smc_ana_write(0xd7, 0xff);
	xenos_write32(0x6028, v & ~0x301);
	xenos_write32(0x7900, 0);
	xenon_smc_ana_read(0xd9, &v);
	xenon_smc_ana_write(0xd9, v | 0x40000);
	xenon_smc_i2c_write(0x108,0x36);
}

void xenos_set_mode_f1(struct mode_s *mode)
{
	xenos_write32(D1CRTC_UPDATE_LOCK, 1);
	xenos_write32(DCP_LB_DATA_GAP_BETWEEN_CHUNK, 3);
	xenos_write32(D1CRTC_DOUBLE_BUFFER_CONTROL, 0);
	xenos_write32(D1CRTC_V_TOTAL, 0);

	int interlace_factor = mode->is_progressive ? 1 : 2;

	xenos_write32(D1CRTC_H_TOTAL, mode->total_width - 1);
	xenos_write32(D1CRTC_H_SYNC_B, mode->total_height - 1);
	xenos_write32(D1CRTC_H_BLANK_START_END, (mode->hsync_offset << 16) | (mode->real_active_width + mode->hsync_offset));
	xenos_write32(D1CRTC_H_SYNC_B_CNTL, (mode->vsync_offset << 16) | (mode->active_height * interlace_factor + mode->vsync_offset));
	xenos_write32(D1CRTC_H_SYNC_A, 0x100000);
	xenos_write32(0x6018, 0x60000);
	xenos_write32(D1CRTC_V_SYNC_B, mode->is_progressive ? 0 : 1);
	xenos_write32(D1CRTC_H_SYNC_A_CNTL, 0);
	xenos_write32(0x601c, 0);

	xenos_write32(D1CRTC_MVP_INBAND_CNTL_CAP, 0);
	xenos_write32(D1CRTC_MVP_INBAND_CNTL_INSERT, 0);
	xenos_write32(D1CRTC_MVP_FIFO_STATUS, 0);
	xenos_write32(D1CRTC_MVP_SLAVE_STATUS, 0);

	xenos_write32(D1CRTC_UPDATE_LOCK, 0);
}

void xenos_set_mode_f2(struct mode_s *mode)
{
	int interlace_factor = mode->is_progressive ? 1 : 2;

	xenos_write32(D1GRPH_UPDATE, 1);
	xenos_write32(D1GRPH_PITCH, mode->width); /* pitch */
	xenos_write32(D1GRPH_CONTROL, 2);
	xenos_write32(D1GRPH_LUT_SEL, 0); /* lut override */
	xenos_write32(D1GRPH_SURFACE_OFFSET_X, 0);
	xenos_write32(D1GRPH_SURFACE_OFFSET_Y, 0);
	xenos_write32(D1GRPH_X_START, 0);
	xenos_write32(D1GRPH_Y_START, 0);
	xenos_write32(D1GRPH_X_END, mode->width);
	xenos_write32(D1GRPH_Y_END, mode->active_height * interlace_factor);
	xenos_write32(D1GRPH_PRIMARY_SURFACE_ADDRESS, FB_BASE);
	xenos_write32(D1GRPH_PITCH, mode->width);
	xenos_write32(D1GRPH_ENABLE, 1);
	xenos_write32(D1GRPH_UPDATE, 0);

			/* scaler update */
	xenos_write32(AVIVO_D1SCL_UPDATE, 1);
	xenos_write32(AVIVO_D1SCL_SCALER_ENABLE , 0);
	xenos_write32(0x2840, FB_BASE);
	xenos_write32(0x2844, mode->width);
	xenos_write32(0x2848, 0x80000);

	xenos_write32(AVIVO_D1MODE_VIEWPORT_START , 0); /* viewport */
	xenos_write32(AVIVO_D1MODE_VIEWPORT_SIZE, (mode->width << 16) | (mode->active_height * interlace_factor));
	xenos_write32(0x65e8, (mode->width >> 2) - 1);
	xenos_write32(AVIVO_D1MODE_DATA_FORMAT, mode->is_progressive ? 0 : 1);
	xenos_write32(0x6550, 0xff);
	xenos_write32(0x6524, 0x300);
	xenos_write32(0x65d0, 0x100);
	xenos_write32(D1GRPH_FLIP_CONTROL, 1);

	xenos_write32(AVIVO_D1SCL_SCALER_TAP_CONTROL, 0x905);
	xenos_write32(AVIVO_D1MODE_VIEWPORT_SIZE, (mode->width << 16) | (mode->height * interlace_factor));
	xenos_write32(0x65e8, (mode->width / 4) - 1);
	xenos_write32(AVIVO_D1MODE_VIEWPORT_START, 0);
	xenos_write32(D1GRPH_X_START, 0);
	xenos_write32(D1GRPH_Y_START, 0);
	xenos_write32(D1GRPH_X_END, mode->width);
	xenos_write32(D1GRPH_Y_END, mode->height * interlace_factor);
	xenos_write32(D1CRTC_MVP_FIFO_STATUS, 0);
	xenos_write32(D1CRTC_MVP_SLAVE_STATUS, 0);
	xenos_write32(D1CRTC_MVP_INBAND_CNTL_CAP, 0);
	xenos_write32(D1CRTC_MVP_INBAND_CNTL_INSERT, 0);
	xenos_write32(0x65a0, 0);
	xenos_write32(0x65b4, 0x01000000);
	xenos_write32(0x65c4, 0x01000000);
	xenos_write32(0x65b0, 0);
	xenos_write32(0x65c0, 0x01000000);
	xenos_write32(0x65b8, 0x00060000);
	xenos_write32(0x65c8, 0x00040000);
	xenos_write32(0x65dc, 0);
	xenos_write32(AVIVO_D1SCL_UPDATE, 0);

	xenos_write32(DC_LUTA_CONTROL, 0);
	xenos_write32(DC_LUT_RW_INDEX, 0);
	xenos_write32(DC_LUT_RW_MODE, 0);
	xenos_write32(DC_LUT_WRITE_EN_MASK, 7);
	xenos_write32(DC_LUT_AUTOFILL, 1);
	while (!(xenos_read32(DC_LUT_AUTOFILL) & 2));
}

void xenos_set_mode(struct mode_s *mode)
{
	xenos_write32(0x7938, xenos_read32(0x7938) | 1);
	xenos_write32(0x06ac, 1);
	
	printf(" . ana disable\n");
	xenos_ana_preinit();
	xenos_write32(0x04a0, 0x100);
	printf(" . ana enable\n");
	xenos_init_ana_new(mode->ana,mode->hdmi);
	xenos_write32(0x7900, 1);

	printf(" . f1\n");
	xenos_set_mode_f1(mode);
	printf(" . f2\n");
	xenos_set_mode_f2(mode);

	xenos_write32(0x6028, 0x10001);
	
	if (!mode->composite_sync)
	{
		xenos_write32(D1CRTC_MVP_CONTROL1, 0x04010040);
		xenos_write32(D1CRTC_MVP_CONTROL2, 0);
		xenos_write32(D1CRTC_MVP_FIFO_CONTROL, 0x04010040);
	} else
	{
		xenos_write32(D1CRTC_MVP_CONTROL1, 0x20000200);
		xenos_write32(D1CRTC_MVP_CONTROL2, 0x20010200);
		xenos_write32(D1CRTC_MVP_FIFO_CONTROL, 0x20010200);
	}
	xenos_write32(0x793c, 0);
	xenos_write32(0x7938, 0x700);


	xenos_write32(AVIVO_D1CRTC_V_BLANK_START_END, 0x04010040);
	xenos_write32(D1CRTC_MVP_INBAND_CNTL_INSERT_TIMER, 0x00010002);
	xenos_write32(D1CRTC_MVP_BLACK_KEYER, 0xec02414a);

	xenos_write32(D1CRTC_TRIGA_CNTL, 0x000000ec);
	xenos_write32(D1CRTC_TRIGA_MANUAL_TRIG, 0x014a00ec);
	xenos_write32(D1CRTC_TRIGB_CNTL, 0x00d4014a);
	xenos_write32(D1GRPH_PRIMARY_SURFACE_ADDRESS, FB_BASE);


	if (!mode->rgb)
	{
		xenos_write32(D1GRPH_COLOR_MATRIX_TRANSFORMATION_CNTL, 0x00000001);
		xenos_write32(D1COLOR_MATRIX_COEF_1_1, 0x00702000);
		xenos_write32(D1COLOR_MATRIX_COEF_1_2, 0x87a26000);
		xenos_write32(D1COLOR_MATRIX_COEF_1_3, 0x87ede000);
		xenos_write32(D1COLOR_MATRIX_COEF_1_4, 0x02008000);
		xenos_write32(D1COLOR_MATRIX_COEF_2_1, 0x00418000);
		xenos_write32(D1COLOR_MATRIX_COEF_2_2, 0x0080a000);
		xenos_write32(D1COLOR_MATRIX_COEF_2_3, 0x00192000);
		xenos_write32(D1COLOR_MATRIX_COEF_2_4, 0x00408000);
		xenos_write32(D1COLOR_MATRIX_COEF_3_1, 0x87da4000);
		xenos_write32(D1COLOR_MATRIX_COEF_3_2, 0x87b5e000);
		xenos_write32(D1COLOR_MATRIX_COEF_3_3, 0x00702000);
		xenos_write32(D1COLOR_MATRIX_COEF_3_4, 0x02008000);
		xenos_write32(0x63b4, 0x00000000);
	} else
	{
		xenos_write32(D1GRPH_COLOR_MATRIX_TRANSFORMATION_CNTL, 0x00000001);
		xenos_write32(D1COLOR_MATRIX_COEF_1_1, 0x00db4000);
		xenos_write32(D1COLOR_MATRIX_COEF_1_2, 0x00000000);
		xenos_write32(D1COLOR_MATRIX_COEF_1_3, 0x00000000);
		xenos_write32(D1COLOR_MATRIX_COEF_1_4, 0x00408000);
		xenos_write32(D1COLOR_MATRIX_COEF_2_1, 0x00000000);
		xenos_write32(D1COLOR_MATRIX_COEF_2_2, 0x00db4000);
		xenos_write32(D1COLOR_MATRIX_COEF_2_3, 0x00000000);
		xenos_write32(D1COLOR_MATRIX_COEF_2_4, 0x00408000);
		xenos_write32(D1COLOR_MATRIX_COEF_3_1, 0x00000000);
		xenos_write32(D1COLOR_MATRIX_COEF_3_2, 0x00000000);
		xenos_write32(D1COLOR_MATRIX_COEF_3_3, 0x00db4000);
		xenos_write32(D1COLOR_MATRIX_COEF_3_4, 0x00408000);
		xenos_write32(0x63b4, 0x00000000);
	}

	if (mode->hdmi) xenon_smc_ana_write(0,0x2c1);
	
	xenos_current_mode = mode;
}

int xenos_get_sd_video_mode()
{
	switch (xenon_config_get_avregion())
	{
	case AVREGION_NTSCJ:
	case AVREGION_NTSCM:
		return VIDEO_MODE_NTSC;
	case AVREGION_PAL50:
		return VIDEO_MODE_PAL50;
	case AVREGION_PAL60:
	default:
		return VIDEO_MODE_PAL60;
	}
}

static const char *av_pack_names[] = {
	"Component (TV)",
	"SCART / RGB",
	"S-Video",
	"Component (HD)",
	"Audio Adapter",
	"Composite",
	"VGA",
	"None"
};

void xenos_autoset_mode(void)
{
	int mode;
	int avpack = xenon_smc_read_avpack();
	int dve = xenon_get_DVE();
	printf("AV pack raw data: 0x%02x\n", avpack);

	// split the multi-out connector type bits and the HDMI enable bit
	// bits 2-4 (inclusive) are hooked up to the AV multi out connector pins
	// bit 6 is hooked up to SMC_HDMI_HPD (thx wurthless-elektroniks!)
	// (and is hooked up weirdly on xenon/ANA so don't check it there)
	int multiout = xenon_avpack_type(avpack);
	int is_hdmi = dve >= 0x11 && xenon_avpack_is_hdmi(avpack);
	if (is_hdmi)
		printf("Connected: HDMI + %s\n", av_pack_names[multiout]);
	else
		printf("Connected: %s\n", av_pack_names[multiout]);

	// set mode to SD as a fallback, most adapters use this
	mode = xenos_get_sd_video_mode();

	if (is_hdmi) {
		mode = VIDEO_MODE_HDMI_720P;
	} else if (multiout == AV_COMPONENT_HD) {
		mode = VIDEO_MODE_YUV_720P;
	} else if (multiout == AV_VGA) {
		mode = VIDEO_MODE_VGA_1024x768;
	}

	if (xenos_is_corona)
		xenos_set_mode(&xenos_modes_corona[mode]);
	else
		xenos_set_mode(&xenos_modes[mode]);
}

void xenos_init(int videoMode)
{
	xenos_id = xenon_get_XenosID();
	printf("Xenos GPU ID=%04x\n", (unsigned int)xenos_id);

	xenos_is_corona = isCoronaOrWinchester();
	if (xenos_is_corona)
		printf("Detected Corona motherboard!\n");

	xenos_init_phase0();
	xenos_init_phase1();
	
	xenon_gpio_set(0, 0x2300);
	xenon_gpio_set_oe(0, 0x2300);

	if (videoMode <= VIDEO_MODE_AUTO || videoMode >= VIDEO_MODE_COUNT){
		xenon_config_init();
		xenos_autoset_mode();
	}
	else if (xenos_is_corona)
		xenos_set_mode(&xenos_modes_corona[videoMode]);
	else
		xenos_set_mode(&xenos_modes[videoMode]);

	xenon_smc_ana_write(0xdf, 0);
	xenos_write32(AVIVO_D1MODE_DESKTOP_HEIGHT, 0x00000300);
	
	if (xenos_current_mode->hdmi){
		xenos_edid=xenos_get_edid();
		xenos_is_hdmi=xenos_detect_hdmi_monitor(xenos_edid);
		if(xenos_is_hdmi) printf("Detected HDMI monitor!\n");
	}

	printf("Video Mode: %s\n", xenos_current_mode->name);
}

int xenos_is_overscan()
{
	if(xenos_current_mode)
		return xenos_current_mode->overscan;
	else{
		printf("Xenos not initialized\n");
		exit(-1);
	}
}

int xenos_is_initialized()
{
	return xenos_current_mode != NULL;
}

/* LIBXENON-END */

/* ---- V1.11.0: the 1080's survey (include/xenos_init.h). Read only. */
const u8 xo_survey_ana_places[XO_SURVEY_ANA] = {
    0x00, 0x02, 0x03, 0x06, 0x07, 0x08, 0x0c, 0x0d, 0x0e, 0x0f, 0x10, 0x11, 0x12, 0x13, 0x14, 0x15,
    0x16, 0x17, 0x20, 0x21, 0x22, 0x23, 0x24, 0x25, 0x26, 0x27, 0x28, 0x29, 0x2a, 0x2b, 0x2c, 0x2d,
    0x2e, 0x2f, 0x30, 0x31, 0x32, 0x33, 0x34, 0x35, 0x36, 0x37, 0x38, 0x39, 0x3a, 0x3b, 0x3c, 0x3d,
    0x3e, 0x3f, 0x40, 0x41, 0x42, 0x43, 0x44, 0x45, 0x46, 0x47, 0x48, 0x49, 0x4a, 0x4b, 0x4c, 0x4d,
    0x4e, 0x4f, 0x50, 0x51, 0x52, 0x53, 0x54, 0x55, 0x56, 0x57, 0x6d, 0x6e, 0x6f, 0x70, 0x71, 0x72,
    0x73, 0x74, 0x75, 0x76, 0xcd, 0xcf, 0xd0, 0xd1, 0xd2, 0xd3, 0xd5, 0xd6, 0xd7, 0xd8, 0xd9, 0xf0,
    0xf1, 0xfe,
};
const unsigned short xo_survey_gpu_places[XO_SURVEY_GPU] = {
    0x04a0, 0x06ac, 0x2840, 0x2844, 0x2848, 0x6000, 0x6004, 0x6008, 0x600c, 0x6010, 0x6014, 0x6018,
    0x601c, 0x6020, 0x6024, 0x6028, 0x6030, 0x6038, 0x603c, 0x6040, 0x6044, 0x6048, 0x604c, 0x6050,
    0x6054, 0x6058, 0x6060, 0x6064, 0x6068, 0x60e8, 0x60ec, 0x6100, 0x6104, 0x6108, 0x6110, 0x6120,
    0x6124, 0x6128, 0x612c, 0x6130, 0x6134, 0x6138, 0x6144, 0x6148, 0x6380, 0x6384, 0x6388, 0x638c,
    0x6390, 0x6394, 0x6398, 0x639c, 0x63a0, 0x63a4, 0x63a8, 0x63ac, 0x63b0, 0x63b4, 0x6484, 0x6488,
    0x649c, 0x64a0, 0x64c0, 0x6524, 0x6528, 0x6550, 0x6580, 0x6584, 0x6590, 0x6594, 0x65a0, 0x65b0,
    0x65b4, 0x65b8, 0x65c0, 0x65c4, 0x65c8, 0x65cc, 0x65d0, 0x65dc, 0x65e8, 0x6cbc, 0x7900, 0x7938,
    0x793c,
};

u32 xo_survey_sum(const struct xo_survey *s) {
    const u32 *w = &s->ana_failed;
    u32 count = (u32)(sizeof(*s) / 4u) - 2u, sum = 0x1080u;
    for (u32 i = 0; i < count; ++i) sum = (sum << 5 | sum >> 27) ^ w[i];
    return sum;
}

void xo_xenos_survey(struct xo_survey *out, const u32 *entry) {
    layer_start(0);
    xo_smc_bridge_gate(1);
    out->ana_failed = 0;
    for (u32 i = 0; i < XO_SURVEY_ANA; ++i) {
        uint32_t value = 0;
        if (xenon_smc_ana_read(xo_survey_ana_places[i], &value)) {
            out->ana_failed++;
            value = 0xffffffffu;
        }
        out->ana[i] = value;
    }
    xo_smc_bridge_gate(0);
    for (u32 i = 0; i < XO_SURVEY_GPU; ++i) out->gpu[i] = xenos_read32(xo_survey_gpu_places[i]);
    for (u32 i = 0; i < 10u; ++i) out->entry[i] = entry ? entry[i] : 0u;
    out->magic = XO_SURVEY_MAGIC;
    out->sum = xo_survey_sum(out);
}

/* ---- The trial (M111) */

u32 xo_xenos_trial(u32 pvr, struct xo_xenos_report *out) {
    u32 code;
    layer_start(pvr);
    xo_smc_bridge_gate(1);
    /* 1. What libxenon will ask first: the cable, the ANA chip's version,
     * the bridge. Nothing is written yet. */
    int avpack = xenon_smc_read_avpack();
    unsigned int dve = xenon_get_DVE();
    unsigned int bridge = xenon_get_PCIBridgeRevisionID();
    int multiout = xenon_avpack_type(avpack);
    int hdmi = dve >= 0x11 && xenon_avpack_is_hdmi(avpack);
    if (xs.refused) {
        code = XO_XENOS_NO_ANSWER;
    } else if (!hdmi && multiout != AV_COMPONENT_HD && multiout != AV_VGA) {
        code = XO_XENOS_SD;                     /* Its mode would come from the flash's settings. */
    } else if (pvr > 0x710500u && bridge >= 0x70u && (pvr > 0x710800u || dve >= 0x20u)) {
        code = XO_XENOS_FLASH;                  /* Its board kind would be read from the flash's controller. */
    } else {
        /* 2. libxenon's own set-up, as XeLL does it at power-on. */
        xenos_current_mode = 0;
        xenos_init(VIDEO_MODE_AUTO);
        code = !xenos_is_initialized() ? XO_XENOS_FAILED
               : xs.refused || xs.stuck || xs.failed || xs.flash ? XO_XENOS_TROUBLE : XO_XENOS_OK;
    }
    xo_smc_bridge_gate(0);
    if (out) {
        out->code = code;
        out->avpack = (u32)avpack & 0xffu;
        out->dve = dve;
        out->bridge = bridge;
        out->writes = xs.writes;
        out->messages = xs.messages;
        out->refused = xs.refused;
        out->stuck = xs.stuck;
        out->failed = xs.failed;
        out->flash = xs.flash;
        out->width = xenos_current_mode ? (u32)xenos_current_mode->width : 0u;
        out->height = xenos_current_mode ? (u32)xenos_current_mode->height : 0u;
        out->mode = xenos_current_mode ? xenos_current_mode->name : 0;
    }
    return code;
}

/* ---- M116 (the user's decision, 4 December 2026, "Oui, écris M116"): the
 * sound of the HDMI, as libxenon's xenon_sound_init (drivers/xenon_sound/
 * sound.c) switches it on: if the monitor is HDMI (its EDID, read as
 * xenos_init reads it), eleven I2C writes to the HDMI chip, then the
 * controller's message 8D 01 01. Not its three general outputs (the
 * analogue sound's reset): two of them do not read back (M113), and
 * libxenon changes them by reading them first. A trial, by a button, and
 * since M119 once at power-on (kernel/main.c, hdmi_prepare); for an HDMI
 * cable only. */
static const struct {
    unsigned short reg;
    unsigned char value;
} hdmi_sound[11] = {
    {0x0214, 0x11}, {0x0202, 0x03}, {0x0203, 0x00}, {0x0204, 0x18}, {0x0205, 0x00}, {0x021d, 0x40},
    {0x0221, 0x02}, {0x0222, 0x2b}, {0x022f, 0x01}, {0x023e, 0x3f}, {0x02df, 0x10},
};

/* V1.57.0 (the journal of 12 December 2026: the 1080p at power-on held the console 6.3 s, 3.7 s of them reading
 * the screen's EDID again, a byte at a time through the system controller, for the HDMI sound prepared after it;
 * already read once at power-on for the same sound): the last good one this sound read is kept, and handed again
 * instead of a new reading while the kernel allows it (xo_xenos_edid_again, around the power-on's 1080p only).
 * Fewer messages, none new; libxenon's text unchanged. The small loader reads as before (8dbc7e5a). */
#ifndef XO_IN_LOADER
static u8 edid_kept[128u * 5u];
static u32 edid_kept_bytes, edid_again, edid_given_again;
void xo_xenos_edid_again(u32 on) { edid_again = on; }
u32 xo_xenos_edid_given_again(void) { return edid_given_again; }

/* V1.62.0 (lot 6, the user's "il reste ça à faire" of 15 December 2026; the journal: 3 103 messages, 3.7 s at
 * every power-on). libxenon's xenos_get_edid reads the screen's EDID twice over: its first block (128 bytes),
 * then everything again from byte 0 once it knows how many blocks follow. Here, for the HDMI sound, one pass:
 * the first block, checked as libxenon checks it (edid_is_valid), then its extensions' bytes only, in the same
 * session. These are the very messages of libxenon's second pass (ddc_init, then ddc_read_byte for each byte in
 * its order), none new, a third fewer. Four passes at most when the first block is wrong, and none after a byte
 * that did not come, as libxenon (xenos_ddc_read_edid).
 *
 * And a budget: libxenon waits for each byte without an end ("wait for end"); a television that keeps the line
 * busy held it until the layer's 20 000th message, 40 s and more. A byte takes 8 messages on the journal; one
 * that takes more than EDID_BYTE_MOST ends the reading: no EDID this time (asked again later, below). The DDC's
 * lock, whose release the stop refused with the rest, is released then with libxenon's own message. */
#define EDID_BYTE_MOST 100u
static u32 edid_passes, edid_cut;

static u32 edid_byte(u32 at, u8 *to) {
    messages_stop = xs.messages + EDID_BYTE_MOST;
    u32 failed = ddc_read_byte((int)at, to) != 0;
    u32 cut = failed && xs.messages >= messages_stop;
    messages_stop = 0;
    if (cut) {
        edid_cut = 1;
        xenon_smc_i2c_ddc_lock(0);
    }
    return failed;
}

static struct edid *edid_one_pass(void) {
    u8 *room = malloc(EDID_LENGTH * (MAX_EDID_EXT_NUM + 1));
    edid_passes = edid_cut = 0;
    if (!room) return 0;
    for (u32 pass = 0; pass < 4u; ++pass) {
        u32 bytes = EDID_LENGTH, at = 0, wrong = 0;
        edid_passes++;
        if (ddc_init()) break;
        for (; at < bytes && !wrong; ++at) {
            if (edid_byte(at, room + at)) break;
            if (at + 1u == EDID_LENGTH) {       /* The first block whole: checked, then how many follow. */
                u32 extensions = room[126];
                if (!edid_is_valid((struct edid *)room)) wrong = 1;
                else bytes = (1u + (extensions > MAX_EDID_EXT_NUM ? MAX_EDID_EXT_NUM : extensions)) * EDID_LENGTH;
            }
        }
        if (!wrong && at == bytes) return (struct edid *)room;
        if (!wrong) break;                      /* A byte did not come. */
    }
    free(room);
    return 0;
}

void xo_xenos_edid_cost(u32 *passes, u32 *cut) {
    if (passes) *passes = edid_passes;
    if (cut) *cut = edid_cut;
}

static struct edid *sound_edid(void) {
    if (edid_again && edid_kept_bytes) {
        struct edid *again = malloc(edid_kept_bytes);
        if (again) {
            memcpy(again, edid_kept, edid_kept_bytes);
            edid_given_again++;
            return again;
        }
    }
    struct edid *edid = edid_one_pass();        /* V1.62.0: was xenos_get_edid(). */
    if (edid) {                                 /* Kept, its blocks only. */
        u32 extensions = ((const u8 *)edid)[126];
        edid_kept_bytes = (1u + (extensions > MAX_EDID_EXT_NUM ? MAX_EDID_EXT_NUM : extensions)) * EDID_LENGTH;
        memcpy(edid_kept, edid, edid_kept_bytes);
    }
    return edid;
}
#else
#define sound_edid xenos_get_edid
#endif

#ifndef XO_IN_LOADER
/* V1.62.0 (lot 6): an HDMI cable, and no EDID came (a television or an amplifier switched on after the console):
 * the HDMI chip was not set, and stayed so for the whole session. While that lasts (xo_hdmi_sound_blind), the
 * kernel asks now and then for the EDID's first two bytes (00 FF) with libxenon's own messages (ddc_init, then
 * ddc_read_byte twice: 27 messages), and prepares the sound again once they come (kernel/main.c, hdmi_late). */
static u32 sound_blind;
u32 xo_hdmi_sound_blind(void) { return sound_blind; }

u32 xo_hdmi_screen_probe(void) {
    u8 head[2] = {0xaau, 0xaau};
    u32 there = 0;
    if (!sound_blind) return 0;                 /* An EDID is held: never asked over it. */
    layer_start(0);
    xo_smc_bridge_gate(1);
    edid_cut = 0;
    if (!ddc_init() && !edid_byte(0, &head[0]) && !edid_byte(1, &head[1])) there = head[0] == 0x00u && head[1] == 0xffu;
    xo_smc_bridge_gate(0);
    return there;
}
#endif

u32 xo_hdmi_sound_trial(struct xo_hdmi_sound_report *out) {
    u32 code, monitor = 0, written = 0, failed = 0;
    layer_start(0);
#ifndef XO_IN_LOADER
    sound_blind = 0;
#endif
    xo_smc_bridge_gate(1);
    int avpack = xenon_smc_read_avpack();
    unsigned int dve = xenon_get_DVE();
    int cable = dve >= 0x11 && xenon_avpack_is_hdmi(avpack);
    if (xs.refused) {
        code = XO_HDMI_SOUND_NO_ANSWER;
    } else if (!cable) {
        code = XO_HDMI_SOUND_NOT_HDMI;          /* Nothing written: not this trial's cable. */
    } else {
        monitor = xenos_detect_hdmi_monitor(sound_edid()) ? 1u : 0u;     /* V1.57.0: sound_edid. */
#ifndef XO_IN_LOADER
        sound_blind = !edid_taken;              /* V1.62.0: the room is empty: no EDID came. */
#endif
        if (monitor) {
            for (u32 i = 0; i < 11u; ++i) {
                written++;
                if (xenon_smc_i2c_write(hdmi_sound[i].reg, hdmi_sound[i].value)) failed++;
            }
        }
        u32 refused = xo_smc_sound_on();
        code = refused ? XO_HDMI_SOUND_NO_ANSWER : !monitor ? XO_HDMI_SOUND_DVI
               : failed || xs.refused || xs.stuck ? XO_HDMI_SOUND_TROUBLE : XO_HDMI_SOUND_OK;
    }
    xo_smc_bridge_gate(0);                     /* Closed again (M116). */
    if (out) {
        out->code = code;
        out->avpack = (u32)avpack & 0xffu;
        out->dve = dve;
        out->monitor = monitor;
        out->written = written;
        out->failed = failed;
        out->messages = xs.messages;
    }
    return code;
}

#ifndef XO_IN_LOADER
/* V1.10.0: the EDID libxenon read last (xenos_get_edid: at power-on for
 * the HDMI sound, or by the screen's trial), still in its room and kept
 * there (libxenon never frees it); 0 when there is none. Read only. */
const u8 *xo_xenos_edid(u32 *bytes) {
    if (bytes) *bytes = edid_taken ? (u32)sizeof(edid_room) : 0u;
    return edid_taken ? edid_room : 0;
}
#endif

#ifndef XO_IN_LOADER
/* ---- V1.12.0 (the user's decision of 6 December 2026, "Oui, écris
 * l'essai"): the screen in 1080p as this console's dashboard sets it. The
 * source is the 1080's survey of V1.11.0 (journal of 6 December 2026, 1 h 24,
 * a Trinity on HDMI, the dashboard in 1080p): 2200x1125 in all, 1920x1080
 * shown, progressive; the picture still 1280x720 (the very image the kernel
 * draws today) enlarged by the chip's scaler. Done libxenon's own way, its
 * text unchanged above: xenos_init's steps with xenos_set_mode given a mode
 * built from those numbers and libxenon's HDMI 720p ANA table, six values
 * of which the dashboard has otherwise (hd_ana); then the registers
 * libxenon's mode leaves otherwise than the dashboard, given the
 * dashboard's values (hd_gpu), its surface address and colours aside (the
 * kernel's). Refused on another board or cable: the numbers are this
 * board's. A trial: kernel/main.c keeps it only if the user says so within
 * 15 s, otherwise libxenon's 720p comes back (xo_xenos_trial). */
static uint32_t ana_hdmi_1080p[256];
static const struct { unsigned char reg; uint32_t value; } hd_ana[] = {
    {0x12, 0xf852d750}, {0x13, 0x60780898}, {0x14, 0x0006d02d}, {0x15, 0x52020465}, {0xd0, 0x000559d5}, {0xd1, 0x000259d5},
};
static const struct { unsigned short reg; uint32_t value; } hd_gpu[] = {
    /* The timing's other registers, as the dashboard has them (libxenon's are its 720p constants). */
    {0x6024, 0x09826099}, {0x6038, 0x00000000}, {0x603c, 0x04010040}, {0x6054, 0x00020002},
    {0x6058, 0x907f73a1}, {0x6060, 0x00000090}, {0x6064, 0x03a20090}, {0x6068, 0x007503a2},
    /* The scaler: the 1280x720 picture enlarged to 1920x1080 (2/3 each way). */
    {0x6524, 0x00000000}, {0x6590, 0x00000001}, {0x6594, 0x00000504}, {0x65b4, 0x00aaaaa0},
    {0x65b8, 0x0003d600}, {0x65c4, 0x00aaaaa0}, {0x65c8, 0x00035600}, {0x65d0, 0x00000000},
};
static struct mode_s mode_1080p;

static void hd_mode(void) {
    for (u32 i = 0; i < 256u; ++i) ana_hdmi_1080p[i] = ana_hdmi_720p[i];
    for (u32 i = 0; i < sizeof(hd_ana) / sizeof(hd_ana[0]); ++i) ana_hdmi_1080p[hd_ana[i].reg] = hd_ana[i].value;
    mode_1080p.name = "HDMI 1080p (dashboard)";
    mode_1080p.ana = ana_hdmi_1080p;
    mode_1080p.height = 720;
    mode_1080p.total_height = 1125;
    mode_1080p.active_height = 1080;
    mode_1080p.width = 1280;
    mode_1080p.total_width = 2200;
    mode_1080p.real_active_width = 1920;
    mode_1080p.hsync_offset = 191;
    mode_1080p.vsync_offset = 41;
    mode_1080p.composite_sync = 0;
    mode_1080p.is_progressive = 1;
    mode_1080p.rgb = 1;
    mode_1080p.hdmi = 1;
    mode_1080p.overscan = 0;
}

u32 xo_xenos_hd(u32 pvr, struct xo_xenos_report *out) {
    u32 code;
    layer_start(pvr);
    xo_smc_bridge_gate(1);
    int avpack = xenon_smc_read_avpack();
    unsigned int dve = xenon_get_DVE();
    unsigned int bridge = xenon_get_PCIBridgeRevisionID();
    int hdmi = dve >= 0x11 && xenon_avpack_is_hdmi(avpack);
    xenos_id = xenon_get_XenosID();
    if (xs.refused) {
        code = XO_XENOS_NO_ANSWER;
    } else if (!hdmi || xenos_id != 0x5841 || isCoronaOrWinchester()) {
        code = XO_XENOS_NOT_THIS;               /* Not the board and cable the numbers come from. */
    } else {
        /* xenos_init's steps (libxenon), the mode given instead of looked for. */
        hd_mode();
        xenos_is_corona = 0;
        xenos_init_phase0();
        xenos_init_phase1();
        xenon_gpio_set(0, 0x2300);
        xenon_gpio_set_oe(0, 0x2300);
        xenos_current_mode = 0;
        xenos_set_mode(&mode_1080p);
        xenon_smc_ana_write(0xdf, 0);
        xenos_write32(AVIVO_D1MODE_DESKTOP_HEIGHT, 0x00000300);
        /* What the dashboard has otherwise, under the scaler's and the timing's locks. */
        xenos_write32(D1CRTC_UPDATE_LOCK, 1);
        xenos_write32(AVIVO_D1SCL_UPDATE, 1);
        for (u32 i = 0; i < sizeof(hd_gpu) / sizeof(hd_gpu[0]); ++i)
            if (hd_gpu[i].reg) xenos_write32(hd_gpu[i].reg, hd_gpu[i].value);
        xenos_write32(AVIVO_D1SCL_UPDATE, 0);
        xenos_write32(D1CRTC_UPDATE_LOCK, 0);
        code = !xenos_is_initialized() ? XO_XENOS_FAILED
               : xs.refused || xs.stuck || xs.failed ? XO_XENOS_TROUBLE : XO_XENOS_OK;
    }
    xo_smc_bridge_gate(0);
    if (out) {
        out->code = code;
        out->avpack = (u32)avpack & 0xffu;
        out->dve = dve;
        out->bridge = bridge;
        out->writes = xs.writes;
        out->messages = xs.messages;
        out->refused = xs.refused;
        out->stuck = xs.stuck;
        out->failed = xs.failed;
        out->flash = xs.flash;
        out->width = code == XO_XENOS_OK || code == XO_XENOS_TROUBLE ? 1920u : 0u;
        out->height = code == XO_XENOS_OK || code == XO_XENOS_TROUBLE ? 1080u : 0u;
        out->mode = code == XO_XENOS_OK || code == XO_XENOS_TROUBLE ? mode_1080p.name : 0;
    }
    return code;
}
#endif

/* SPDX-License-Identifier: Apache-2.0 */
/* FOTA's checks before writing anything (fota.c). No kernel calls: unit-tested. */
#ifndef FOTA_IMAGE_H_
#define FOTA_IMAGE_H_

#include <stdint.h>

#define FOTA_IMG_MAGIC   0x96f3b83dU
#define FOTA_IMG_HDR_LEN 24 /* magic .. version major/minor/revision */

/* major.minor.revision as one comparable number. */
#define FOTA_VERSION(major, minor, rev) \
	(((uint32_t)(major) << 24) | ((uint32_t)(minor) << 16) | (uint16_t)(rev))

/*
 * MCUboot image header: magic (u32), load address (u32), header size (u16),
 * TLV size (u16), image size (u32), flags (u32), version: major (u8),
 * minor (u8), revision (u16), little endian. Puts the image's version in
 * *ver. 0, -EINVAL (not an MCUboot image) or -EPERM (older than `running`).
 * MCUboot refuses older images anyway; this fails fast, without a reboot.
 */
int fota_check_header(const uint8_t h[FOTA_IMG_HDR_LEN], uint32_t running, uint32_t *ver);

/* http://host[:port]/path → parts, in place (`u` needs one spare byte at the
 * end: the path keeps its '/'). Port "80" and path "/" when absent. 0 or -EINVAL. */
int fota_parse_url(char *u, char **host, char **port, char **path);

#endif

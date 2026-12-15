/* SPDX-License-Identifier: Apache-2.0 */
/* FOTA's checks before writing anything (see fota_image.h). */
#include <errno.h>
#include <string.h>
#include <zephyr/sys/byteorder.h>

#include "fota_image.h"

int fota_check_header(const uint8_t h[FOTA_IMG_HDR_LEN], uint32_t running, uint32_t *ver)
{
	if (sys_get_le32(h) != FOTA_IMG_MAGIC) {
		return -EINVAL;
	}
	*ver = FOTA_VERSION(h[20], h[21], sys_get_le16(&h[22]));
	return *ver < running ? -EPERM : 0;
}

int fota_parse_url(char *u, char **host, char **port, char **path)
{
	static char slash[] = "/";

	if (strncmp(u, "http://", 7)) {
		return -EINVAL; /* https: not supported, see README */
	}
	*host = u + 7;
	*path = strchr(*host, '/');
	if (*path) {
		/* Split host from path, keeping a leading '/' for the request. */
		memmove(*path + 1, *path, strlen(*path) + 1);
		**path = '\0';
		(*path)++;
	} else {
		*path = slash;
	}
	*port = strchr(*host, ':');
	if (*port) {
		*(*port)++ = '\0';
	} else {
		*port = "80";
	}
	return **host ? 0 : -EINVAL;
}

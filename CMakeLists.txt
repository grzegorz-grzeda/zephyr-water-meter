# SPDX-License-Identifier: Apache-2.0
cmake_minimum_required(VERSION 3.20.0)
find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(zephyr_water_meter)

target_sources(app PRIVATE
	src/main.c
	src/config.c
	src/meter.c
	src/counter.c
	src/fixed.c
	src/wifi.c
	src/mqtt_ha.c
	src/diag.c
	src/button.c
	src/health.c
	src/fota.c
	src/fota_image.c
	src/provision.c
	src/web.c
	src/form.c
	src/clock.c
	src/tz.c
	src/smp_hooks.c
)

# HTTP server resources live in an iterable section per service.
zephyr_linker_sources(SECTIONS sections-rom.ld)
zephyr_linker_section(NAME http_resource_desc_wmeter_http
	KVMA RAM_REGION GROUP RODATA_REGION)

# SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
# SPDX-License-Identifier: GPL-3.0-or-later
idf_component_register(
	SRCS
		"main.c"
		"entry.c"
		"font/font8x8.c"
	PRIV_REQUIRES
		esp_app_format
		esp_timer
		fatfs
		nvs_flash
		badge-bsp
		engine
		softgl
		tpk_badge_hid
		tpk_display
		tpk_audio
		tpk_sdlog
		tpk_crashlog
		tpk_profiler
	INCLUDE_DIRS
		"."
)
# The engine's exit() goes back to the launcher (main.c, __wrap_exit).
target_link_libraries(${COMPONENT_LIB} INTERFACE "-Wl,--wrap=exit")
# Our own entry point drops stale flash cache lines left by the AppFS
# bootloader, then calls call_start_cpu0 (entry.c).
target_link_libraries(${COMPONENT_LIB} INTERFACE "-Wl,-e,ef_call_start_cpu0" "-Wl,-u,ef_call_start_cpu0")
if(EF_RELEASE)
	target_compile_definitions(${COMPONENT_LIB} PRIVATE EF_RELEASE=1)
endif()

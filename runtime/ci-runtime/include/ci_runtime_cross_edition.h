#ifndef ALVM_CI_RUNTIME_CROSS_EDITION_H
#define ALVM_CI_RUNTIME_CROSS_EDITION_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Analyze a canonical ALRM .room v10 buffer for a target edition.
 * target must be the NUL-terminated string "browser" or "native".
 * The returned JSON string is owned by the runtime and must be released with
 * ci_runtime_plugin_free_string.
 */
char *ci_runtime_analyze_cross_edition_room_json(
    const uint8_t *room_bytes,
    size_t room_length,
    const char *target
);

void ci_runtime_plugin_free_string(char *value);

#ifdef __cplusplus
}
#endif

#endif

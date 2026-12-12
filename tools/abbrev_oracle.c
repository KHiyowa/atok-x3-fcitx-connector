#define _GNU_SOURCE
#include "dicset_profile.h"
#include "../src/ipc/dicset_profile.c"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *digits[] = {
    "０", "１", "２", "３", "４", "５", "６", "７", "８", "９"
};

static const char *failure_name[] = {
    "OK", "FIELDCOUNT", "FLAG", "TYPE", "BASENAME_EMPTY",
    "CONTROL", "LABEL_LENGTH", "COMBINED_LENGTH", "BASENAME_LENGTH",
    "ARGUMENT"
};

static void slotkey(unsigned slot, char *key, size_t capacity)
{
    if (slot < 10) {
        snprintf(key, capacity, "システムデータ%s", digits[slot]);
    } else {
        snprintf(key, capacity, "システムデータ%s%s",
                 digits[slot / 10], digits[slot % 10]);
    }
}

int main(int argc, char **argv)
{
    size_t limit = 231;
    if (argc == 3 && strcmp(argv[1], "--limit") == 0) {
        char *end = NULL;
        unsigned long value = strtoul(argv[2], &end, 10);
        if (end == argv[2] || *end != '\0') {
            return 2;
        }
        limit = (size_t)value;
    } else if (argc != 1) {
        return 2;
    }

    size_t capacity = 4096;
    size_t length = 0;
    char *buffer = malloc(capacity);
    if (buffer == NULL) {
        return 2;
    }

    for (;;) {
        if (length == capacity) {
            if (capacity > 1024u * 1024u) {
                free(buffer);
                return 2;
            }
            capacity *= 2;
            if (capacity > 1024u * 1024u + 1) {
                capacity = 1024u * 1024u + 1;
            }
            char *larger = realloc(buffer, capacity);
            if (larger == NULL) {
                free(buffer);
                return 2;
            }
            buffer = larger;
        }

        size_t received = fread(buffer + length, 1, capacity - length, stdin);
        length += received;
        if (length > 1024u * 1024u) {
            free(buffer);
            return 2;
        }
        if (received == 0) {
            if (ferror(stdin)) {
                free(buffer);
                return 2;
            }
            break;
        }
    }

    dicset_profile *profile = dicset_profile_parse(buffer, length);
    int clean = profile != NULL;
    int scan_unsafe = dicset_profile_scan_abbrev(buffer, length, limit);
    if (scan_unsafe) {
        clean = 0;
    }

    if (printf("{\"schema\":1,\"input_bytes\":%zu,\"parse_ok\":%s,\"scans\":[",
               length, profile != NULL ? "true" : "false") < 0 ||
        printf("{\"limit\":%zu,\"unsafe\":%d}],\"slots\":[",
               limit, scan_unsafe) < 0) {
        if (profile != NULL) {
            dicset_profile_free(profile);
        }
        free(buffer);
        return 3;
    }

    int comma = 0;
    if (profile != NULL) {
        for (unsigned slot = 1; slot <= 30; ++slot) {
            char key[64];
            struct dicset_abbrev_fields fields = {0};
            slotkey(slot, key, sizeof(key));
            int result = dicset_profile_abbrev_value(
                profile, "省入力データ", key, &fields);
            if (result == 1) {
                continue;
            }
            if (result != 0) {
                clean = 0;
            }
            if (comma++ && putchar(',') == EOF) {
                dicset_profile_free(profile);
                free(buffer);
                return 3;
            }

            unsigned failure = (unsigned)fields.failure;
            const char *name = failure < sizeof(failure_name) / sizeof(failure_name[0])
                ? failure_name[failure] : "UNKNOWN";
            if (printf("{\"slot\":%u,\"found\":%d,\"failure\":\"%s\","
                       "\"failure_code\":%d,\"field_count\":%u",
                       slot, result, name, (int)fields.failure,
                       fields.field_count) < 0) {
                dicset_profile_free(profile);
                free(buffer);
                return 3;
            }
            if (result == 0 &&
                printf(",\"flag\":\"%.*s\",\"flag_len\":%zu,"
                       "\"basename_len\":%zu,\"label_len\":%zu",
                       (int)fields.flag_length, fields.flag,
                       fields.flag_length, fields.basename_length,
                       fields.label_length) < 0) {
                dicset_profile_free(profile);
                free(buffer);
                return 3;
            }
            if (putchar('}') == EOF) {
                dicset_profile_free(profile);
                free(buffer);
                return 3;
            }
        }
    }

    if (puts("]}") == EOF || fflush(stdout) == EOF) {
        if (profile != NULL) {
            dicset_profile_free(profile);
        }
        free(buffer);
        return 3;
    }
    if (profile != NULL) {
        dicset_profile_free(profile);
    }
    free(buffer);
    return clean ? 0 : 1;
}

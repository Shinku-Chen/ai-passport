#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
bool knvs_namespace_seen(const char *ns);
int knvs_item_count(void);
bool knvs_has_key(const char *ns, const char *key);
bool knvs_corrupt_byte(const char *ns, const char *key, size_t offset);
size_t knvs_key_count_prefix(const char *ns, const char *prefix);

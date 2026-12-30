#include <serivexa/serivexa_c.h>
#include <stdio.h>
#include <string.h>

int main(void) {
    if (svx_c_abi_version() != SERIVEXA_C_ABI_VERSION) return 1;
    const char* s = "{\"ok\":true}";
    svx_value* v = NULL;
    if (svx_parse_json(s, strlen(s), NULL, &v) != SVX_OK || !v) return 2;
    uint64_t h = svx_value_hash(v);
    svx_value_free(v);
    printf("consumer_c_abi: Serivexa %s OK (hash=%llu)\n", svx_version_string(), (unsigned long long)h);
    return h != 0 ? 0 : 3;
}

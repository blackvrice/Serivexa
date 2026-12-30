/* Serivexa v1.0.0 순수 C11 ABI 검증 테스트 */
#include <serivexa/serivexa_c.h>

#include <stdio.h>
#include <string.h>

int main(void) {
    if (svx_c_abi_version() != SERIVEXA_C_ABI_VERSION) {
        fprintf(stderr, "ABI version mismatch\n");
        return 1;
    }
    if (svx_version_major() != 1 || svx_version_string() == NULL) {
        fprintf(stderr, "Invalid version\n");
        return 1;
    }

    /* 1. JSON 파싱 -> Value 핸들 */
    const char* sample = "{\"name\":\"serivexa\",\"ver\":1,\"arr\":[1,2,3]}";
    svx_value* v1 = NULL;
    if (svx_parse_json(sample, strlen(sample), NULL, &v1) != SVX_OK || !v1) {
        fprintf(stderr, "JSON parse failed: %s\n", svx_last_error_message());
        return 1;
    }
    if (svx_value_get_kind(v1) != SVX_KIND_OBJECT) {
        fprintf(stderr, "Expected OBJECT kind\n");
        svx_value_free(v1);
        return 1;
    }
    const uint64_t h1 = svx_value_hash(v1);

    /* 2. SVXB 인코딩 -> 디코딩 왕복 + 해시 일치 */
    uint8_t* svxb = NULL;
    size_t svxb_len = 0;
    if (svx_encode_svxb(v1, &svxb, &svxb_len) != SVX_OK || !svxb || svxb_len < 4u) {
        fprintf(stderr, "SVXB encode failed\n");
        svx_value_free(v1);
        return 1;
    }
    svx_value* v2 = NULL;
    if (svx_decode_svxb(svxb, svxb_len, NULL, &v2) != SVX_OK || !v2) {
        fprintf(stderr, "SVXB decode failed\n");
        svx_free_buffer(svxb);
        svx_value_free(v1);
        return 1;
    }
    if (svx_value_hash(v2) != h1) {
        fprintf(stderr, "SVXB hash mismatch\n");
        return 1;
    }

    /* 3. CBOR 인코딩 -> 디코딩 왕복 + 해시 일치 */
    uint8_t* cbor = NULL;
    size_t cbor_len = 0;
    if (svx_encode_cbor(v2, &cbor, &cbor_len) != SVX_OK || !cbor || cbor_len == 0u) {
        fprintf(stderr, "CBOR encode failed\n");
        return 1;
    }
    svx_value* v3 = NULL;
    if (svx_decode_cbor(cbor, cbor_len, NULL, &v3) != SVX_OK || !v3) {
        fprintf(stderr, "CBOR decode failed\n");
        return 1;
    }
    if (svx_value_hash(v3) != h1) {
        fprintf(stderr, "CBOR hash mismatch\n");
        return 1;
    }

    /* 4. JSON 재출력 */
    char* json_out = NULL;
    size_t json_len = 0;
    if (svx_write_json(v3, 0, &json_out, &json_len) != SVX_OK || !json_out || json_len == 0u) {
        fprintf(stderr, "JSON write failed\n");
        return 1;
    }

    /* 5. 오류 경로 (잘못된 JSON, 깊이 한도 초과, NULL 안전) */
    svx_value* bad = NULL;
    if (svx_parse_json("{broken", 7u, NULL, &bad) != SVX_ERR_PARSE || bad != NULL) {
        fprintf(stderr, "Expected SVX_ERR_PARSE\n");
        return 1;
    }
    svx_limits tight = {0, 1, 0, 0};
    if (svx_parse_json("[[[1]]]", 7u, &tight, &bad) != SVX_ERR_LIMIT || bad != NULL) {
        fprintf(stderr, "Expected SVX_ERR_LIMIT\n");
        return 1;
    }

    /* 6. 정리 (NULL 안전 포함) */
    svx_free_buffer(json_out);
    svx_free_buffer(cbor);
    svx_free_buffer(svxb);
    svx_free_buffer(NULL);
    svx_value_free(v3);
    svx_value_free(v2);
    svx_value_free(v1);
    svx_value_free(NULL);

    printf("PASS Serivexa C11 ABI (%s, hash=%llu)\n", svx_version_string(), (unsigned long long)h1);
    return 0;
}

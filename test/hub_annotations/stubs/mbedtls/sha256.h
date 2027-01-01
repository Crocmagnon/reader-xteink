#pragma once
#include <cstddef>

// BookmarkUtil links it for CrossPoint Sync's ids, which these tests never read.
inline int mbedtls_sha256(const unsigned char*, size_t, unsigned char*, int) { return 0; }

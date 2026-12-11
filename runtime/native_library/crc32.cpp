//
// CRC-32 (the one of gzip, zip and png: polynomial 0xEDB88320), eight bytes a step ("slicing by
// eight": eight tables, each the checksum of a byte at one of the eight places).
//
#include "sharp_native.h"

static const uint32_t (*crc_tables())[256] {
    static uint32_t tables[8][256];
    static const bool made = [] {
        for(uint32_t i = 0; i < 256; i++) {
            uint32_t c = i;
            for(int k = 0; k < 8; k++) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            tables[0][i] = c;
        }
        for(uint32_t i = 0; i < 256; i++)
            for(int t = 1; t < 8; t++)
                tables[t][i] = (tables[t - 1][i] >> 8) ^ tables[0][tables[t - 1][i] & 0xFF];
        return true;
    }();
    (void) made;
    return tables;
}

uint32_t sn_crc32(uint32_t so_far, const uint8_t *data, size_t count) {
    const uint32_t (*t)[256] = crc_tables();
    uint32_t c = ~so_far;
    while(count >= 8) {
        const uint32_t low = c ^ ((uint32_t) data[0] | ((uint32_t) data[1] << 8) | ((uint32_t) data[2] << 16) | ((uint32_t) data[3] << 24));
        c = t[7][low & 0xFF] ^ t[6][(low >> 8) & 0xFF] ^ t[5][(low >> 16) & 0xFF] ^ t[4][low >> 24]
          ^ t[3][data[4]] ^ t[2][data[5]] ^ t[1][data[6]] ^ t[0][data[7]];
        data += 8;
        count -= 8;
    }
    while(count > 0) {
        c = t[0][(c ^ *data) & 0xFF] ^ (c >> 8);
        data++;
        count--;
    }
    return ~c;
}

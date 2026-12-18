
#ifndef DESKX_LZ4_HPP
#define DESKX_LZ4_HPP

namespace lz4 {

uint64_t
compress(byte *, byte *, uint64_t, const int &);

uint64_t
decompress(byte *, byte *, uint64_t, int);

}

#endif
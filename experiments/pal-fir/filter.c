#include <stddef.h>
#include <string.h>

// Test only. The caller supplies 97 coefficients, width > 0 and disjoint
// contiguous double buffers. Scratch holds width + 96 doubles.
void fir(const double *restrict in, const double *restrict h,
         double *restrict out, double *restrict row, size_t height, size_t width) {
    for (size_t y=0; y<height; ++y) {
        for (size_t i=0; i<48; ++i) {
            row[i] = in[0];
            row[48+width+i] = in[width-1];
        }
        memcpy(row+48, in, width*sizeof *row);
        for (size_t i=0; i<width; ++i) out[i] = 0;
        for (size_t j=0; j<97; ++j) {
            double b = h[96-j];
            for (size_t i=0; i<width; ++i) out[i] += row[i+j]*b;
        }
        in += width;
        out += width;
    }
}

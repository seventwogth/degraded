// Read packed RGB24 in presentation order. Report a bright stripe and the
// fraction of near-white / near-black pixels. This measures the delivered copy.
#include <stdint.h>
#include <stdio.h>
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif
#include <stdlib.h>

enum { W = 720, H = 480, CHANNELS = 3 };
typedef uint8_t Frame[H][W][CHANNELS];
static Frame frames[2];

static int above(const uint8_t *p, int k) {
    return p[0] >= k && p[1] >= k && p[2] >= k;
}

// Longest continuous near-white interval in a row, first interval on ties.
// Use inclusive bounds. A width of one pixel is too small for this test.
static double stripe(Frame frame, int y) {
    int left = 0, width = 0, run = 0;
    for (int x = 0; x < W; ++x) {
        run = above(frame[y][x], 240) ? run + 1 : 0;
        if (run > width) {
            width = run;
            left = x - width + 1;
        }
    }
    if (width < 2) {
        printf(",,0");
        return -1;
    }
    double center = left + (width-1)*0.5;
    printf(",%.1f,%d", center, width);
    return center;
}

// Check the line between the two outer measurements, independently of the
// position of the middle interval. Count rows with a bright pixel within 1 px.
static int coverage(Frame frame, double top, double bottom) {
    int rows = 0;
    for (int y = 260; y <= 440; ++y) {
        double x = top + (bottom-top)*(y-260)/180;
        for (int i = (int)x-1; i <= (int)x+1; ++i)
            if (i >= 0 && i < W && i >= x-1 && above(frame[y][i], 240)) {
                ++rows;
                break;
            }
    }
    return rows;
}

int main(void) {
#ifdef _WIN32
    if (_setmode(_fileno(stdin),_O_BINARY)==-1) return 1;
#endif
    puts("frame,seconds,white_pct,dark_pct,delta_rgb,x260,w260,x350,w350,x440,w440,rows");
    unsigned n = 0;
    for (;;) {
        uint8_t (*a)[W][CHANNELS] = frames[n%2];
        uint8_t (*b)[W][CHANNELS] = frames[1-n%2];
        size_t bytes = fread(a, 1, sizeof(Frame), stdin);
        if (!bytes && feof(stdin) && !ferror(stdin) && n) break;
        if (bytes != sizeof(Frame)) {
            fputs("Expected complete 720x480 RGB24 frames.\n", stderr);
            return 1;
        }
        unsigned light = 0, dark = 0;
        uint64_t delta = 0;
        for (int y = 0; y < H; ++y) {
            for (int x = 0; x < W; ++x) {
                const uint8_t *p = a[y][x];
                light += above(p, 250);
                dark += p[0] <= 15 && p[1] <= 15 && p[2] <= 15;
                if (n)
                    for (int c = 0; c < CHANNELS; ++c)
                        delta += abs((int)p[c] - b[y][x][c]);
            }
        }
        printf("%u,%.2f,%.4f,%.4f,", n, n/25.0, 100.0*light/(W*H), 100.0*dark/(W*H));
        if (n) printf("%.6f", (double)delta/sizeof(Frame));
        double top = stripe(a, 260);
        stripe(a, 350);
        double bottom = stripe(a, 440);
        if (top >= 0 && bottom >= 0) printf(",%d", coverage(a, top, bottom));
        else putchar(',');
        putchar('\n');
        ++n;
    }
    return ferror(stdout) || fflush(stdout) != 0;
}

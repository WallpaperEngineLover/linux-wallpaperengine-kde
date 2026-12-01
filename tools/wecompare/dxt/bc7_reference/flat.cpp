#include "bc7_encode.h"
#include "3dquant_vpc.h"
#include <cstdio>
int main(int argc, char** argv)
{
    Quant_Init();
    BC7BlockEncoder enc(0x40, TRUE, 0.05f, FALSE, FALSE, 1.0);
    double worst = 0;
    int step = argc > 1 ? atoi(argv[1]) : 1;
    for (int r = 0; r < 256; r += step)
        for (int g = 0; g < 256; g += step)
            for (int b = 0; b < 256; b += step)
            {
                double in[16][4];
                for (int i = 0; i < 16; i++)
                {
                    in[i][0] = r; in[i][1] = g; in[i][2] = b; in[i][3] = 255;
                }
                unsigned char out[16];
                double e = enc.CompressBlock(in, out);
                if (e > worst)
                {
                    worst = e;
                    printf("worst %f at %d %d %d\n", e, r, g, b);
                }
            }
    printf("final worst %f\n", worst);
}

#include "bc7_encode.h"
#include "3dquant_vpc.h"
#include <vector>
int main(int argc, char** argv)
{
    int w = atoi(argv[2]), h = atoi(argv[3]);
    double quality = argc > 5 ? atof(argv[5]) : 0.05;
    FILE* f = fopen(argv[1], "rb");
    std::vector<unsigned char> px(w * h * 4);
    fread(px.data(), 1, px.size(), f);
    fclose(f);
    Quant_Init();
    BC7BlockEncoder enc(0, TRUE, (float)quality, FALSE, FALSE, 1.0);
    FILE* o = fopen(argv[4], "wb");
    for (int by = 0; by < h / 4; by++)
        for (int bx = 0; bx < w / 4; bx++)
        {
            double in[16][4];
            for (int i = 0; i < 16; i++)
            {
                const unsigned char* p = &px[((by * 4 + i / 4) * w + bx * 4 + i % 4) * 4];
                for (int c = 0; c < 4; c++)
                    in[i][c] = p[c];
            }
            unsigned char out[16];
            enc.CompressBlock(in, out);
            fwrite(out, 1, 16, o);
        }
    fclose(o);
}

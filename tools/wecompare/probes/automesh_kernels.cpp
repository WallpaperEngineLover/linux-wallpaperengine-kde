#include <opencv2/core.hpp>
#include <opencv2/core/softfloat.hpp>
#include <opencv2/imgproc.hpp>
#include <cstdio>
#include <cstdlib>
#include <cstdint>
using namespace cv;
static
softdouble getGaussianKernelBitExact(std::vector<softdouble>& result, int n, double sigma)
{
    CV_Assert(n > 0);
    //TODO: incorrect SURF implementation requests kernel with n = 20 (PATCH_SZ): https://github.com/opencv/opencv/issues/15856
    //CV_Assert((n & 1) == 1);  // odd

    if (sigma <= 0)
    {
        if (n == 1)
        {
            result = std::vector<softdouble>(1, softdouble::one());
            return softdouble::one();
        }
        else if (n == 3)
        {
            softdouble v3[] = {
                softdouble::fromRaw(0x3fd0000000000000),
                softdouble::fromRaw(0x3fe0000000000000),
                softdouble::fromRaw(0x3fd0000000000000)
            };
            result.assign(v3, v3 + 3);
            return softdouble::one();
        }
        else if (n == 5)
        {
            softdouble v5[] = {
                softdouble::fromRaw(0x3fb0000000000000),
                softdouble::fromRaw(0x3fd0000000000000),
                softdouble::fromRaw(0x3fd8000000000000),
                softdouble::fromRaw(0x3fd0000000000000),
                softdouble::fromRaw(0x3fb0000000000000)
            };
            result.assign(v5, v5 + 5);
            return softdouble::one();
        }
        else if (n == 7)
        {
            softdouble v7[] = {
                softdouble::fromRaw(0x3fa0000000000000),
                softdouble::fromRaw(0x3fbc000000000000),
                softdouble::fromRaw(0x3fcc000000000000),
                softdouble::fromRaw(0x3fd2000000000000),
                softdouble::fromRaw(0x3fcc000000000000),
                softdouble::fromRaw(0x3fbc000000000000),
                softdouble::fromRaw(0x3fa0000000000000)
            };
            result.assign(v7, v7 + 7);
            return softdouble::one();
        }
        else if (n == 9)
        {
            softdouble v9[] = {
                softdouble::fromRaw(0x3f90000000000000),
                softdouble::fromRaw(0x3faa000000000000),
                softdouble::fromRaw(0x3fbe000000000000),
                softdouble::fromRaw(0x3fc9800000000000),
                softdouble::fromRaw(0x3fce000000000000),
                softdouble::fromRaw(0x3fc9800000000000),
                softdouble::fromRaw(0x3fbe000000000000),
                softdouble::fromRaw(0x3faa000000000000),
                softdouble::fromRaw(0x3f90000000000000)
            };
            result.assign(v9, v9 + 9);
            return softdouble::one();
        }
    }

    softdouble sd_0_15 = softdouble::fromRaw(0x3fc3333333333333);
    softdouble sd_0_35 = softdouble::fromRaw(0x3fd6666666666666);
    softdouble sd_minus_0_125 = softdouble::fromRaw(0xbfc0000000000000);

    softdouble sigmaX = sigma > 0 ? softdouble(sigma) : mulAdd(softdouble(n), sd_0_15, sd_0_35);
    softdouble scale2X = sd_minus_0_125/(sigmaX*sigmaX);

    int n2_ = (n - 1) / 2;
    cv::AutoBuffer<softdouble> values(n2_ + 1);
    softdouble sum = softdouble::zero();
    for (int i = 0, x = 1 - n; i < n2_; i++, x+=2)
    {
        softdouble t = exp(softdouble(x*x)*scale2X);
        values[i] = t;
        sum += t;
    }
    sum *= softdouble(2);
    sum += softdouble::one();
    if ((n & 1) == 0)
    {
        sum += softdouble::one();
    }

    softdouble mul1 = softdouble::one()/sum;

    result.resize(n);

    softdouble sum2 = softdouble::zero();
    for (int i = 0; i < n2_; i++ )
    {
        softdouble t = values[i] * mul1;
        result[i] = t;
        result[n - 1 - i] = t;
        sum2 += t;
    }
    sum2 *= softdouble(2);
    result[n2_] = softdouble::one() * mul1;
    sum2 += result[n2_];
    if ((n & 1) == 0)
    {
        result[n2_ + 1] = result[n2_];
        sum2 += result[n2_];
    }

    return sum2;
}


static
softdouble getGaussianKernelFixedPoint_ED(CV_OUT std::vector<int64_t>& result, const std::vector<softdouble> kernel_bitexact, int fractionBits)
{
    const int n = (int)kernel_bitexact.size();
    CV_Assert((n & 1) == 1);

    CV_CheckGT(fractionBits, 0, "");
    CV_CheckLE(fractionBits, 32, "");

    int64_t fractionMultiplier = CV_BIG_INT(1) << fractionBits;
    softdouble fractionMultiplier_sd(fractionMultiplier);

    result.resize(n);

    int n2_ = n / 2;
    softdouble err = softdouble::zero();
    int64_t sum = 0;
    for (int i = 0; i < n2_; i++)
    {
        softdouble adj_v = kernel_bitexact[i] * fractionMultiplier_sd + err;
        int64_t v0 = cvRound(adj_v);
        err = adj_v - softdouble(v0);

        result[i] = v0;
        result[n - 1 - i] = v0;
        sum += v0;
    }
    sum *= 2;
    softdouble adj_v_center = kernel_bitexact[n2_] * fractionMultiplier_sd + err;
    int64_t v_center = fractionMultiplier - sum;
    result[n2_] = v_center;
    return (adj_v_center - softdouble(v_center));
}


static std::vector<int> kernelRaw(int n) {
    std::vector<softdouble> sd;
    getGaussianKernelBitExact(sd, n, 0);
    std::vector<int64_t> fx;
    getGaussianKernelFixedPoint_ED(fx, sd, 8);
    std::vector<int> r(n);
    for (int i = 0; i < n; i++) r[i] = (int)fx[i];
    return r;
}
static Mat myBlur(const Mat& src, int n) {
    std::vector<int> k = kernelRaw(n);
    int r = n / 2;
    Mat h(src.rows, src.cols, CV_16U);
    for (int y = 0; y < src.rows; y++)
        for (int x = 0; x < src.cols; x++) {
            uint32_t acc = 0;
            for (int i = 0; i < n; i++) {
                int xx = x + i - r;
                if (xx < 0 || xx >= src.cols) continue;
                acc += (uint32_t)k[i] * src.at<uchar>(y, xx);
            }
            h.at<uint16_t>(y, x) = (uint16_t)acc;
        }
    Mat out(src.rows, src.cols, CV_8U);
    for (int y = 0; y < src.rows; y++)
        for (int x = 0; x < src.cols; x++) {
            uint64_t acc = 0;
            for (int i = 0; i < n; i++) {
                int yy = y + i - r;
                if (yy < 0 || yy >= src.rows) continue;
                acc += (uint64_t)k[i] * h.at<uint16_t>(yy, x);
            }
            uint32_t v = (uint32_t)((acc + 0x8000) >> 16);
            out.at<uchar>(y, x) = (uchar)std::min<uint32_t>(v, 255);
        }
    return out;
}
int main(int argc, char** argv) {
    if (argc > 1 && std::string(argv[1]) == "table") {
        printf("// generated by tools/wecompare/probes/automesh_kernels.cpp: the 8 bit fixed point Gaussian taps (half kernel, centre last) of\n");
        printf("// OpenCV 4.4.0 for odd sizes 3..401 and sigma 0, n = 2h + 1 has h + 1 entries from index (h - 1) * (h + 2) / 2 of kGaussianHalf\n");
        int total = 0;
        printf("static const uint8_t kGaussianHalf[] = {");
        int col = 0;
        for (int n = 3; n <= 401; n += 2) {
            std::vector<int> k = kernelRaw(n);
            for (int i = 0; i <= n / 2; i++) {
                if (col++ % 28 == 0) printf("\n    ");
                printf("%d,", k[i]);
                total++;
            }
        }
        printf("\n};\n");
        fprintf(stderr, "%d entries\n", total);
        return 0;
    }
    int bad = 0;
    RNG rng(7);
    for (int n = 3; n <= 401; n += 2) {
        int sz = std::max(n + 8, 40);
        for (int trial = 0; trial < 2; trial++) {
            Mat m(sz + trial * 7, sz + 3, CV_8U);
            for (int y = 0; y < m.rows; y++)
                for (int x = 0; x < m.cols; x++) m.at<uchar>(y, x) = (trial == 0) ? ((rng.uniform(0, 4) == 0) ? 255 : 0) : (uchar)rng.uniform(0, 256);
            Mat ref, mine;
            GaussianBlur(m, ref, Size(n, n), 0, 0, BORDER_CONSTANT);
            mine = myBlur(m, n);
            if (countNonZero(ref != mine) != 0) { bad++; printf("n=%d trial %d differs\n", n, trial); }
        }
    }
    printf("blur check: %d bad\n", bad);
    return 0;
}

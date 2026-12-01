#pragma once
#include <cstddef>
#include <cstring>

static inline void msvc_swap(char* a, char* b, size_t width)
{
    if (a == b)
        return;
    for (size_t i = 0; i < width; i++)
    {
        char t = a[i];
        a[i]   = b[i];
        b[i]   = t;
    }
}

static inline void msvc_shortsort(char* lo, char* hi, size_t width, int (*cmp)(const void*, const void*))
{
    while (hi > lo)
    {
        char* max = lo;
        for (char* p = lo + width; p <= hi; p += width)
            if (cmp(p, max) > 0)
                max = p;
        msvc_swap(max, hi, width);
        hi -= width;
    }
}

static inline void msvc_qsort(void* base, size_t num, size_t width, int (*cmp)(const void*, const void*))
{
    char* lostk[30];
    char* histk[30];
    int   stkptr = 0;
    if (num < 2 || width == 0)
        return;
    char* lo = (char*)base;
    char* hi = lo + width * (num - 1);
recurse:
    size_t size = (hi - lo) / width + 1;
    if (size <= 8)
    {
        msvc_shortsort(lo, hi, width, cmp);
    }
    else
    {
        char* mid = lo + (size / 2) * width;
        if (cmp(lo, mid) > 0)
            msvc_swap(lo, mid, width);
        if (cmp(lo, hi) > 0)
            msvc_swap(lo, hi, width);
        if (cmp(mid, hi) > 0)
            msvc_swap(mid, hi, width);
        char* loguy = lo;
        char* higuy = hi;
        for (;;)
        {
            if (mid > loguy)
            {
                do
                {
                    loguy += width;
                } while (loguy < mid && cmp(loguy, mid) <= 0);
            }
            if (mid <= loguy)
            {
                do
                {
                    loguy += width;
                } while (loguy <= hi && cmp(loguy, mid) <= 0);
            }
            do
            {
                higuy -= width;
            } while (higuy > mid && cmp(higuy, mid) > 0);
            if (higuy < loguy)
                break;
            msvc_swap(loguy, higuy, width);
            if (mid == higuy)
                mid = loguy;
        }
        higuy += width;
        if (mid < higuy)
        {
            do
            {
                higuy -= width;
            } while (higuy > mid && cmp(higuy, mid) == 0);
        }
        if (mid >= higuy)
        {
            do
            {
                higuy -= width;
            } while (higuy > lo && cmp(higuy, mid) == 0);
        }
        if (higuy - lo >= hi - loguy)
        {
            if (lo < higuy)
            {
                lostk[stkptr] = lo;
                histk[stkptr] = higuy;
                ++stkptr;
            }
            if (loguy < hi)
            {
                lo = loguy;
                goto recurse;
            }
        }
        else
        {
            if (loguy < hi)
            {
                lostk[stkptr] = loguy;
                histk[stkptr] = hi;
                ++stkptr;
            }
            if (lo < higuy)
            {
                hi = higuy;
                goto recurse;
            }
        }
    }
    --stkptr;
    if (stkptr >= 0)
    {
        lo = lostk[stkptr];
        hi = histk[stkptr];
        goto recurse;
    }
}

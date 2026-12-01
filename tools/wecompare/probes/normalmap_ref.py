#!/usr/bin/env python3
"""The per pixel normal map arithmetic of the original editor's generator (wallpaperui.exe 2.8.42, sub_14025F770),
as numpy. Only the functions that are plain arithmetic are here, all read from the decompile:

  gradient_normal   sub_14025E0F0  Sobel gradients -> unit normal (depth, invert)
  mask_normal       sub_14025F470  pulls a normal towards (0, 0, 1) by a 0..1 mask
  blend_normals     sub_14025ED90  partial derivative style blend of a base normal and a detail normal,
                                   the tangent frame built from the base normal with weight |n.x|
  pack_normal       sub_14025E710  unit normal -> 8 bit, X in byte 2, Y in byte 1, Z in byte 0

What is not here: the OpenCV steps around them (border, grey, blur, Sobel, normalisations, the detail weight
plane that is clamped to 0.01..0.07 and blurred), see NOTES_editor_2026_11_15.md section 21 and 48.
There is no oracle for these (the function sits inside wallpaperui.exe), `python3 normalmap_ref.py` runs the
self checks that hold for the arithmetic as read.
"""
import numpy as np


def gradient_normal(dx, dy, depth=1.0, invert=False):
    if invert:
        dx, dy = -dx, -dy
    nx = -dx * np.sqrt(np.maximum(1 - 0.5 * dy * dy, 0)) * depth
    ny = dy * np.sqrt(np.maximum(1 - 0.5 * dx * dx, 0)) * depth
    ln = np.sqrt(nx * nx + ny * ny)
    big = ln > 1
    nx = np.where(big, nx / np.where(big, ln, 1), nx)
    ny = np.where(big, ny / np.where(big, ln, 1), ny)
    ln = np.sqrt(nx * nx + ny * ny)
    nz = np.where(ln < 0.999999, np.where(ln > 1e-6, np.sqrt(np.maximum(1 - nx * nx - ny * ny, 0)), 1.0), 0.0)
    n = np.stack([nx, ny, nz], -1)
    return n / np.maximum(np.linalg.norm(n, axis=-1, keepdims=True), 1e-20)


def mask_normal(n, m):
    out = np.empty_like(n)
    out[..., 0] = n[..., 0] * m
    out[..., 1] = n[..., 1] * m
    out[..., 2] = (n[..., 2] - 1.0) * m + 1.0
    return out


def blend_normals(a, b):
    ax, ay, az = a[..., 0], a[..., 1], a[..., 2]
    t = np.abs(ax)
    s = 1.0 - t
    u = np.stack([-ax * ay * t, az * s + (az * az + ax * ax) * t, -ay * s - az * ay * t], -1)
    v = np.stack([(az * az + ay * ay) * s + az * t, -ax * ay * s, -az * ax * s - ax * t], -1)
    u /= np.linalg.norm(u, axis=-1, keepdims=True)
    v /= np.linalg.norm(v, axis=-1, keepdims=True)
    r = a + b[..., 0:1] * v + b[..., 1:2] * u
    r[..., 2] = np.maximum(r[..., 2], 0.0)
    return r / np.linalg.norm(r, axis=-1, keepdims=True)


def pack_normal(n):
    n = n / np.linalg.norm(n, axis=-1, keepdims=True)
    q = np.clip(np.rint((n * 0.5 + 0.5) * 255), 0, 255).astype(np.uint8)
    return np.stack([q[..., 2], q[..., 1], q[..., 0]], -1)


def main():
    rng = np.random.default_rng(3)
    flat = np.tile(np.array([0, 0, 1.0]), (5, 1))
    b = rng.normal(size=(5, 3))
    b[:, 2] = np.abs(b[:, 2]) + 0.5
    b /= np.linalg.norm(b, axis=-1, keepdims=True)
    r = blend_normals(flat, b)
    want = flat + np.stack([b[:, 0], b[:, 1], np.zeros(5)], -1)
    want /= np.linalg.norm(want, axis=-1, keepdims=True)
    assert np.allclose(r[:, :2] / r[:, 2:], want[:, :2] / want[:, 2:], atol=1e-5), 'flat base keeps the detail xy'
    assert np.allclose(blend_normals(flat, flat), flat), 'flat detail changes nothing'
    g = gradient_normal(np.zeros((3, 3)), np.zeros((3, 3)))
    assert np.allclose(g, [0, 0, 1])
    assert np.allclose(mask_normal(b, np.zeros(5)), [0, 0, 1])
    assert np.allclose(mask_normal(b, np.ones(5)), b)
    print('normalmap_ref: ok')


if __name__ == '__main__':
    main()

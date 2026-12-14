# Vision inputs (camera calibration)

> **SYNTHETIC DATA ONLY.** This calibration and the hand-written detections in lab 04 demonstrate how a perception adapter feeds the
> safety policy. They make no claim about detecting real people in a real hospital.

| File | What it is |
|---|---|
| `corridor-camera.json` | Calibration from image pixels to map metres for a synthetic 400×100 px top-down camera. |

## Calibration format and derivation

ZuriGen never treats image positions as map positions without a documented calibration.
`corridor-camera.json` holds a 3×3 planar homography `H` (row-major) with

```
[x, y, w]ᵀ = H · [u, v, 1]ᵀ        map point = (x / w, y / w)
```

where `u` is the pixel column (from the left) and `v` the pixel row (from the top).

For this synthetic top-down camera the mapping is a pure scale and flip, with 20 pixels per metre.
The image's top row is the corridor's north wall (y = 10 m):

```
x = u / 20               ->  H row 1 = [0.05,  0,    0 ]
y = 10 − v / 20          ->  H row 2 = [0,    −0.05, 10]
w = 1                    ->  H row 3 = [0,     0,    1 ]
```

`valid_map_region` = `[min_x, min_y, max_x, max_y]` = `[0, 5, 20, 10]` is the area the camera covers.
The adapter refuses to map points outside the image or this region. If a detection can't be mapped,
the whole observation is marked unreliable, so the policy answers INDETERMINATE.

**How it was verified.** `libs/vision/tests` check that pixel (240, 50) maps to map point (12, 7.5) and that pixels outside the image or the valid region are refused.

A real camera would need a measured calibration: at least four surveyed floor points, solved with a homography fit, and re-verified after any camera move. This file is only valid for the synthetic camera.

#pragma once
#include <flint/graphics/renderer.h>
#include <iostream>

// Spark active area: 32.63 × 27.97 mm with R5 corners, about 43 pixels at 280 × 240.
// Check the painted result, not the bounding boxes of circles or text with side bearings.
// Test the outermost point of each pixel square, including RGB565 antialiasing.
inline bool clearSparkCorners(const FlintRender::Canvas &canvas, uint16_t background) {
    if (canvas.width != 280 || canvas.height != 240)
        return false;
    constexpr int clearance = 3;
    constexpr int radius = 43;
    constexpr int limit = radius - clearance;
    for (int y = 0; y < radius; ++y) {
        for (int x = 0; x < radius; ++x) {
            const int dx = radius - x, dy = radius - y;
            if (dx * dx + dy * dy <= limit * limit)
                continue;
            for (int px : {x, canvas.width - 1 - x}) {
                for (int py : {y, canvas.height - 1 - y}) {
                    if (canvas.get(px, py) != background) {
                        std::cerr << "Less than 3 px from Spark corner at " << px << ',' << py
                                  << '\n';
                        return false;
                    }
                }
            }
        }
    }
    return true;
}

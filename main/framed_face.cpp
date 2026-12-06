// SPDX-FileCopyrightText: 2026 Joseph Zhou
// SPDX-License-Identifier: BSL-1.0

#include "framed_face.hpp"

#include "avatar/canvas.hpp"

namespace stackchan::app::framed_face {

namespace {

using avatar::RichCanvas;

std::uint16_t bg(RichCanvas& c) {
    return c.color565(21, 24, 33);
}
std::uint16_t eye(RichCanvas& c) {
    return c.color565(255, 231, 37);
}
std::uint16_t mouth(RichCanvas& c) {
    return c.color565(251, 217, 32);
}

void eyes_open(RichCanvas& c) {
    const auto col = eye(c);
    c.fillRoundRect(76, 74, 36, 39, 5, col);
    c.fillRoundRect(208, 74, 36, 39, 5, col);
}

void eyes_lid(RichCanvas& c, int y, int h, int r) {
    const auto col = eye(c);
    c.fillRoundRect(76, y, 36, h, r, col);
    c.fillRoundRect(208, y, 36, h, r, col);
}

void smile_neutral(RichCanvas& c) {
    const auto col = mouth(c);
    c.fillRoundRect(121, 143, 12, 10, 2, col);
    c.fillRoundRect(187, 143, 12, 10, 2, col);
    c.fillRoundRect(133, 156, 54, 10, 2, col);
}

void smile_happy(RichCanvas& c) {
    const auto col = mouth(c);
    c.fillRoundRect(105, 132, 12, 12, 2, col);
    c.fillRoundRect(203, 132, 12, 12, 2, col);
    c.fillRoundRect(119, 160, 82, 10, 2, col);
}

void smile_sleepy(RichCanvas& c) {
    const auto col = mouth(c);
    c.fillRoundRect(121, 148, 12, 10, 2, col);
    c.fillRoundRect(187, 148, 12, 10, 2, col);
    c.fillRoundRect(133, 156, 54, 10, 2, col);
}

void mouth_mid(RichCanvas& c) {
    c.fillRoundRect(130, 148, 60, 22, 10, mouth(c));
    c.fillRoundRect(138, 154, 44, 10, 5, bg(c));
}

void mouth_open(RichCanvas& c) {
    c.fillRoundRect(118, 140, 84, 36, 14, mouth(c));
    c.fillRoundRect(128, 148, 64, 20, 9, bg(c));
}

} // namespace

void draw_bezel(avatar::RichCanvas& canvas) {
    const auto black = canvas.color565(0, 0, 0);
    const auto tan = canvas.color565(211, 182, 138);
    const auto hi = canvas.color565(243, 220, 176);
    const auto shade = canvas.color565(177, 149, 109);
    canvas.fillScreen(black);
    canvas.fillRoundRect(0, 0, 320, 240, 28, black);
    canvas.fillRoundRect(8, 8, 304, 224, 20, tan);
    canvas.fillRect(28, 8, 264, 5, hi);
    canvas.fillRoundRect(33, 33, 254, 174, 16, shade);
    canvas.fillRoundRect(36, 36, 248, 168, 14, black);
    canvas.fillRoundRect(44, 44, 232, 152, 8, bg(canvas));
}

void draw_visor(avatar::RichCanvas& canvas, Pose pose) {
    canvas.fillRoundRect(44, 44, 232, 152, 8, bg(canvas));
    switch (pose) {
    case Pose::BlinkHalf:
        eyes_lid(canvas, 83, 20, 5);
        smile_neutral(canvas);
        break;
    case Pose::Blink:
        eyes_lid(canvas, 89, 8, 4);
        smile_neutral(canvas);
        break;
    case Pose::TalkMid:
        eyes_open(canvas);
        mouth_mid(canvas);
        break;
    case Pose::TalkOpen:
        eyes_open(canvas);
        mouth_open(canvas);
        break;
    case Pose::Happy:
        eyes_open(canvas);
        smile_happy(canvas);
        break;
    case Pose::Sleepy:
        eyes_lid(canvas, 90, 10, 5);
        smile_sleepy(canvas);
        break;
    case Pose::Neutral:
    case Pose::TalkClosed:
        eyes_open(canvas);
        smile_neutral(canvas);
        break;
    }
}

void draw(avatar::RichCanvas& canvas, Pose pose, bool bezel) {
    if (bezel) {
        draw_bezel(canvas);
    }
    draw_visor(canvas, pose);
}

} // namespace stackchan::app::framed_face

// SPDX-FileCopyrightText: 2026 Joseph Zhou
// SPDX-License-Identifier: BSL-1.0

#include "board/led_rmt_plan.hpp"
#include "test_support.hpp"

#include <cstddef>
#include <cstdint>

using stackchan::board::kNekomimiFrameSymbols;
using stackchan::board::kNekomimiRmtSymbols;
using stackchan::board::plan_nekomimi_rmt;
using stackchan::board::rmt_dma_node_holds_clean_frame;

int main() {
    // 512 symbols: first DMA node is 256 bits, about 10 LEDs. The left ear
    // can light and the right ear never sees a frame.
    CHECK(!rmt_dma_node_holds_clean_frame(512));
    CHECK(!rmt_dma_node_holds_clean_frame(192));
    CHECK(!rmt_dma_node_holds_clean_frame(48));
    // 1024 symbols: the frame fits in the first node and the rest of that
    // node is zero-duration padding, so the strip does not latch at all.
    CHECK(!rmt_dma_node_holds_clean_frame(1024));
    CHECK(kNekomimiFrameSymbols >= 18 * 24);

    const auto plan = plan_nekomimi_rmt(13 * 1024);
    CHECK(plan.transmits_right_ear);
    CHECK(!plan.dma);
    CHECK(plan.symbols == kNekomimiRmtSymbols);
    CHECK(plan.symbols == 64);

    const auto plenty = plan_nekomimi_rmt(20 * 1024);
    CHECK(plenty.transmits_right_ear);
    CHECK(!plenty.dma);
    CHECK(plenty.symbols == 64);

    return motiontest::finish("led_rmt_plan");
}

// SPDX-FileCopyrightText: 2026 Joseph Zhou
// SPDX-License-Identifier: BSL-1.0

#include "board/led_rmt_plan.hpp"
#include "test_support.hpp"

#include <cstddef>
#include <cstdint>

using stackchan::board::kNekomimiDmaBytes;
using stackchan::board::kNekomimiFrameSymbols;
using stackchan::board::plan_nekomimi_rmt;
using stackchan::board::rmt_symbols_cover_right_ear;

int main() {
    // 192 symbols is 8 LEDs. That was the non-DMA fallback: the refill gap
    // reset the strip after the left ear, so the right ear never latched.
    CHECK(!rmt_symbols_cover_right_ear(192));
    CHECK(!rmt_symbols_cover_right_ear(48));
    CHECK(rmt_symbols_cover_right_ear(18 * 24));
    CHECK(rmt_symbols_cover_right_ear(kNekomimiFrameSymbols));

    // Post-httpd leftover in the old 12–14.5 KB dead zone is enough for one
    // full DMA frame. The old heuristic skipped DMA there.
    const auto leftover = plan_nekomimi_rmt(13 * 1024);
    CHECK(leftover.transmits_right_ear);
    CHECK(leftover.dma);
    CHECK(leftover.symbols == kNekomimiFrameSymbols);

    const auto plenty = plan_nekomimi_rmt(20 * 1024);
    CHECK(plenty.transmits_right_ear);
    CHECK(plenty.symbols == 512);

    const auto short_block = plan_nekomimi_rmt(kNekomimiDmaBytes - 1);
    CHECK(!short_block.transmits_right_ear);
    CHECK(short_block.symbols == 0);
    CHECK(!short_block.dma);

    return motiontest::finish("led_rmt_plan");
}

// SPDX-FileCopyrightText: 2026 Joseph Zhou
// SPDX-License-Identifier: BSL-1.0

#include "board/led_rmt_plan.hpp"
#include "test_support.hpp"

#include <cstddef>
#include <cstdint>

using stackchan::board::kNekomimiDmaBytes;
using stackchan::board::kNekomimiDmaSymbols;
using stackchan::board::kNekomimiFrameSymbols;
using stackchan::board::plan_nekomimi_rmt;
using stackchan::board::rmt_symbols_cover_right_ear;

int main() {
    // A 512-symbol DMA block is what the previous firmware logged
    // ("symbols=512 dma=1"). The driver still ping-pongs at 256 symbols,
    // which is short of one 18-LED frame, so the right ear never latches.
    CHECK(!rmt_symbols_cover_right_ear(512));
    CHECK(!rmt_symbols_cover_right_ear(192));
    CHECK(!rmt_symbols_cover_right_ear(48));
    CHECK(kNekomimiFrameSymbols >= 18 * 24);
    CHECK(rmt_symbols_cover_right_ear(kNekomimiDmaSymbols));
    CHECK(kNekomimiDmaSymbols == 1024);

    const auto leftover = plan_nekomimi_rmt(13 * 1024);
    CHECK(leftover.transmits_right_ear);
    CHECK(leftover.dma);
    CHECK(leftover.symbols == 1024);

    const auto plenty = plan_nekomimi_rmt(20 * 1024);
    CHECK(plenty.transmits_right_ear);
    CHECK(plenty.symbols == 1024);

    const auto short_block = plan_nekomimi_rmt(kNekomimiDmaBytes - 1);
    CHECK(!short_block.transmits_right_ear);
    CHECK(short_block.symbols == 0);
    CHECK(!short_block.dma);

    return motiontest::finish("led_rmt_plan");
}

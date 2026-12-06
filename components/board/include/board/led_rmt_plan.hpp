// SPDX-FileCopyrightText: 2026 Joseph Zhou
// SPDX-License-Identifier: BSL-1.0

#pragma once

#include <cstddef>
#include <cstdint>

namespace stackchan::board {

// 18 WS2812s, 24 bits each. The encoder adds one reset symbol after the
// pixels. A buffer shorter than this frame has to be refilled mid-transmission.
inline constexpr std::uint32_t kNekomimiLedCount = 18;
inline constexpr std::uint32_t kWs2812BitsPerLed = 24;
inline constexpr std::uint32_t kNekomimiFrameSymbols = 512;
// Symbol words are 4 bytes. The extra kilobyte covers the channel object.
inline constexpr std::size_t kNekomimiDmaBytes = static_cast<std::size_t>(kNekomimiFrameSymbols) * 4u + 1024u;

struct NekomimiRmtPlan {
    std::uint32_t symbols;
    bool dma;
    // False when the plan would install a short buffer. Those latch the left
    // ear and drop the right one (indices 9..17).
    bool transmits_right_ear;
};

inline constexpr bool rmt_symbols_cover_right_ear(std::uint32_t symbols) noexcept {
    return symbols >= kNekomimiLedCount * kWs2812BitsPerLed;
}

// Full-frame DMA, or nothing. A non-DMA block on this chip is smaller than
// one 18-LED frame, so a refill gap is a WS2812 reset after the left ear.
inline constexpr NekomimiRmtPlan plan_nekomimi_rmt(std::size_t largest_dma_bytes) noexcept {
    if (largest_dma_bytes >= kNekomimiDmaBytes && rmt_symbols_cover_right_ear(kNekomimiFrameSymbols)) {
        return NekomimiRmtPlan{kNekomimiFrameSymbols, true, true};
    }
    return NekomimiRmtPlan{0, false, false};
}

} // namespace stackchan::board

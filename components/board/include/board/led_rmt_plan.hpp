// SPDX-FileCopyrightText: 2026 Joseph Zhou
// SPDX-License-Identifier: BSL-1.0

#pragma once

#include <cstddef>
#include <cstdint>

namespace stackchan::board {

// 18 WS2812s, 24 bits each, plus the encoder's reset symbol. One RMT
// symbol is one bit.
inline constexpr std::uint32_t kNekomimiLedCount = 18;
inline constexpr std::uint32_t kWs2812BitsPerLed = 24;
inline constexpr std::uint32_t kNekomimiFrameSymbols = kNekomimiLedCount * kWs2812BitsPerLed + 16;
// ESP-IDF mounts the DMA buffer as two ping-pong nodes and starts the
// wire after the first node fills. A 512-symbol block is only 256 symbols
// on that first node (about 10 LEDs). The gap before the second node is
// long enough for the strip to latch, so pixels 9..17 never see a frame.
inline constexpr std::uint32_t kNekomimiPingPongNodes = 2;
// One node must hold the whole frame. 512 symbols per node, 1024 total.
inline constexpr std::uint32_t kNekomimiNodeSymbols = 512;
inline constexpr std::uint32_t kNekomimiDmaSymbols = kNekomimiNodeSymbols * kNekomimiPingPongNodes;
// Symbol words are 4 bytes. The extra kilobyte covers the channel object.
inline constexpr std::size_t kNekomimiDmaBytes = static_cast<std::size_t>(kNekomimiDmaSymbols) * 4u + 1024u;

struct NekomimiRmtPlan {
    std::uint32_t symbols;
    bool dma;
    // False when the first DMA node would end before the right ear.
    bool transmits_right_ear;
};

// `symbols` is the mem_block_symbols value passed to the RMT driver.
inline constexpr bool rmt_symbols_cover_right_ear(std::uint32_t symbols) noexcept {
    const std::uint32_t per_node = symbols / kNekomimiPingPongNodes;
    return per_node >= kNekomimiFrameSymbols;
}

inline constexpr NekomimiRmtPlan plan_nekomimi_rmt(std::size_t largest_dma_bytes) noexcept {
    if (largest_dma_bytes >= kNekomimiDmaBytes && rmt_symbols_cover_right_ear(kNekomimiDmaSymbols)) {
        return NekomimiRmtPlan{kNekomimiDmaSymbols, true, true};
    }
    return NekomimiRmtPlan{0, false, false};
}

} // namespace stackchan::board

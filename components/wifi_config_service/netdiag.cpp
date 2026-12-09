// SPDX-FileCopyrightText: 2026 Joseph Zhou
// SPDX-License-Identifier: BSL-1.0

#include "wifi_config_service/netdiag.hpp"

#include <atomic>
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>

#include <arpa/inet.h>
#include <fcntl.h>
#include <netdb.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>

#include <esp_crt_bundle.h>
#include <esp_heap_caps.h>
#include <esp_log.h>
#include <esp_netif.h>
#include <esp_timer.h>
#include <esp_tls.h>
#include <lwip/dns.h>
#include <lwip/sockets.h>
#include <ctime>
#include <freertos/FreeRTOS.h>
#include <freertos/idf_additions.h>
#include <freertos/task.h>
#include <sdkconfig.h>

namespace stackchan::wifi_config {

namespace {

constexpr const char* kTag = "netdiag";
constexpr const char* kHost = "api.x.ai";
constexpr int kProbeMs = 4000;
constexpr std::int64_t kMinIntervalUs = 30LL * 1000 * 1000;

std::mutex g_mu;
std::string g_json = "{}";
std::int64_t g_last_run_us = 0;
bool g_running = false;
std::atomic<bool> g_task_busy{false};

int count_open_sockets() {
    // lwIP puts sockets at the top of the fd table:
    // LWIP_SOCKET_OFFSET = FD_SETSIZE - CONFIG_LWIP_MAX_SOCKETS.
    // Counting 0..MAX-1 sees UART and VFS fds, and misses the sockets.
    const int base = LWIP_SOCKET_OFFSET;
    int open = 0;
    for (int i = 0; i < CONFIG_LWIP_MAX_SOCKETS; ++i) {
        if (fcntl(base + i, F_GETFL) >= 0) {
            ++open;
        }
    }
    return open;
}

std::string dns_servers_json() {
    std::string out = "[";
    esp_netif_t* netif = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
    int n = 0;
    if (netif != nullptr) {
        for (int i = 0; i < 3; ++i) {
            esp_netif_dns_info_t info{};
            if (esp_netif_get_dns_info(netif, static_cast<esp_netif_dns_type_t>(i), &info) != ESP_OK) {
                continue;
            }
            char buf[64] = {};
            if (info.ip.type == ESP_IPADDR_TYPE_V4) {
                if (info.ip.u_addr.ip4.addr == 0) {
                    continue;
                }
                std::snprintf(buf, sizeof(buf), "\"%u.%u.%u.%u\"",
                              static_cast<unsigned>(esp_ip4_addr1(&info.ip.u_addr.ip4)),
                              static_cast<unsigned>(esp_ip4_addr2(&info.ip.u_addr.ip4)),
                              static_cast<unsigned>(esp_ip4_addr3(&info.ip.u_addr.ip4)),
                              static_cast<unsigned>(esp_ip4_addr4(&info.ip.u_addr.ip4)));
#if CONFIG_LWIP_IPV6
            } else if (info.ip.type == ESP_IPADDR_TYPE_V6) {
                char text[INET6_ADDRSTRLEN] = {};
                if (inet_ntop(AF_INET6, info.ip.u_addr.ip6.addr, text, sizeof(text)) == nullptr || text[0] == '\0' ||
                    std::strcmp(text, "::") == 0) {
                    continue;
                }
                std::snprintf(buf, sizeof(buf), "\"%s\"", text);
#endif
            } else {
                continue;
            }
            if (n > 0) {
                out += ",";
            }
            out += buf;
            ++n;
        }
    }
    out += "]";
    return out;
}

std::string lwip_dns_json() {
    std::string out = "[";
    int n = 0;
    for (int i = 0; i < DNS_MAX_SERVERS && i < 4; ++i) {
        const ip_addr_t* addr = dns_getserver(static_cast<u8_t>(i));
        if (addr == nullptr || ip_addr_isany(addr)) {
            continue;
        }
        const char* text = ipaddr_ntoa(addr);
        if (text == nullptr || text[0] == '\0') {
            continue;
        }
        if (n > 0) {
            out += ",";
        }
        out += "\"";
        out += text;
        out += "\"";
        ++n;
    }
    out += "]";
    return out;
}

struct TlsProbe {
    int rc = -1;
    int ms = 0;
    int last_err = 0;
    int mbedtls = 0;
    int flags = 0;
    int sock_errno = 0;
};

TlsProbe tls_probe() {
    TlsProbe out;
    const std::int64_t t0 = esp_timer_get_time();
    esp_tls_t* tls = esp_tls_init();
    if (tls == nullptr) {
        out.last_err = ESP_ERR_NO_MEM;
        out.ms = static_cast<int>((esp_timer_get_time() - t0) / 1000);
        return out;
    }
    esp_tls_cfg_t cfg{};
    cfg.crt_bundle_attach = esp_crt_bundle_attach;
    cfg.timeout_ms = 10000;
    const char* host = "api.x.ai";
    out.rc = esp_tls_conn_new_sync(host, static_cast<int>(std::strlen(host)), 443, &cfg, tls);
    out.ms = static_cast<int>((esp_timer_get_time() - t0) / 1000);
    esp_tls_error_handle_t handle = nullptr;
    if (esp_tls_get_error_handle(tls, &handle) == ESP_OK && handle != nullptr) {
        int code = 0;
        int flags = 0;
        out.last_err = static_cast<int>(esp_tls_get_and_clear_last_error(handle, &code, &flags));
        out.mbedtls = code;
        out.flags = flags;
        int sock = 0;
        if (esp_tls_get_and_clear_error_type(handle, ESP_TLS_ERR_TYPE_SYSTEM, &sock) == ESP_OK) {
            out.sock_errno = sock;
        }
    }
    esp_tls_conn_destroy(tls);
    return out;
}

struct TcpProbe {
    int err = 0;
    int ms = 0;
    bool ok = false;
};

TcpProbe tcp_connect(const sockaddr* addr, socklen_t len) {
    TcpProbe out;
    const int fd = socket(addr->sa_family, SOCK_STREAM, IPPROTO_TCP);
    if (fd < 0) {
        out.err = errno;
        return out;
    }
    const int flags = fcntl(fd, F_GETFL, 0);
    if (flags >= 0) {
        fcntl(fd, F_SETFL, flags | O_NONBLOCK);
    }
    const std::int64_t t0 = esp_timer_get_time();
    int rc = connect(fd, addr, len);
    if (rc < 0 && errno == EINPROGRESS) {
        fd_set wset;
        FD_ZERO(&wset);
        FD_SET(fd, &wset);
        timeval tv{};
        tv.tv_sec = kProbeMs / 1000;
        tv.tv_usec = (kProbeMs % 1000) * 1000;
        rc = select(fd + 1, nullptr, &wset, nullptr, &tv);
        if (rc > 0) {
            int so = 0;
            socklen_t sl = sizeof(so);
            getsockopt(fd, SOL_SOCKET, SO_ERROR, &so, &sl);
            if (so == 0) {
                rc = 0;
            } else {
                errno = so;
                rc = -1;
            }
        } else if (rc == 0) {
            errno = ETIMEDOUT;
            rc = -1;
        }
    }
    out.ms = static_cast<int>((esp_timer_get_time() - t0) / 1000);
    out.ok = rc == 0;
    out.err = out.ok ? 0 : errno;
    close(fd);
    return out;
}

std::string addr_text(const sockaddr* addr) {
    char buf[INET6_ADDRSTRLEN] = {};
    if (addr->sa_family == AF_INET) {
        inet_ntop(AF_INET, &reinterpret_cast<const sockaddr_in*>(addr)->sin_addr, buf, sizeof(buf));
        return std::string("v4 ") + buf;
    }
    if (addr->sa_family == AF_INET6) {
        inet_ntop(AF_INET6, &reinterpret_cast<const sockaddr_in6*>(addr)->sin6_addr, buf, sizeof(buf));
        return std::string("v6 ") + buf;
    }
    return "other";
}

void run_probes() {
    const std::int64_t t_dns = esp_timer_get_time();
    addrinfo hints{};
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_family = AF_UNSPEC;
    addrinfo* res = nullptr;
    const int dns_rc = getaddrinfo(kHost, "443", &hints, &res);
    const int dns_ms = static_cast<int>((esp_timer_get_time() - t_dns) / 1000);
    // getaddrinfo reports EAI_* in its return value. errno is often stale
    // (119 / EINPROGRESS from some other non-blocking socket), so keep both.
    const int dns_errno = errno;
    const int dns_err = dns_rc;

    std::string addrs = "[";
    const addrinfo* v4 = nullptr;
    int naddr = 0;
    for (const addrinfo* ai = res; ai != nullptr; ai = ai->ai_next) {
        if (naddr > 0) {
            addrs += ",";
        }
        addrs += "\"";
        addrs += addr_text(ai->ai_addr);
        addrs += "\"";
        if (v4 == nullptr && ai->ai_family == AF_INET) {
            v4 = ai;
        }
        ++naddr;
        if (naddr >= 8) {
            break;
        }
    }
    addrs += "]";
    ESP_LOGI(kTag, "dns %s %dms getaddrinfo=%d errno=%d addrs=%s", kHost, dns_ms, dns_rc, dns_errno,
             addrs.c_str());

    TcpProbe xai{};
    std::string xai_ip = "";
    if (v4 != nullptr) {
        xai = tcp_connect(v4->ai_addr, v4->ai_addrlen);
        xai_ip = addr_text(v4->ai_addr);
        ESP_LOGI(kTag, "tcp %s %s:443 %dms errno=%d", kHost, xai_ip.c_str(), xai.ms, xai.err);
    } else if (res != nullptr) {
        xai = tcp_connect(res->ai_addr, res->ai_addrlen);
        xai_ip = addr_text(res->ai_addr);
        ESP_LOGI(kTag, "tcp %s %s:443 %dms errno=%d (no v4)", kHost, xai_ip.c_str(), xai.ms, xai.err);
    } else {
        xai.err = dns_err != 0 ? dns_err : EAI_NONAME;
        ESP_LOGI(kTag, "tcp %s skipped errno=%d", kHost, xai.err);
    }
    if (res != nullptr) {
        freeaddrinfo(res);
    }

    sockaddr_in cloudflare{};
    cloudflare.sin_family = AF_INET;
    cloudflare.sin_port = htons(443);
    inet_pton(AF_INET, "1.1.1.1", &cloudflare.sin_addr);
    const TcpProbe any = tcp_connect(reinterpret_cast<sockaddr*>(&cloudflare), sizeof(cloudflare));
    ESP_LOGI(kTag, "tcp 1.1.1.1:443 %dms errno=%d", any.ms, any.err);

    const int open = count_open_sockets();
    // esp_netif reports the DHCP list. The 1.1.1.1 fallback is a separate
    // lwIP slot and does not replace those.
    const std::string dns_servers = dns_servers_json();
    const std::string lwip_dns = lwip_dns_json();
    ESP_LOGI(kTag, "dns_servers netif=%s lwip=%s", dns_servers.c_str(), lwip_dns.c_str());

    const TlsProbe tls = tls_probe();
    time_t wall = 0;
    time(&wall);
    ESP_LOGI(kTag,
             "tls api.x.ai:443 %dms rc=%d last=%s (0x%x) mbedtls=%d flags=0x%x sock_errno=%d time_unix=%lld",
             tls.ms, tls.rc, esp_err_to_name(static_cast<esp_err_t>(tls.last_err)), tls.last_err, tls.mbedtls,
             tls.flags, tls.sock_errno, static_cast<long long>(wall));
    const unsigned int_free = static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
    const unsigned int_largest = static_cast<unsigned>(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL));
    const unsigned dma_free = static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_DMA));
    const unsigned dma_largest = static_cast<unsigned>(heap_caps_get_largest_free_block(MALLOC_CAP_DMA));
    ESP_LOGI(kTag, "sockets %d/%d int_free=%u int_largest=%u dma_free=%u dma_largest=%u", open,
             CONFIG_LWIP_MAX_SOCKETS, int_free, int_largest, dma_free, dma_largest);

    const std::int64_t now = esp_timer_get_time();
    std::string json = "{";
    json += "\"age_ms\":0,";
    json += "\"at_us\":" + std::to_string(now) + ",";
    json += "\"dns_ms\":" + std::to_string(dns_ms) + ",";
    json += "\"dns_errno\":" + std::to_string(dns_errno) + ",";
    json += "\"dns_eai\":" + std::to_string(dns_rc) + ",";
    json += "\"dns_servers\":" + dns_servers + ",";
    json += "\"lwip_dns\":" + lwip_dns + ",";
    json += "\"time_unix\":" + std::to_string(static_cast<long long>(wall)) + ",";
    json += "\"tls_ms\":" + std::to_string(tls.ms) + ",";
    json += "\"tls_rc\":" + std::to_string(tls.rc) + ",";
    json += "\"tls_last_err\":" + std::to_string(tls.last_err) + ",";
    json += "\"tls_mbedtls\":" + std::to_string(tls.mbedtls) + ",";
    json += "\"tls_flags\":" + std::to_string(tls.flags) + ",";
    json += "\"tls_sock_errno\":" + std::to_string(tls.sock_errno) + ",";
    json += "\"addrs\":" + addrs + ",";
    json += "\"tcp_xai_ms\":" + std::to_string(xai.ms) + ",";
    json += "\"tcp_xai_errno\":" + std::to_string(xai.err) + ",";
    json += "\"tcp_xai_ok\":" + std::string(xai.ok ? "true" : "false") + ",";
    json += "\"tcp_1111_ms\":" + std::to_string(any.ms) + ",";
    json += "\"tcp_1111_errno\":" + std::to_string(any.err) + ",";
    json += "\"tcp_1111_ok\":" + std::string(any.ok ? "true" : "false") + ",";
    json += "\"sockets_open\":" + std::to_string(open) + ",";
    json += "\"sockets_max\":" + std::to_string(CONFIG_LWIP_MAX_SOCKETS) + ",";
    json += "\"int_free\":" + std::to_string(int_free) + ",";
    json += "\"int_largest\":" + std::to_string(int_largest) + ",";
    json += "\"dma_free\":" + std::to_string(dma_free) + ",";
    json += "\"dma_largest\":" + std::to_string(dma_largest);
    json += "}";

    std::lock_guard<std::mutex> lock(g_mu);
    g_json = std::move(json);
    g_last_run_us = now;
}

void task_entry(void*) {
    netdiag_run();
    g_task_busy.store(false, std::memory_order_release);
    vTaskDelete(nullptr);
}

} // namespace

void netdiag_run() {
    for (;;) {
        std::unique_lock<std::mutex> lock(g_mu);
        if (g_running) {
            lock.unlock();
            vTaskDelay(pdMS_TO_TICKS(50));
            continue;
        }
        const std::int64_t now = esp_timer_get_time();
        if (g_last_run_us != 0 && now - g_last_run_us < kMinIntervalUs) {
            return;
        }
        // Claim the window before the probes so a second caller does not
        // start another DNS lookup while this one is still in getaddrinfo.
        g_running = true;
        g_last_run_us = now;
        break;
    }
    run_probes();
    std::lock_guard<std::mutex> lock(g_mu);
    g_running = false;
}

void netdiag_ensure() {
    {
        std::lock_guard<std::mutex> lock(g_mu);
        const std::int64_t now = esp_timer_get_time();
        if (!g_running && g_last_run_us != 0 && now - g_last_run_us < kMinIntervalUs) {
            return;
        }
    }
    netdiag_request();
    // The worker clears g_task_busy only after netdiag_run returns. Cap the
    // wait so a stuck DNS lookup cannot hold the conversation task forever.
    for (int i = 0; i < 900 && g_task_busy.load(std::memory_order_acquire); ++i) {
        vTaskDelay(pdMS_TO_TICKS(50));
    }
}

void netdiag_request() {
    if (g_task_busy.exchange(true, std::memory_order_acq_rel)) {
        return;
    }
    // Stack lives in PSRAM. The probe runs while internal RAM is already tight
    // (the xAI handshake wants the large internal blocks).
    // 16 KiB: the TLS probe runs mbedtls on this stack. 12 KiB was tight for
    // a certificate-bundle handshake.
    const BaseType_t created = xTaskCreatePinnedToCoreWithCaps(
        task_entry, "netdiag", 16384, nullptr, 4, nullptr, tskNO_AFFINITY, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (created != pdPASS) {
        g_task_busy.store(false, std::memory_order_release);
        ESP_LOGW(kTag, "task create failed");
    }
}

std::string netdiag_json() {
    std::lock_guard<std::mutex> lock(g_mu);
    if (g_last_run_us == 0) {
        return "{}";
    }
    // age_ms is stamped 0 at capture. Rewrite it so /api/status shows how
    // stale the probe is without another lookup.
    const int age = static_cast<int>((esp_timer_get_time() - g_last_run_us) / 1000);
    std::string out = g_json;
    const std::string key = "\"age_ms\":0";
    const auto pos = out.find(key);
    if (pos != std::string::npos) {
        out.replace(pos, key.size(), "\"age_ms\":" + std::to_string(age));
    }
    return out;
}

} // namespace stackchan::wifi_config

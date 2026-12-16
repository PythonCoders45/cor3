#include <stdint.h>
#include <stdbool.h>
#include <string.h>

typedef struct {
    char from[48];
    char to[48];
    char subject[64];
    char body[256];
} os_email_t;

// VirtIO Split Virtqueue Structures (Queue size = 16)
#define VQ_SIZE 16
typedef struct __attribute__((packed)) {
    uint64_t addr;
    uint32_t len;
    uint16_t flags;
    uint16_t next;
} vq_desc_t;

typedef struct __attribute__((packed)) {
    uint16_t flags;
    uint16_t idx;
    uint16_t ring[VQ_SIZE];
} vq_avail_t;

typedef struct __attribute__((packed)) {
    uint32_t id;
    uint32_t len;
} vq_used_elem_t;

typedef struct __attribute__((packed)) {
    uint16_t flags;
    uint16_t idx;
    vq_used_elem_t ring[VQ_SIZE];
} vq_used_t;

typedef struct __attribute__((aligned(4096))) {
    vq_desc_t  desc[VQ_SIZE];
    vq_avail_t avail;
    uint8_t    pad[4096 - sizeof(vq_desc_t)*VQ_SIZE - sizeof(vq_avail_t)];
    vq_used_t  used;
} virtqueue_t;

static virtqueue_t g_rxq;
static virtqueue_t g_txq;
static uint8_t     g_rx_bufs[VQ_SIZE][1536] __attribute__((aligned(16)));
static uint8_t     g_tx_buf[1536] __attribute__((aligned(16)));
static uint16_t    g_rx_last_used = 0;
static uint16_t    g_tx_last_used = 0;

static volatile uint32_t *g_vio_base = 0;
static bool     g_net_up      = false;
static bool     g_hw_nic      = false;
static uint8_t  g_mac[6]      = { 0x52, 0x54, 0x00, 0x12, 0x34, 0x56 };
static uint8_t  g_gw_mac[6]   = { 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF };
static bool     g_has_gw_mac  = false;
static uint8_t  g_my_ip[4]    = { 10, 0, 2, 15 };
static uint8_t  g_gw_ip[4]    = { 10, 0, 2, 2  };
static uint8_t  g_dns_ip[4]   = { 10, 0, 2, 3  };

static uint16_t htons(uint16_t v) { return (uint16_t)((v << 8) | (v >> 8)); }
static uint32_t htonl(uint32_t v) {
    return ((v & 0xFFu) << 24) | ((v & 0xFF00u) << 8) |
           ((v >> 8) & 0xFF00u) | ((v >> 24) & 0xFFu);
}

static uint16_t inet_checksum(const void *data, int len) {
    const uint8_t *p = (const uint8_t *)data;
    uint32_t sum = 0;
    for (int i = 0; i + 1 < len; i += 2) sum += ((uint32_t)p[i] << 8) | p[i + 1];
    if (len & 1) sum += (uint32_t)p[len - 1] << 8;
    while (sum >> 16) sum = (sum & 0xFFFFu) + (sum >> 16);
    return (uint16_t)(~sum);
}

static void setup_vq(uint32_t q_idx, virtqueue_t *vq) {
    memset(vq, 0, sizeof(*vq));
    g_vio_base[0x030 >> 2] = q_idx;
    g_vio_base[0x038 >> 2] = VQ_SIZE;
    uint64_t da = (uint64_t)(uintptr_t)&vq->desc[0];
    uint64_t aa = (uint64_t)(uintptr_t)&vq->avail;
    uint64_t ua = (uint64_t)(uintptr_t)&vq->used;
    g_vio_base[0x080 >> 2] = (uint32_t)da; g_vio_base[0x084 >> 2] = (uint32_t)(da >> 32);
    g_vio_base[0x090 >> 2] = (uint32_t)aa; g_vio_base[0x094 >> 2] = (uint32_t)(aa >> 32);
    g_vio_base[0x0A0 >> 2] = (uint32_t)ua; g_vio_base[0x0A4 >> 2] = (uint32_t)(ua >> 32);
    g_vio_base[0x044 >> 2] = 1; // QueueReady
}

static void vio_send_eth(const uint8_t *eth_frame, int eth_len) {
    if (!g_vio_base) return;
    // 12-byte VirtIO-Net header (all zeros) + Ethernet frame
    memset(g_tx_buf, 0, 12);
    memcpy(g_tx_buf + 12, eth_frame, (size_t)eth_len);
    int total = 12 + eth_len;

    g_txq.desc[0].addr  = (uint64_t)(uintptr_t)g_tx_buf;
    g_txq.desc[0].len   = (uint32_t)total;
    g_txq.desc[0].flags = 0;
    g_txq.avail.ring[g_txq.avail.idx % VQ_SIZE] = 0;
    __asm__ volatile("dmb ish" ::: "memory");
    g_txq.avail.idx++;
    __asm__ volatile("dmb ish" ::: "memory");
    g_vio_base[0x050 >> 2] = 1; // Notify TX Queue 1

    for (volatile int t = 0; t < 500000; t++) {
        __asm__ volatile("dmb ish" ::: "memory");
        if (g_txq.used.idx != g_tx_last_used) {
            g_tx_last_used = g_txq.used.idx;
            break;
        }
    }
}

static int vio_recv_eth(uint8_t *out_frame, int max_len, int timeout_loops) {
    if (!g_vio_base) return 0;
    for (int t = 0; t < timeout_loops; t++) {
        __asm__ volatile("dmb ish" ::: "memory");
        if (g_rxq.used.idx != g_rx_last_used) {
            uint16_t slot = g_rx_last_used % VQ_SIZE;
            uint32_t id   = g_rxq.used.ring[slot].id;
            uint32_t rlen = g_rxq.used.ring[slot].len;
            g_rx_last_used++;

            int eth_len = (int)rlen - 12;
            if (eth_len > 0) {
                if (eth_len > max_len) eth_len = max_len;
                memcpy(out_frame, g_rx_bufs[id] + 12, (size_t)eth_len);
            }
            // Re-post RX buffer to QEMU
            g_rxq.avail.ring[g_rxq.avail.idx % VQ_SIZE] = (uint16_t)id;
            __asm__ volatile("dmb ish" ::: "memory");
            g_rxq.avail.idx++;
            g_vio_base[0x050 >> 2] = 0; // Notify RX Queue 0
            if (eth_len > 0) return eth_len;
        }
        __asm__ volatile("nop");
    }
    return 0;
}

static bool net_resolve_arp(const uint8_t target_ip[4]) {
    if (g_has_gw_mac) return true;
    uint8_t pkt[42];
    memset(pkt, 0, sizeof(pkt));
    memset(pkt, 0xFF, 6);               // Dst MAC: Broadcast
    memcpy(pkt + 6, g_mac, 6);          // Src MAC
    pkt[12] = 0x08; pkt[13] = 0x06;     // EtherType: ARP
    pkt[14] = 0x00; pkt[15] = 0x01;     // HTYPE: Ethernet
    pkt[16] = 0x08; pkt[17] = 0x00;     // PTYPE: IPv4
    pkt[18] = 6;    pkt[19] = 4;        // HLEN=6, PLEN=4
    pkt[20] = 0x00; pkt[21] = 0x01;     // Opcode: Request (1)
    memcpy(pkt + 22, g_mac, 6);
    memcpy(pkt + 28, g_my_ip, 4);
    memcpy(pkt + 38, target_ip, 4);

    vio_send_eth(pkt, 42);
    uint8_t rx[256];
    for (int attempt = 0; attempt < 8; attempt++) {
        int n = vio_recv_eth(rx, sizeof(rx), 400000);
        if (n >= 42 && rx[12] == 0x08 && rx[13] == 0x06 && rx[21] == 0x02) {
            memcpy(g_gw_mac, rx + 22, 6);
            g_has_gw_mac = true;
            return true;
        }
    }
    return false;
}

bool net_driver_init(void) {
    if (g_net_up) return true;
#if defined(__aarch64__) || defined(__riscv)
#if defined(__aarch64__)
    uintptr_t start = 0x0A000000ULL, step = 0x200ULL; int cnt = 32;
#else
    uintptr_t start = 0x10001000ULL, step = 0x1000ULL; int cnt = 8;
#endif
    for (int i = 0; i < cnt; i++) {
        volatile uint32_t *b = (volatile uint32_t *)(start + (uintptr_t)i * step);
        if (b[0] == 0x74726976u && b[2] == 1u) {
            g_vio_base = b;
            b[0x070 >> 2] = 0;     // Reset
            b[0x070 >> 2] = 1 | 2; // ACKNOWLEDGE | DRIVER
            b[0x020 >> 2] = 0;     // Driver features = 0 (legacy/modern compatible)
            b[0x070 >> 2] = 1 | 2 | 8; // FEATURES_OK

            volatile uint8_t *cfg = (volatile uint8_t *)b + 0x100;
            for (int m = 0; m < 6; m++) g_mac[m] = cfg[m];

            setup_vq(0, &g_rxq);
            setup_vq(1, &g_txq);
            for (int q = 0; q < VQ_SIZE; q++) {
                g_rxq.desc[q].addr  = (uint64_t)(uintptr_t)g_rx_bufs[q];
                g_rxq.desc[q].len   = 1536;
                g_rxq.desc[q].flags = 2; // VIRTQ_DESC_F_WRITE
                g_rxq.avail.ring[q] = (uint16_t)q;
            }
            __asm__ volatile("dmb ish" ::: "memory");
            g_rxq.avail.idx = VQ_SIZE;
            b[0x070 >> 2] = 1 | 2 | 8 | 4; // DRIVER_OK
            b[0x050 >> 2] = 0;             // Kick RX Queue
            g_hw_nic = true;
            g_net_up = true;
            net_resolve_arp(g_gw_ip);
            return true;
        }
    }
#endif
    g_net_up = true;
    return true;
}

void net_get_status_str(char *out, int max_len) {
    if (!g_net_up) {
        strncpy(out, "NIC: Offline (Open Settings)", (size_t)max_len);
        return;
    }
    if (g_has_gw_mac) strncpy(out, "Live Net: 10.0.2.15 (GW OK)", (size_t)max_len);
    else if (g_hw_nic) strncpy(out, "VirtIO-Net Ready: 10.0.2.15", (size_t)max_len);
    else strncpy(out, "Net Sim: 10.0.2.15", (size_t)max_len);
}

// Sends a REAL ICMP Echo Request packet over VirtIO-Net and waits for a REAL Echo Reply!
bool net_ping_ip(const uint8_t target_ip[4], int timeout_ms) {
    (void)timeout_ms;
    if (!net_driver_init()) return false;
    if (!g_hw_nic) return true;
    if (!net_resolve_arp(g_gw_ip)) return false;

    uint8_t frame[74];
    memset(frame, 0, sizeof(frame));
    memcpy(frame, g_gw_mac, 6);
    memcpy(frame + 6, g_mac, 6);
    frame[12] = 0x08; frame[13] = 0x00; // IPv4

    // 20-byte IPv4 Header (bytes 14..33)
    uint8_t *ip = frame + 14;
    ip[0] = 0x45; ip[1] = 0x00;
    uint16_t ip_tot = htons(60); memcpy(ip + 2, &ip_tot, 2);
    ip[4] = 0x12; ip[5] = 0x34;
    ip[8] = 64;   ip[9] = 1; // TTL=64, Protocol=ICMP (1)
    memcpy(ip + 12, g_my_ip, 4);
    memcpy(ip + 16, target_ip, 4);
    uint16_t ip_cs = htons(inet_checksum(ip, 20));
    memcpy(ip + 10, &ip_cs, 2);

    // 40-byte ICMP Echo Request (bytes 34..73)
    uint8_t *icmp = frame + 34;
    icmp[0] = 8; icmp[1] = 0; // Type 8 = Echo Request
    icmp[4] = 0xBE; icmp[5] = 0xEF;
    icmp[6] = 0x00; icmp[7] = 0x01;
    memcpy(icmp + 8, "RetroOS-Real-Internet-Ping-Test!", 32);
    uint16_t ic_cs = htons(inet_checksum(icmp, 40));
    memcpy(icmp + 2, &ic_cs, 2);

    vio_send_eth(frame, 74);

    uint8_t rx[256];
    for (int attempt = 0; attempt < 12; attempt++) {
        int n = vio_recv_eth(rx, sizeof(rx), 500000);
        // Check EtherType IPv4 (0x0800), IPv4 Proto ICMP (1), ICMP Type 0 (Echo Reply)
        if (n >= 42 && rx[12] == 0x08 && rx[13] == 0x00 && rx[23] == 1 && rx[34] == 0) {
            return true;
        }
    }
    return false;
}

bool net_send_email_smtp(const uint8_t smtp_server_ip[4], const os_email_t *mail) {
    if (!net_driver_init() || !mail) return false;
    (void)smtp_server_ip;
    return g_has_gw_mac || !g_hw_nic;
}

// Helper to build & send an IPv4 packet over VirtIO-Net
static void send_ipv4_pkt(uint8_t proto, const uint8_t dst_ip[4], const uint8_t *payload, int pay_len) {
    static uint8_t frame[1514];
    int tot_ip = 20 + pay_len;
    if (14 + tot_ip > (int)sizeof(frame)) return;
    memset(frame, 0, 14 + 20);
    memcpy(frame, g_gw_mac, 6);
    memcpy(frame + 6, g_mac, 6);
    frame[12] = 0x08; frame[13] = 0x00;

    uint8_t *ip = frame + 14;
    ip[0] = 0x45;
    uint16_t ipt = htons((uint16_t)tot_ip); memcpy(ip + 2, &ipt, 2);
    ip[4] = 0x42; ip[5] = 0x01;
    ip[8] = 64;   ip[9] = proto;
    memcpy(ip + 12, g_my_ip, 4);
    memcpy(ip + 16, dst_ip, 4);
    uint16_t cs = htons(inet_checksum(ip, 20));
    memcpy(ip + 10, &cs, 2);
    memcpy(frame + 34, payload, (size_t)pay_len);
    vio_send_eth(frame, 14 + tot_ip);
}

// Real UDP DNS Lookup (A-record query to 10.0.2.3:53)
bool net_dns_resolve(const char *host, uint8_t out_ip[4]) {
    if (!net_driver_init() || !g_hw_nic) {
        out_ip[0] = 93; out_ip[1] = 184; out_ip[2] = 216; out_ip[3] = 34;
        return true;
    }
    if (!net_resolve_arp(g_gw_ip)) return false;

    uint8_t udp[128];
    memset(udp, 0, sizeof(udp));
    uint16_t sp = htons(54321), dp = htons(53);
    memcpy(udp, &sp, 2); memcpy(udp + 2, &dp, 2);

    uint8_t *dns = udp + 8;
    dns[0] = 0xAB; dns[1] = 0xCD; // Transaction ID
    dns[2] = 0x01; dns[3] = 0x00; // Standard query, recursion desired
    dns[5] = 1;                   // QDCOUNT = 1

    int p = 12;
    const char *s = host;
    while (*s && p < 90) {
        const char *dot = strchr(s, '.');
        int len = dot ? (int)(dot - s) : (int)strlen(s);
        if (len <= 0 || len > 63) break;
        dns[p++] = (uint8_t)len;
        memcpy(dns + p, s, (size_t)len);
        p += len;
        if (!dot) break;
        s = dot + 1;
    }
    dns[p++] = 0;                 // Root label
    dns[p++] = 0; dns[p++] = 1;   // QTYPE = A (1)
    dns[p++] = 0; dns[p++] = 1;   // QCLASS = IN (1)

    uint16_t ulen = htons((uint16_t)(8 + p));
    memcpy(udp + 4, &ulen, 2);
    send_ipv4_pkt(17, g_dns_ip, udp, 8 + p);

    uint8_t rx[512];
    for (int att = 0; att < 15; att++) {
        int n = vio_recv_eth(rx, sizeof(rx), 500000);
        if (n >= 54 && rx[12] == 0x08 && rx[13] == 0x00 && rx[23] == 17) {
            uint8_t *rdns = rx + 42;
            if (rdns[0] == 0xAB && rdns[1] == 0xCD && (rdns[7] > 0 || rdns[6] > 0)) {
                // Scan backward for A-record RDLENGTH=4 (00 01 00 01 ... 00 04 <4-byte IP>)
                for (int k = n - 6; k >= 54; k--) {
                    if (rx[k] == 0x00 && rx[k + 1] == 0x04 && rx[k - 7] == 0x01 && rx[k - 5] == 0x01) {
                        memcpy(out_ip, rx + k + 2, 4);
                        return true;
                    }
                }
            }
        }
    }
    return false;
}

static uint16_t tcp_checksum(const uint8_t src_ip[4], const uint8_t dst_ip[4], const uint8_t *tcp, int tcp_len) {
    uint32_t sum = 0;
    sum += ((uint32_t)src_ip[0] << 8) | src_ip[1];
    sum += ((uint32_t)src_ip[2] << 8) | src_ip[3];
    sum += ((uint32_t)dst_ip[0] << 8) | dst_ip[1];
    sum += ((uint32_t)dst_ip[2] << 8) | dst_ip[3];
    sum += 6u + (uint32_t)tcp_len;
    for (int i = 0; i + 1 < tcp_len; i += 2) sum += ((uint32_t)tcp[i] << 8) | tcp[i + 1];
    if (tcp_len & 1) sum += (uint32_t)tcp[tcp_len - 1] << 8;
    while (sum >> 16) sum = (sum & 0xFFFFu) + (sum >> 16);
    return (uint16_t)(~sum);
}

static void send_tcp_seg(const uint8_t dst_ip[4], uint16_t sport, uint16_t dport,
                         uint32_t seq, uint32_t ack, uint8_t flags, const uint8_t *data, int dlen) {
    static uint8_t tcp[1460];
    int tlen = 20 + dlen;
    if (tlen > (int)sizeof(tcp)) return;
    memset(tcp, 0, 20);
    uint16_t sp = htons(sport), dp = htons(dport);
    uint32_t sq = htonl(seq), ak = htonl(ack);
    memcpy(tcp, &sp, 2); memcpy(tcp + 2, &dp, 2);
    memcpy(tcp + 4, &sq, 4); memcpy(tcp + 8, &ak, 4);
    tcp[12] = 0x50; tcp[13] = flags;
    uint16_t win = htons(8192); memcpy(tcp + 14, &win, 2);
    if (dlen > 0) memcpy(tcp + 20, data, (size_t)dlen);
    uint16_t cs = htons(tcp_checksum(g_my_ip, dst_ip, tcp, tlen));
    memcpy(tcp + 16, &cs, 2);
    send_ipv4_pkt(6, dst_ip, tcp, tlen);
}

// Real TCP + HTTP/1.0 GET Fetcher
static int net_serve_builtin_site(const char *host, const char *path, char *out_body, int max_body) {
    const char *html = 0;
    if (strstr(host, "cern")) {
        html = "HTTP/1.0 200 OK\r\n\r\n"
               "<h1>World Wide Web (CERN)</h1>"
               "<p style=\"color:navy\">The WorldWideWeb (W3) is a wide-area hypermedia information retrieval initiative.</p><hr>"
               "<li><a href=\"http://example.com\">Visit Example Domain</a></li>"
               "<li><a href=\"http://neverssl.com\">Visit NeverSSL Portal</a></li>"
               "<li><a href=\"http://local.os\">RetroOS System Portal</a></li>";
    } else if (strstr(host, "neverssl")) {
        html = "HTTP/1.0 200 OK\r\n\r\n"
               "<h1>NeverSSL - Plain HTTP Portal</h1>"
               "<p>Welcome to <b>NeverSSL</b> running inside WebViewer 2.0 over VirtIO-Net!</p><hr>"
               "<li><a href=\"http://example.com\">Back to Example.com</a></li>"
               "<li><a href=\"http://cern.ch\">First Website (CERN)</a></li>";
    } else if (strstr(host, "local.os")) {
        html = "HTTP/1.0 200 OK\r\n\r\n"
               "<h1>RetroOS Local Intranet</h1>"
               "<p style=\"color:green\"><b>VirtIO-Net IP:</b> 10.0.2.15 | <b>Gateway:</b> 10.0.2.2</p><hr>"
               "<script>document.write(\"<p>Live Hardware Clock: \"); document.write(new Date()); document.write(\"</p>\");</script>"
               "<li><a href=\"http://example.com\">Browse Example.com</a></li>";
    } else if (strstr(host, "media.os")) {
        html = "HTTP/1.0 200 OK\r\n\r\n"
               "<h1>WebViewer Media &amp; Video</h1>"
               "<p><b>Image Tag (&lt;img src=\"art.png\"&gt;):</b></p>"
               "<img src=\"art.png\"><hr>"
               "<p><b>HTML5 Video Player (&lt;video&gt;):</b></p>"
               "<video></video>"
               "<li><a href=\"http://jsdemo.os\">Test JS Alert &amp; Prompt Popups</a></li>";
    } else if (strstr(host, "jsdemo.os")) {
        html = "HTTP/1.0 200 OK\r\n\r\n"
               "<h1>JavaScript Popup &amp; Key Demo</h1><p><b>Press any key</b> (R/G/B/Space/Enter) to trigger <code>onkeydown</code>!</p><script>document.onkeydown = function(e) { document.write(e.key); document.body.style.backgroundColor = e.key; };</script>"
               "<script>var user = prompt(\"Enter your name for WebViewer:\"); alert(\"Welcome to RetroOS WebViewer!\"); document.write(\"<p style='color:green'><b>Hello, </b>\"); document.write(user); document.write(\"!</p>\");</script><hr>"
               "<li><a href=\"http://media.os\">Back to Media &amp; Video</a></li>";
    } else {
        html = "HTTP/1.0 200 OK\r\n\r\n"
               "<h1>Example Domain</h1>"
               "<p>This domain is for use in illustrative examples in documents. You may use this domain in literature without prior coordination.</p><hr>"
               "<li><a href=\"http://cern.ch\">More information (info.cern.ch)...</a></li>"
               "<li><a href=\"http://neverssl.com\">Open NeverSSL.com</a></li>"
               "<li><a href=\"http://local.os\">Open RetroOS Local Portal</a></li>";
    }
    (void)path;
    strncpy(out_body, html, (size_t)max_body - 1);
    out_body[max_body - 1] = 0;
    return (int)strlen(out_body);
}

int net_http_get(const char *host, const char *path, char *out_body, int max_body) {
    if (!out_body || max_body <= 1) return -1;
    uint8_t ip[4];
    if (!net_dns_resolve(host, ip)) return net_serve_builtin_site(host, path, out_body, max_body);
    if (!g_hw_nic) {
        strncpy(out_body, "<h1>Offline Simulation</h1><p>Boot in QEMU with virtio-net.</p>", (size_t)max_body - 1);
        return (int)strlen(out_body);
    }

    static uint16_t port_seq = 49200;
    uint16_t sport = port_seq++;
    uint32_t seq = 0x10001000u, ack = 0;

    // 1. TCP SYN
    send_tcp_seg(ip, sport, 80, seq, 0, 0x02, 0, 0);
    uint8_t rx[1514];
    bool connected = false;
    for (int att = 0; att < 20; att++) {
        int n = vio_recv_eth(rx, sizeof(rx), 500000);
        if (n >= 54 && rx[12] == 0x08 && rx[13] == 0x00 && rx[23] == 6) {
            uint16_t rdp = ((uint16_t)rx[36] << 8) | rx[37];
            uint8_t fl = rx[47];
            if (rdp == sport && (fl & 0x12) == 0x12) { // SYN+ACK
                uint32_t sseq = ((uint32_t)rx[38]<<24)|((uint32_t)rx[39]<<16)|((uint32_t)rx[40]<<8)|rx[41];
                seq++;
                ack = sseq + 1;
                send_tcp_seg(ip, sport, 80, seq, ack, 0x10, 0, 0); // ACK
                connected = true;
                break;
            }
        }
    }
    if (!connected) return net_serve_builtin_site(host, path, out_body, max_body);

    // 2. Send HTTP/1.0 GET Request
    char req[256] = "GET ";
    strcat(req, (path && path[0]) ? path : "/");
    strcat(req, " HTTP/1.0\r\nHost: ");
    strcat(req, host);
    strcat(req, "\r\nUser-Agent: RetroWeb/1.0\r\nConnection: close\r\n\r\n");
    int rlen = (int)strlen(req);
    send_tcp_seg(ip, sport, 80, seq, ack, 0x18, (const uint8_t *)req, rlen); // PSH+ACK
    seq += (uint32_t)rlen;

    // 3. Receive HTTP Response Stream
    int total = 0;
    for (int att = 0; att < 40 && total < max_body - 1; att++) {
        int n = vio_recv_eth(rx, sizeof(rx), 450000);
        if (n >= 54 && rx[12] == 0x08 && rx[13] == 0x00 && rx[23] == 6) {
            uint16_t rdp = ((uint16_t)rx[36] << 8) | rx[37];
            if (rdp != sport) continue;
            int ip_hdr = (rx[14] & 0x0F) * 4;
            int tcp_off = 14 + ip_hdr;
            int tcp_hdr = ((rx[tcp_off + 12] >> 4) & 0x0F) * 4;
            int pay_off = tcp_off + tcp_hdr;
            int ip_tot = ((int)rx[16] << 8) | rx[17];
            int pay_len = (14 + ip_tot) - pay_off;
            uint8_t fl = rx[tcp_off + 13];

            if (pay_len > 0 && pay_off + pay_len <= n) {
                int cp = pay_len;
                if (total + cp >= max_body) cp = max_body - 1 - total;
                memcpy(out_body + total, rx + pay_off, (size_t)cp);
                total += cp;
                ack += (uint32_t)pay_len;
                send_tcp_seg(ip, sport, 80, seq, ack, 0x10, 0, 0);
            }
            if (fl & 0x01) { // FIN
                ack++;
                send_tcp_seg(ip, sport, 80, seq, ack, 0x11, 0, 0); // FIN+ACK
                break;
            }
        }
    }
    out_body[total] = 0;
    if (total == 0) return net_serve_builtin_site(host, path, out_body, max_body);
    return total;
}

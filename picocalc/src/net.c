/*
 * net.c — Network layer for Satchel/OS (Pico 2W)
 *
 * WiFi + lwIP networking: connect/scan/ping/DNS/NTP/TCP/HTTP.
 * Only compiled when PICO_CYW43_SUPPORTED is defined.
 */

#ifdef PICO_CYW43_SUPPORTED

#include "net.h"
#include "core1.h"

#include "pico/stdlib.h"
#include "pico/cyw43_arch.h"
#include "hardware/watchdog.h"
#include "hardware/uart.h"
#include "pico/error.h"

#include "lwip/tcp.h"
#include "lwip/udp.h"
#include "lwip/dhcp.h"
#include "lwip/dns.h"
#include "lwip/pbuf.h"
#include "lwip/raw.h"
#include "lwip/icmp.h"
#include "lwip/inet_chksum.h"
#include "lwip/ip4_addr.h"
#include "lwip/netif.h"
#include "lwip/timeouts.h"

#include "mbedtls/ctr_drbg.h"
#include "mbedtls/entropy.h"
#include "mbedtls/platform_time.h"
#include "mbedtls/ssl.h"
#include "mbedtls/x509_crt.h"
#include "syscall.h"

#include <string.h>
#include <stdio.h>

/* ============================================================
 * State
 * ============================================================ */
static bool _net_inited = false;
static bool _wifi_connected = false;
static bool _net_diag = false;

#define NET_TRACE(...)                                                                             \
    do {                                                                                           \
        if (_net_diag) printf(__VA_ARGS__);                                                        \
    } while (0)

void net_set_diag(bool enabled) { _net_diag = enabled; }
bool net_diag_enabled(void) { return _net_diag; }

static mbedtls_time_t _net_wall_time(mbedtls_time_t *out) {
    mbedtls_time_t now = (mbedtls_time_t)(sys_now_epoch_ms() / 1000);
    if (out) *out = now;
    return now;
}

mbedtls_ms_time_t mbedtls_ms_time(void) {
    return (mbedtls_ms_time_t)(time_us_64() / 1000);
}

/* NTP state */
static bool     _ntp_valid = false;
static uint64_t _ntp_epoch_sec = 0;       /* UTC epoch at sync moment */
static uint64_t _ntp_sync_us  = 0;        /* time_us_64() at sync */

/* ============================================================
 * Init / poll
 * ============================================================ */
static int _net_init_impl(void) {
    if (_net_inited) return 0;
    if (cyw43_arch_init_with_country(CYW43_COUNTRY_WORLDWIDE)) return -1;
#ifdef CYW43_WL_GPIO_SMPS_PIN
    /* Pico 2 W routes the SMPS mode pin to a CYW43 GPIO. High forces PWM mode,
     * which keeps 3V3 ripple low enough to avoid brownouts during Wi-Fi TX. */
    int smps_rc = cyw43_gpio_set(&cyw43_state, CYW43_WL_GPIO_SMPS_PIN, true);
    NET_TRACE("NETDIAG: smps rc=%d\n", smps_rc);
#endif
    cyw43_arch_enable_sta_mode();
    /* Keep the CYW43 bus awake. The driver sleeps it at the end of every poll,
     * and the first packet TX from outside cyw43_arch_poll() (DHCP DISCOVER)
     * then stalls in the sleep/wake transition until the watchdog resets. */
    cyw43_sleep = 0x7fffffffu;
    _net_inited = true;
    return 0;
}

static void _net_poll_impl(void) {
    if (_net_inited) {
#if defined(PICO_CYW43_ARCH_POLL) && PICO_CYW43_ARCH_POLL
        cyw43_arch_poll();
#endif
        sys_check_timeouts();
    }
}

/* ============================================================
 * WiFi connect / disconnect
 * ============================================================ */
static int _net_get_ifinfo_impl(net_ifinfo_t *info);

/* cyw43_tcpip_link_status() reports association, authentication and DHCP as
 * distinct states, so log them by name to keep the UART trace readable. */
static const char *_net_link_status_name(int status) {
    switch (status) {
    case CYW43_LINK_DOWN:    return "down";
    case CYW43_LINK_JOIN:    return "assoc";
    case CYW43_LINK_NOIP:    return "dhcp";
    case CYW43_LINK_UP:      return "up";
    case CYW43_LINK_FAIL:    return "fail";
    case CYW43_LINK_NONET:   return "no-net";
    case CYW43_LINK_BADAUTH: return "bad-auth";
    default:                 return "unknown";
    }
}

static long _net_elapsed_ms(absolute_time_t start) {
    return (long)(absolute_time_diff_us(start, get_absolute_time()) / 1000);
}

/* Temporary bring-up marker: raw UART bytes trace which call stalls the join
 * loop when the watchdog resets the board. */
static void _net_poll_marked(void) {
    if (_net_diag) uart_putc_raw(uart0, 'a');
    cyw43_arch_poll();
    if (_net_diag) uart_putc_raw(uart0, 'b');
    sys_check_timeouts();
    if (_net_diag) uart_putc_raw(uart0, 'c');
}

static bool _net_is_connected_impl(void) {
    if (!_net_inited) return false;
    return _wifi_connected &&
           (cyw43_tcpip_link_status(&cyw43_state, CYW43_ITF_STA) == CYW43_LINK_UP);
}

/* The SDK's blocking connect helper polls lwIP but never services the 8 s
 * hardware watchdog, so any join/DHCP exchange longer than 8 s resets the
 * board. Drive one join attempt from this loop instead and tick the watchdog
 * on every iteration. CYW43_LINK_UP is only reported once DHCP has bound an
 * address, so a zero return means association, authentication and DHCP all
 * succeeded. */
static int _net_wifi_join_once(const char *ssid, const char *password,
                               uint32_t auth, absolute_time_t deadline,
                               struct netif *nif, bool *dhcp_started,
                               int *final_status) {
    absolute_time_t start = get_absolute_time();
    absolute_time_t retry_at = start;
    int status = 100;  /* not a real CYW43 status, forces the first log line */
    bool dhcp_armed = false;
    absolute_time_t dhcp_due = start;

    /* lwIP calls dhcp_network_changed() from netif_set_link_up(), which runs
     * inside cyw43_arch_poll(). That transmits a DISCOVER while the driver is
     * iterating its packet loop, re-entering the SPI transfer and stalling the
     * bus until the watchdog fires. Keep DHCP off until we are back in our own
     * loop, then start it outside the poll. */
    if (nif) dhcp_stop(nif);
    if (dhcp_started) *dhcp_started = false;

    int rc = cyw43_arch_wifi_connect_async(ssid, password, auth);
    NET_TRACE("NETDIAG: +%ldms join auth=0x%08lx rc=%d\n", _net_elapsed_ms(start),
           (unsigned long)auth, rc);
    if (!rc) {
        for (;;) {
            if (_net_diag) uart_putc_raw(uart0, 'W');
            watchdog_update();
            _net_poll_marked();
            if (_net_diag) uart_putc_raw(uart0, 'S');

            int now = cyw43_tcpip_link_status(&cyw43_state, CYW43_ITF_STA);
            if (_net_diag) uart_putc_raw(uart0, 'T');
            if (now == CYW43_LINK_NONET && time_reached(retry_at)) {
                /* AP not heard yet: re-issue the join, but only every 2 s so
                 * the driver is not restarted on every poll. */
                rc = cyw43_arch_wifi_connect_async(ssid, password, auth);
                NET_TRACE("NETDIAG: +%ldms retry rc=%d\n", _net_elapsed_ms(start), rc);
                if (rc) break;
                retry_at = make_timeout_time_ms(2000);
                now = CYW43_LINK_JOIN;
            }

            if (now != status) {
                NET_TRACE("NETDIAG: +%ldms %s(%d)\n", _net_elapsed_ms(start),
                       _net_link_status_name(now), now);
                status = now;
            }

            if (now == CYW43_LINK_UP) { rc = 0; break; }
            if (now == CYW43_LINK_NOIP && nif && dhcp_started && !*dhcp_started) {
                /* Give the chip a moment to finish the link-up bookkeeping
                 * before the first DISCOVER transmit. */
                if (!dhcp_armed) {
                    dhcp_armed = true;
                    dhcp_due = make_timeout_time_ms(1000);
                    NET_TRACE("NETDIAG: +%ldms link up, DHCP scheduled\n",
                           _net_elapsed_ms(start));
                } else if (time_reached(dhcp_due)) {
                    NET_TRACE("NETDIAG: +%ldms starting DHCP outside poll\n",
                           _net_elapsed_ms(start));
                    int dhcp_rc = dhcp_start(nif);
                    NET_TRACE("NETDIAG: dhcp_start rc=%d\n", dhcp_rc);
                    if (dhcp_rc != ERR_OK) {
                        /* No DHCP client was started. Let the outer failure
                         * path clean up the join instead of waiting for a lease
                         * that cannot arrive. */
                        rc = PICO_ERROR_CONNECT_FAILED;
                        break;
                    }
                    *dhcp_started = true;
                }
            }
            if (now == CYW43_LINK_BADAUTH) { rc = PICO_ERROR_BADAUTH; break; }
            if (now == CYW43_LINK_FAIL) { rc = PICO_ERROR_CONNECT_FAILED; break; }
            if (time_reached(deadline)) { rc = PICO_ERROR_TIMEOUT; break; }
            sleep_ms(20);
        }
    }

    NET_TRACE("NETDIAG: +%ldms result rc=%d status=%s(%d)\n", _net_elapsed_ms(start),
           rc, _net_link_status_name(status), status);
    if (final_status) *final_status = status;
    return rc;
}

static int _net_wifi_connect_impl(const char *ssid, const char *password, int timeout_ms) {
    if (!ssid || !*ssid) return PICO_ERROR_INVALID_ARG;
    if (timeout_ms <= 0) return PICO_ERROR_TIMEOUT;
    if (!_net_inited && _net_init_impl() < 0) return PICO_ERROR_CONNECT_FAILED;
    _wifi_connected = false;

    bool has_password = password && *password;

    /* Default is PM2, which can sleep through the EAPOL exchange. */
    int pm_rc = cyw43_wifi_pm(&cyw43_state, CYW43_NONE_PM);
    NET_TRACE("NETDIAG: ssid_len=%u pw=%s pm_rc=%d timeout=%dms\n",
           (unsigned)strlen(ssid), has_password ? "set" : "none", pm_rc, timeout_ms);

    absolute_time_t start = get_absolute_time();
    absolute_time_t deadline = make_timeout_time_ms((uint32_t)timeout_ms);
    int status = 100;
    int rc;
    struct netif *nif = netif_default;
    bool dhcp_started = false;

    if (!has_password) {
        rc = _net_wifi_join_once(ssid, NULL, CYW43_AUTH_OPEN, deadline,
                                 nif, &dhcp_started, &status);
    } else {
        rc = _net_wifi_join_once(ssid, password, CYW43_AUTH_WPA2_AES_PSK,
                                 deadline, nif, &dhcp_started, &status);
        if (rc == PICO_ERROR_BADAUTH && !time_reached(deadline)) {
            /* The scan only reports "RSN present", so a WPA3-only AP looks
             * like WPA2. The transition bitmask keeps both modes available. */
            NET_TRACE("NETDIAG: bad auth on WPA2, retrying WPA2/WPA3\n");
            cyw43_wifi_leave(&cyw43_state, CYW43_ITF_STA);
            rc = _net_wifi_join_once(ssid, password,
                                     CYW43_AUTH_WPA3_WPA2_AES_PSK, deadline,
                                     nif, &dhcp_started, &status);
        }
    }

    NET_TRACE("NETDIAG: +%ldms done rc=%d status=%s(%d)\n", _net_elapsed_ms(start),
           rc, _net_link_status_name(status), status);

    if (rc == 0) {
        _wifi_connected = true;
        net_ifinfo_t info;
        if (_net_get_ifinfo_impl(&info) == 0) {
            char ip[16], mask[16], gw[16], dns[16];
            net_ip_to_str(info.ip, ip, sizeof ip);
            net_ip_to_str(info.netmask, mask, sizeof mask);
            net_ip_to_str(info.gateway, gw, sizeof gw);
            net_ip_to_str(info.dns, dns, sizeof dns);
            NET_TRACE("NETDIAG: ip=%s mask=%s gw=%s dns=%s\n", ip, mask, gw, dns);
        }
        return 0;
    }

    if (nif) dhcp_stop(nif);
    cyw43_wifi_leave(&cyw43_state, CYW43_ITF_STA);
    return rc;
}

static void _net_wifi_disconnect_impl(void) {
    if (_net_inited) {
        cyw43_wifi_leave(&cyw43_state, CYW43_ITF_STA);
        _wifi_connected = false;
    }
}

/* ============================================================
 * WiFi scan
 * ============================================================ */
typedef struct {
    net_scan_cb_t cb;
    void         *ctx;
} _scan_ctx_t;

/* The driver may retain its callback after a timeout. Keep the callback
 * context alive and detach the caller under the async-context lock. */
static _scan_ctx_t _scan_context;

static int _scan_result_cb(void *env, const cyw43_ev_scan_result_t *result) {
    _scan_ctx_t *sc = (_scan_ctx_t *)env;
    if (result && sc->cb) {
        char ssid_buf[33];
        size_t len = result->ssid_len;
        if (len > 32) len = 32;
        memcpy(ssid_buf, result->ssid, len);
        ssid_buf[len] = '\0';

        int auth = 0;
        if (result->auth_mode & 0x02) auth = 2;  /* WPA */
        if (result->auth_mode & 0x04) auth = 3;  /* WPA2 */

        sc->cb(ssid_buf, result->rssi, auth, sc->ctx);
    }
    return 0;
}

static int _net_wifi_scan_impl(net_scan_cb_t cb, void *ctx) {
    if (!_net_inited && _net_init_impl() < 0) return PICO_ERROR_CONNECT_FAILED;

    cyw43_arch_lwip_begin();
    if (cyw43_wifi_scan_active(&cyw43_state)) {
        cyw43_arch_lwip_end();
        return PICO_ERROR_RESOURCE_IN_USE;
    }
    _scan_context = (_scan_ctx_t){ .cb = cb, .ctx = ctx };
    cyw43_wifi_scan_options_t opts = {0};
    int rc = cyw43_wifi_scan(&cyw43_state, &opts, &_scan_context, _scan_result_cb);
    if (rc != 0) _scan_context = (_scan_ctx_t){0};
    cyw43_arch_lwip_end();
    if (rc != 0) return rc;

    /* Poll until completion, or detach the caller on timeout. */
    absolute_time_t deadline = make_timeout_time_ms(10000);
    bool active;
    do {
        cyw43_arch_lwip_begin();
        active = cyw43_wifi_scan_active(&cyw43_state);
        if (!active || time_reached(deadline)) {
            _scan_context = (_scan_ctx_t){0};
            cyw43_arch_lwip_end();
            break;
        }
        cyw43_arch_lwip_end();
        watchdog_update();
        net_poll();
        sleep_ms(50);
    } while (true);
    return active ? PICO_ERROR_TIMEOUT : 0;
}

/* ============================================================
 * IP info
 * ============================================================ */
static int _net_get_ifinfo_impl(net_ifinfo_t *info) {
    if (!info) return -1;
    struct netif *nif = netif_list;
    if (!nif) return -1;
    info->ip      = ip4_addr_get_u32(netif_ip4_addr(nif));
    info->netmask = ip4_addr_get_u32(netif_ip4_netmask(nif));
    info->gateway = ip4_addr_get_u32(netif_ip4_gw(nif));
    const ip_addr_t *dns_addr = dns_getserver(0);
    info->dns = dns_addr ? ip4_addr_get_u32(ip_2_ip4(dns_addr)) : 0;
    return 0;
}

void net_ip_to_str(uint32_t ip, char *buf, size_t sz) {
    snprintf(buf, sz, "%lu.%lu.%lu.%lu",
             (unsigned long)(ip & 0xFF),
             (unsigned long)((ip >> 8) & 0xFF),
             (unsigned long)((ip >> 16) & 0xFF),
             (unsigned long)((ip >> 24) & 0xFF));
}

/* ============================================================
 * DNS resolution
 * ============================================================ */
typedef struct {
    ip_addr_t addr;
    bool      done;
    bool      ok;
} _dns_ctx_t;

static void _dns_cb(const char *name, const ip_addr_t *ipaddr, void *arg) {
    (void)name;
    _dns_ctx_t *dc = (_dns_ctx_t *)arg;
    if (ipaddr) {
        dc->addr = *ipaddr;
        dc->ok = true;
    }
    dc->done = true;
}

static int _net_dns_resolve_impl(const char *hostname, uint32_t *ip_out,
                                 int timeout_ms) {
    if (!hostname || !ip_out) return -1;

    _dns_ctx_t dc = { .done = false, .ok = false };
    ip_addr_t cached;
    err_t err = dns_gethostbyname(hostname, &cached, _dns_cb, &dc);
    if (err == ERR_OK) {
        *ip_out = ip4_addr_get_u32(ip_2_ip4(&cached));
        return 0;
    }
    if (err != ERR_INPROGRESS) return -1;

    absolute_time_t deadline = make_timeout_time_ms(timeout_ms);
    while (!dc.done) {
        if (absolute_time_diff_us(get_absolute_time(), deadline) < 0) return -2;
        watchdog_update();
        net_poll();
        sleep_ms(10);
    }
    if (!dc.ok) return -1;
    *ip_out = ip4_addr_get_u32(ip_2_ip4(&dc.addr));
    return 0;
}

/* ============================================================
 * Ping (ICMP echo)
 * ============================================================ */
static volatile bool _ping_reply;
static volatile int  _ping_time_ms;
static uint16_t      _ping_seq;

static uint8_t _ping_recv_cb(void *arg, struct raw_pcb *pcb, struct pbuf *p,
                              const ip_addr_t *addr) {
    (void)arg; (void)pcb; (void)addr;
    /* Check ICMP echo reply */
    if (p->tot_len >= 28) { /* IP header(20) + ICMP header(8) */
        uint8_t *data = (uint8_t *)p->payload;
        /* Skip IP header (usually 20 bytes) */
        int ihl = (data[0] & 0x0F) * 4;
        if (p->tot_len >= (uint16_t)(ihl + 8)) {
            uint8_t type = data[ihl];
            if (type == 0) { /* ICMP Echo Reply */
                _ping_reply = true;
            }
        }
    }
    pbuf_free(p);
    return 1;
}

static int _net_ping_impl(uint32_t ip, int count, int timeout_ms) {
    struct raw_pcb *pcb = raw_new(IP_PROTO_ICMP);
    if (!pcb) return -1;

    raw_recv(pcb, _ping_recv_cb, NULL);
    raw_bind(pcb, IP4_ADDR_ANY);

    ip_addr_t dest;
    ip4_addr_set_u32(ip_2_ip4(&dest), ip);
    IP_SET_TYPE(&dest, IPADDR_TYPE_V4);

    int ok_count = 0;
    _ping_seq = 0;

    for (int i = 0; i < count; i++) {
        _ping_reply = false;
        _ping_seq++;

        /* Build ICMP echo request */
        struct pbuf *pb = pbuf_alloc(PBUF_IP, 64, PBUF_RAM);
        if (!pb) continue;

        uint8_t *icmp = (uint8_t *)pb->payload;
        memset(icmp, 0, 64);
        icmp[0] = 8;  /* Echo Request */
        icmp[1] = 0;  /* Code */
        icmp[4] = (uint8_t)(_ping_seq >> 8);
        icmp[5] = (uint8_t)(_ping_seq & 0xFF);

        /* Checksum */
        uint32_t sum = 0;
        for (int j = 0; j < 64; j += 2)
            sum += ((uint32_t)icmp[j] << 8) | icmp[j + 1];
        while (sum >> 16) sum = (sum & 0xFFFF) + (sum >> 16);
        uint16_t cksum = (uint16_t)~sum;
        icmp[2] = (uint8_t)(cksum >> 8);
        icmp[3] = (uint8_t)(cksum & 0xFF);

        raw_sendto(pcb, pb, &dest);
        pbuf_free(pb);

        absolute_time_t start = get_absolute_time();
        absolute_time_t deadline = make_timeout_time_ms(timeout_ms);
        while (!_ping_reply) {
            if (absolute_time_diff_us(get_absolute_time(), deadline) < 0) break;
            watchdog_update();
        net_poll();
            sleep_ms(5);
        }

        if (_ping_reply) {
            int ms = (int)(absolute_time_diff_us(start, get_absolute_time()) / 1000);
            _ping_time_ms = ms;
            ok_count++;
        }

        if (i < count - 1) {
            for (int j = 0; j < 50; j++) {
                watchdog_update();
                net_poll();
                sleep_ms(10);
            }
        }
    }

    raw_remove(pcb);
    return ok_count;
}

/* ============================================================
 * NTP time sync
 * ============================================================ */
#define NTP_PORT        123
#define NTP_PACKET_LEN  48
#define NTP_UNIX_OFFSET 2208988800ULL

#include "core/ntp_reply.h"
#include "pico/rand.h"
static struct udp_pcb *clock_request;
static uint8_t request_token[8];
static absolute_time_t clock_deadline;
static volatile bool reply_ready;

static void _ntp_recv_cb(void *arg,struct udp_pcb *pcb,struct pbuf *p,
                         const ip_addr_t *addr,u16_t port) {
    (void)arg;
    if (!p) return;
    uint8_t d[NTP_PACKET_LEN];
    if (pcb==clock_request && port==NTP_PORT && ip_addr_cmp(addr,&pcb->remote_ip) &&
        pbuf_copy_partial(p,d,sizeof d,0)==sizeof d) {
        uint32_t secs=ntp_reply_seconds(d,sizeof d,request_token);
        if (secs && !reply_ready) {
            _ntp_epoch_sec=secs;
            _ntp_sync_us=time_us_64();
            _ntp_valid=true;
            reply_ready=true;
        }
    }
    pbuf_free(p);
}
bool net_time_busy(void){return clock_request!=NULL;}
void net_time_cancel(void){
    if(clock_request)udp_remove(clock_request);
    clock_request=NULL;
}
static bool start_clock_request(const ip_addr_t *dest,int timeout_ms) {
    if(clock_request || timeout_ms<=0)return false;
    clock_request=udp_new();
    if(!clock_request)return false;
    reply_ready=false;
    clock_deadline=make_timeout_time_ms(timeout_ms);
    if(udp_connect(clock_request,dest,NTP_PORT)!=ERR_OK){net_time_cancel();return false;}
    struct pbuf *pb=pbuf_alloc(PBUF_TRANSPORT,NTP_PACKET_LEN,PBUF_RAM);
    if(!pb){net_time_cancel();return false;}
    uint8_t data[NTP_PACKET_LEN]={0x23};
    uint64_t token=get_rand_64();
    memcpy(request_token,&token,8);
    memcpy(data+40,request_token,8);
    udp_recv(clock_request,_ntp_recv_cb,NULL);
    bool ok=pbuf_take(pb,data,sizeof data)==ERR_OK && udp_send(clock_request,pb)==ERR_OK;
    pbuf_free(pb);
    if(!ok)net_time_cancel();
    return ok;
}
bool net_time_begin(const char *ip){
    ip_addr_t dest;
    return net_is_connected() && ipaddr_aton(ip,&dest) && IP_IS_V4(&dest) &&
           !ip_addr_isany(&dest) && !ip_addr_ismulticast(&dest) && start_clock_request(&dest,5000);
}
int net_time_poll(bool apply){
    if(!clock_request)return -1;
    if(!reply_ready && !time_reached(clock_deadline))return 0;
    bool success=reply_ready;
    net_time_cancel();
    if(success && apply)sys_set_epoch_ms((int64_t)_ntp_epoch_sec*1000+
                                         (int64_t)(time_us_64()-_ntp_sync_us)/1000);
    return success?1:-1;
}
static int _net_ntp_sync_impl(const char *server,int timeout_ms) {
    uint32_t ip;
    if(clock_request || net_dns_resolve(server?server:"pool.ntp.org",&ip,5000)<0)return -1;
    ip_addr_t dest;
    ip4_addr_set_u32(ip_2_ip4(&dest),ip);
    IP_SET_TYPE(&dest,IPADDR_TYPE_V4);
    if(!start_clock_request(&dest,timeout_ms))return -1;
    int result;
    while((result=net_time_poll(false))==0){
        watchdog_update();
        net_poll();
        sleep_ms(10);
    }
    return result==1?0:-1;
}

static bool _net_ntp_valid_impl(void) { return _ntp_valid; }

static void _net_ntp_time_impl(int *hour, int *min, int *sec) {
    if (!_ntp_valid) { *hour = *min = *sec = 0; return; }
    uint64_t now = _ntp_epoch_sec + (time_us_64() - _ntp_sync_us) / 1000000ULL;
    uint32_t tod = (uint32_t)(now % 86400);
    *hour = (int)(tod / 3600);
    *min  = (int)((tod / 60) % 60);
    *sec  = (int)(tod % 60);
}

static void _net_ntp_date_impl(int *year, int *month, int *day) {
    if (!_ntp_valid) { *year = 0; *month = 0; *day = 0; return; }
    uint64_t now = _ntp_epoch_sec + (time_us_64() - _ntp_sync_us) / 1000000ULL;
    /* Simplified date calculation from Unix epoch */
    int days = (int)(now / 86400);
    int y = 1970;
    while (1) {
        int ydays = ((y % 4 == 0 && y % 100 != 0) || y % 400 == 0) ? 366 : 365;
        if (days < ydays) break;
        days -= ydays;
        y++;
    }
    *year = y;
    static const int mdays[] = {31,28,31,30,31,30,31,31,30,31,30,31};
    int leap = ((y % 4 == 0 && y % 100 != 0) || y % 400 == 0) ? 1 : 0;
    int m = 0;
    while (m < 12) {
        int md = mdays[m] + (m == 1 ? leap : 0);
        if (days < md) break;
        days -= md;
        m++;
    }
    *month = m + 1;
    *day = days + 1;
}

/* ============================================================
 * TCP client
 * ============================================================ */
struct net_tcp {
    struct tcp_pcb *pcb;
    volatile bool   connected;
    volatile bool   error;
    volatile bool   closed;
    /* Own one accepted pbuf until drained. lwIP retains refused data
       (ERR_MEM); keep the callback installed to receive FIN and avoid
       the default callback discarding data or closing the PCB. */
    struct pbuf    *pending;
    uint16_t        pending_off;
};

/* Statically allocate a small pool of connections */
#define NET_TCP_POOL 4
static struct net_tcp _tcp_pool[NET_TCP_POOL];

static err_t _tcp_connected_cb(void *arg, struct tcp_pcb *tpcb, err_t err) {
    (void)tpcb;
    net_tcp_t *c = (net_tcp_t *)arg;
    if (err == ERR_OK) c->connected = true;
    else c->error = true;
    return ERR_OK;
}

static err_t _tcp_recv_cb(void *arg, struct tcp_pcb *tpcb, struct pbuf *p, err_t err) {
    net_tcp_t *c = (net_tcp_t *)arg;
    if (!p || err != ERR_OK) {
        c->closed = true;
        if (p) pbuf_free(p);
        return ERR_OK;
    }
    (void)tpcb;
    if (c->pending) {
        /* lwIP retries this pbuf; do not free or acknowledge it here. */
        return ERR_MEM;
    }
    c->pending = p;
    c->pending_off = 0;
    return ERR_OK;
}

/* Copy up to `cap` bytes out of the held segment, acknowledging only what was
   actually handed to the caller. Returns the number of bytes copied. */
static int _tcp_drain(net_tcp_t *conn, void *buf, size_t cap) {
    if (!conn || !conn->pending || !buf || cap == 0) return 0;

    uint16_t offset = conn->pending_off;
    uint16_t total = conn->pending->tot_len;
    if (offset >= total) return 0;

    size_t take = (size_t)(total - offset);
    if (take > cap) take = cap;
    pbuf_copy_partial(conn->pending, buf, (u16_t)take, offset);
    conn->pending_off = (uint16_t)(offset + take);

    /* Each byte is acknowledged once, including the final partial read. */
    if (conn->pcb) tcp_recved(conn->pcb, (u16_t)take);
    if (conn->pending_off >= total) {
        pbuf_free(conn->pending);
        conn->pending = NULL;
        conn->pending_off = 0;
    }
    return (int)take;
}

static void _tcp_err_cb(void *arg, err_t err) {
    (void)err;
    net_tcp_t *c = (net_tcp_t *)arg;
    c->error = true;
    c->pcb = NULL; /* pcb already freed by lwIP on error */
}

static net_tcp_t *_net_tcp_connect_impl(uint32_t ip, uint16_t port,
                                        int timeout_ms) {
    /* Find a free slot */
    net_tcp_t *c = NULL;
    for (int i = 0; i < NET_TCP_POOL; i++) {
        if (!_tcp_pool[i].pcb && !_tcp_pool[i].connected) {
            c = &_tcp_pool[i];
            break;
        }
    }
    if (!c) return NULL;

    memset(c, 0, sizeof(*c));

    struct tcp_pcb *pcb = tcp_new();
    if (!pcb) return NULL;

    c->pcb = pcb;
    tcp_arg(pcb, c);
    tcp_err(pcb, _tcp_err_cb);
    tcp_recv(pcb, _tcp_recv_cb);

    ip_addr_t dest;
    ip4_addr_set_u32(ip_2_ip4(&dest), ip);
    IP_SET_TYPE(&dest, IPADDR_TYPE_V4);

    err_t err = tcp_connect(pcb, &dest, port, _tcp_connected_cb);
    if (err != ERR_OK) {
        tcp_abort(pcb);
        c->pcb = NULL;
        return NULL;
    }

    absolute_time_t deadline = make_timeout_time_ms(timeout_ms);
    while (!c->connected && !c->error) {
        if (absolute_time_diff_us(get_absolute_time(), deadline) < 0) {
            tcp_abort(pcb);
            c->pcb = NULL;
            return NULL;
        }
        watchdog_update();
        net_poll();
        sleep_ms(10);
    }

    if (c->error || !c->connected) {
        if (c->pcb) { tcp_abort(c->pcb); c->pcb = NULL; }
        return NULL;
    }
    return c;
}

static int _net_tcp_send_impl(net_tcp_t *conn, const void *data, size_t len) {
    if (!conn || !conn->pcb || conn->error) return -1;
    err_t err = tcp_write(conn->pcb, data, (u16_t)len, TCP_WRITE_FLAG_COPY);
    if (err != ERR_OK) return -1;
    tcp_output(conn->pcb);
    return (int)len;
}

static int _net_tcp_recv_status(net_tcp_t *conn, void *buf, size_t cap,
                                int timeout_ms) {
    if (!conn || !buf) return -1;

    absolute_time_t deadline = make_timeout_time_ms(timeout_ms);
    for (;;) {
        int n = _tcp_drain(conn, buf, cap);
        if (n > 0) return n;

        /* A close may still have data queued in lwIP; poll once more before
           reporting end of stream. */
        if (conn->closed) {
            watchdog_update();
        net_poll();
            n = _tcp_drain(conn, buf, cap);
            if (n > 0) return n;
            return 0;
        }
        if (conn->error) return -1;
        if (absolute_time_diff_us(get_absolute_time(), deadline) < 0) return -2;
        watchdog_update();
        net_poll();
        sleep_ms(1);
    }
}

static int _net_tcp_recv_impl(net_tcp_t *conn, void *buf, size_t cap,
                              int timeout_ms) {
    if (!conn) return -1;
    int n = _net_tcp_recv_status(conn, buf, cap, timeout_ms);
    return n < 0 ? 0 : n;
}

static void _net_tcp_close_impl(net_tcp_t *conn) {
    if (!conn) return;
    if (conn->pending) {
        pbuf_free(conn->pending);
        conn->pending = NULL;
        conn->pending_off = 0;
    }
    if (conn->pcb) {
        tcp_arg(conn->pcb, NULL);
        tcp_recv(conn->pcb, NULL);
        tcp_err(conn->pcb, NULL);
        tcp_close(conn->pcb);
        conn->pcb = NULL;
    }
    conn->connected = false;
    conn->closed = false;
    conn->error = false;
}

/* ============================================================
 * HTTP GET (simple — no TLS)
 * ============================================================ */
static int _net_http_get_impl(const char *host, uint16_t port, const char *path,
                              char *buf, size_t cap, int timeout_ms) {
    if (!host || !path || !buf || cap == 0) return -1;

    uint32_t ip;
    if (net_dns_resolve(host, &ip, 5000) < 0) return -1;

    net_tcp_t *c = net_tcp_connect(ip, port, timeout_ms);
    if (!c) return -1;

    /* Send HTTP request */
    char req[512];
    int rlen = snprintf(req, sizeof req,
        "GET %s HTTP/1.0\r\nHost: %s\r\nConnection: close\r\n"
        "User-Agent: SatchelOS/1.0\r\n\r\n", path, host);
    /* Reject a request line that did not fit: snprintf returns the length it
       would have written, so a value >= sizeof req means the buffer was
       truncated and sending that many bytes would read past the stack. */
    if (rlen <= 0 || (size_t)rlen >= sizeof req) {
        net_tcp_close(c);
        return -1;
    }
    if (net_tcp_send(c, req, (size_t)rlen) < 0) {
        net_tcp_close(c);
        return -1;
    }

    /* Receive response — accumulate all data */
    int total = 0;
    while (total < (int)cap - 1) {
        char tmp[1024];
        int n = net_tcp_recv(c, tmp, sizeof tmp, timeout_ms);
        if (n <= 0) break;
        int copy = n;
        if (total + copy >= (int)cap) copy = (int)cap - 1 - total;
        memcpy(buf + total, tmp, (size_t)copy);
        total += copy;
    }
    buf[total] = '\0';
    net_tcp_close(c);

    /* Skip HTTP headers — find \r\n\r\n */
    char *body = strstr(buf, "\r\n\r\n");
    if (body) {
        body += 4;
        int blen = total - (int)(body - buf);
        memmove(buf, body, (size_t)blen);
        buf[blen] = '\0';
        return blen;
    }
    return total;
}

static int _https_send(void *ctx, const unsigned char *buf, size_t len) {
    int n = net_tcp_send((net_tcp_t *)ctx, buf, len);
    return n < 0 ? MBEDTLS_ERR_SSL_WANT_WRITE : n;
}

static int _https_recv(void *ctx, unsigned char *buf, size_t len) {
    int n = _net_tcp_recv_status((net_tcp_t *)ctx, buf, len, 200);
    if (n == -2) return MBEDTLS_ERR_SSL_WANT_READ;
    return n;
}

/* HTTP/1.0 responses have a Content-Length body with no transfer encoding, so
   stripping everything up to the blank line is enough. The scan is done on a
   byte stream so binary payloads never need to be NUL-terminated or buffered
   in full. */
#define _HTTPS_TERM "\r\n\r\n"

static int _net_https_fetch_impl(const char *host, uint16_t port, const char *path,
                                 const char *ca_pem, size_t ca_len, char *buf,
                                 size_t cap, net_sink_fn sink, void *sink_ctx,
                                 int timeout_ms) {
    if (!host || !*host || !path || !ca_pem || ca_len == 0 || timeout_ms <= 0)
        return -1;
    if (!sink && (!buf || cap < 2)) return -1;

    uint32_t ip;
    if (net_dns_resolve(host, &ip, 5000) < 0) return -1;
    net_tcp_t *conn = net_tcp_connect(ip, port, timeout_ms);
    if (!conn) return -1;

    static mbedtls_ssl_context ssl;
    static mbedtls_ssl_config conf;
    static mbedtls_x509_crt ca;
    static mbedtls_entropy_context entropy;
    static mbedtls_ctr_drbg_context drbg;
    int result = -1;
    bool ssl_ready = false;
    absolute_time_t deadline = make_timeout_time_ms(timeout_ms);

    mbedtls_ssl_init(&ssl);
    mbedtls_ssl_config_init(&conf);
    mbedtls_x509_crt_init(&ca);
    mbedtls_entropy_init(&entropy);
    mbedtls_ctr_drbg_init(&drbg);

    if (mbedtls_platform_set_time(_net_wall_time) != 0) goto cleanup;
    if (mbedtls_ctr_drbg_seed(&drbg, mbedtls_entropy_func, &entropy,
                              (const unsigned char *)"Satchel/OS HTTPS", sizeof("Satchel/OS HTTPS") - 1) != 0)
        goto cleanup;
    if (mbedtls_x509_crt_parse(&ca, (const unsigned char *)ca_pem, ca_len + 1) != 0)
        goto cleanup;
    if (mbedtls_ssl_config_defaults(&conf, MBEDTLS_SSL_IS_CLIENT,
                                    MBEDTLS_SSL_TRANSPORT_STREAM,
                                    MBEDTLS_SSL_PRESET_DEFAULT) != 0)
        goto cleanup;
    mbedtls_ssl_conf_authmode(&conf, MBEDTLS_SSL_VERIFY_REQUIRED);
    mbedtls_ssl_conf_ca_chain(&conf, &ca, NULL);
    mbedtls_ssl_conf_rng(&conf, mbedtls_ctr_drbg_random, &drbg);
    if (mbedtls_ssl_setup(&ssl, &conf) != 0 ||
        mbedtls_ssl_set_hostname(&ssl, host) != 0)
        goto cleanup;
    mbedtls_ssl_set_bio(&ssl, conn, _https_send, _https_recv, NULL);

    while (true) {
        int rc = mbedtls_ssl_handshake(&ssl);
        if (rc == 0) break;
        if (rc != MBEDTLS_ERR_SSL_WANT_READ &&
            rc != MBEDTLS_ERR_SSL_WANT_WRITE) goto cleanup;
        if (absolute_time_diff_us(get_absolute_time(), deadline) < 0) goto cleanup;
        watchdog_update();
        net_poll();
    }
    if (mbedtls_ssl_get_verify_result(&ssl) != 0) goto cleanup;

    char req[512];
    int req_len = snprintf(req, sizeof req,
        "GET %s HTTP/1.0\r\nHost: %s\r\nConnection: close\r\n"
        "User-Agent: SatchelOS/1.0\r\n\r\n", path, host);
    if (req_len <= 0 || (size_t)req_len >= sizeof req) goto cleanup;

    size_t sent = 0;
    while (sent < (size_t)req_len) {
        int n = mbedtls_ssl_write(&ssl, (const unsigned char *)req + sent,
                                  (size_t)req_len - sent);
        if (n > 0) sent += (size_t)n;
        else if (n == MBEDTLS_ERR_SSL_WANT_READ ||
                 n == MBEDTLS_ERR_SSL_WANT_WRITE) {
            if (absolute_time_diff_us(get_absolute_time(), deadline) < 0)
                goto cleanup;
            watchdog_update();
        net_poll();
        } else goto cleanup;
    }

    uint8_t chunk[512];
    size_t total = 0;
    bool body_started = false;
    size_t matched = 0;
    while (true) {
        int n = mbedtls_ssl_read(&ssl, chunk, sizeof chunk);
        if (n > 0) {
            size_t offset = 0;
            if (!body_started) {
                while (offset < (size_t)n) {
                    uint8_t byte = chunk[offset++];
                    if (byte == (uint8_t)_HTTPS_TERM[matched]) {
                        matched++;
                        if (matched == sizeof _HTTPS_TERM - 1) {
                            body_started = true;
                            break;
                        }
                    } else {
                        matched = (byte == '\r') ? 1u : 0u;
                    }
                }
                if (!body_started) continue;
            }
            size_t remain = (size_t)n - offset;
            if (remain == 0) continue;

            if (sink) {
                if (sink(sink_ctx, chunk + offset, remain) != 0) goto cleanup;
                total += remain;
            } else {
                if (remain >= cap - total) goto cleanup;
                memcpy(buf + total, chunk + offset, remain);
                total += remain;
            }
            continue;
        }
        if (n == MBEDTLS_ERR_SSL_PEER_CLOSE_NOTIFY) break;
        if (n == 0 || n == MBEDTLS_ERR_SSL_CONN_EOF) break;
        if (n == MBEDTLS_ERR_SSL_WANT_READ || n == MBEDTLS_ERR_SSL_WANT_WRITE) {
            if (absolute_time_diff_us(get_absolute_time(), deadline) < 0)
                goto cleanup;
            watchdog_update();
        net_poll();
            continue;
        }
        goto cleanup;
    }
    if (buf) buf[total] = '\0';
    result = (int)total;
    ssl_ready = true;

cleanup:
    if (ssl_ready) (void)mbedtls_ssl_close_notify(&ssl);
    mbedtls_ssl_free(&ssl);
    mbedtls_ssl_config_free(&conf);
    mbedtls_x509_crt_free(&ca);
    mbedtls_ctr_drbg_free(&drbg);
    mbedtls_entropy_free(&entropy);
    net_tcp_close(conn);
    return result;
}

static int _net_https_get_impl(const char *host, uint16_t port, const char *path,
                               const char *ca_pem, size_t ca_len, char *buf,
                               size_t cap, int timeout_ms) {
    return _net_https_fetch_impl(host, port, path, ca_pem, ca_len, buf, cap,
                                 NULL, NULL, timeout_ms);
}

static int _net_https_get_stream_impl(const char *host, uint16_t port, const char *path,
                                      const char *ca_pem, size_t ca_len,
                                      net_sink_fn sink, void *sink_ctx,
                                      int timeout_ms) {
    return _net_https_fetch_impl(host, port, path, ca_pem, ca_len, NULL, 0,
                                 sink, sink_ctx, timeout_ms);
}

/*
 * All public network entry points marshal their work synchronously to Core 1.
 * The worker dispatches to the implementation functions directly, so internal
 * calls made while servicing an RPC do not enqueue another RPC.
 */
typedef enum {
    NET_RPC_INIT,
    NET_RPC_POLL,
    NET_RPC_IS_CONNECTED,
    NET_RPC_WIFI_CONNECT,
    NET_RPC_WIFI_DISCONNECT,
    NET_RPC_WIFI_SCAN,
    NET_RPC_GET_IFINFO,
    NET_RPC_DNS_RESOLVE,
    NET_RPC_PING,
    NET_RPC_NTP_SYNC,
    NET_RPC_NTP_VALID,
    NET_RPC_NTP_TIME,
    NET_RPC_NTP_DATE,
    NET_RPC_TCP_CONNECT,
    NET_RPC_TCP_SEND,
    NET_RPC_TCP_RECV,
    NET_RPC_TCP_CLOSE,
    NET_RPC_HTTP_GET,
    NET_RPC_HTTPS_GET,
    NET_RPC_HTTPS_STREAM
} _net_rpc_op_t;

typedef struct {
    _net_rpc_op_t op;
    const char *s1;
    const char *s2;
    const char *s3;
    void *p1;
    void *p2;
    void *p3;
    const void *const_p1;
    net_scan_cb_t scan_cb;
    net_sink_fn sink;
    uint32_t u32;
    uint16_t u16;
    size_t size1;
    size_t size2;
    int i1;
    int i2;
    int result_int;
    bool result_bool;
    net_tcp_t *result_conn;
} _net_rpc_t;

static void _net_rpc_dispatch(void *context) {
    _net_rpc_t *rpc = (_net_rpc_t *)context;
    switch (rpc->op) {
    case NET_RPC_INIT:
        rpc->result_int = _net_init_impl();
        break;
    case NET_RPC_POLL:
        _net_poll_impl();
        break;
    case NET_RPC_IS_CONNECTED:
        rpc->result_bool = _net_is_connected_impl();
        break;
    case NET_RPC_WIFI_CONNECT:
        rpc->result_int = _net_wifi_connect_impl(rpc->s1, rpc->s2, rpc->i1);
        break;
    case NET_RPC_WIFI_DISCONNECT:
        _net_wifi_disconnect_impl();
        break;
    case NET_RPC_WIFI_SCAN:
        rpc->result_int = _net_wifi_scan_impl(rpc->scan_cb, rpc->p1);
        break;
    case NET_RPC_GET_IFINFO:
        rpc->result_int = _net_get_ifinfo_impl((net_ifinfo_t *)rpc->p1);
        break;
    case NET_RPC_DNS_RESOLVE:
        rpc->result_int = _net_dns_resolve_impl(rpc->s1, (uint32_t *)rpc->p1,
                                                rpc->i1);
        break;
    case NET_RPC_PING:
        rpc->result_int = _net_ping_impl(rpc->u32, rpc->i1, rpc->i2);
        break;
    case NET_RPC_NTP_SYNC:
        rpc->result_int = _net_ntp_sync_impl(rpc->s1, rpc->i1);
        break;
    case NET_RPC_NTP_VALID:
        rpc->result_bool = _net_ntp_valid_impl();
        break;
    case NET_RPC_NTP_TIME:
        _net_ntp_time_impl((int *)rpc->p1, (int *)rpc->p2, (int *)rpc->p3);
        break;
    case NET_RPC_NTP_DATE:
        _net_ntp_date_impl((int *)rpc->p1, (int *)rpc->p2, (int *)rpc->p3);
        break;
    case NET_RPC_TCP_CONNECT:
        rpc->result_conn = _net_tcp_connect_impl(rpc->u32, rpc->u16, rpc->i1);
        break;
    case NET_RPC_TCP_SEND:
        rpc->result_int = _net_tcp_send_impl((net_tcp_t *)rpc->p1,
                                             rpc->const_p1, rpc->size1);
        break;
    case NET_RPC_TCP_RECV:
        rpc->result_int = _net_tcp_recv_impl((net_tcp_t *)rpc->p1, rpc->p2,
                                             rpc->size1, rpc->i1);
        break;
    case NET_RPC_TCP_CLOSE:
        _net_tcp_close_impl((net_tcp_t *)rpc->p1);
        break;
    case NET_RPC_HTTP_GET:
        rpc->result_int = _net_http_get_impl(rpc->s1, rpc->u16, rpc->s2,
                                              (char *)rpc->p1, rpc->size1,
                                              rpc->i1);
        break;
    case NET_RPC_HTTPS_GET:
        rpc->result_int = _net_https_get_impl(rpc->s1, rpc->u16, rpc->s2,
                                               rpc->s3, rpc->size2,
                                               (char *)rpc->p1, rpc->size1,
                                               rpc->i1);
        break;
    case NET_RPC_HTTPS_STREAM:
        rpc->result_int = _net_https_get_stream_impl(rpc->s1, rpc->u16, rpc->s2,
                                                      rpc->s3, rpc->size2,
                                                      rpc->sink, rpc->p1, rpc->i1);
        break;
    }
}

int net_init(void) {
    if (core1_is_worker()) return _net_init_impl();
    _net_rpc_t rpc = { .op = NET_RPC_INIT };
    core1_call(_net_rpc_dispatch, &rpc);
    return rpc.result_int;
}

void net_poll(void) {
    if (core1_is_worker()) {
        _net_poll_impl();
        return;
    }
    _net_rpc_t rpc = { .op = NET_RPC_POLL };
    core1_call(_net_rpc_dispatch, &rpc);
}

bool net_is_connected(void) {
    if (core1_is_worker()) return _net_is_connected_impl();
    _net_rpc_t rpc = { .op = NET_RPC_IS_CONNECTED };
    core1_call(_net_rpc_dispatch, &rpc);
    return rpc.result_bool;
}

int net_wifi_connect(const char *ssid, const char *password, int timeout_ms) {
    if (core1_is_worker())
        return _net_wifi_connect_impl(ssid, password, timeout_ms);
    _net_rpc_t rpc = {
        .op = NET_RPC_WIFI_CONNECT, .s1 = ssid, .s2 = password,
        .i1 = timeout_ms
    };
    core1_call(_net_rpc_dispatch, &rpc);
    return rpc.result_int;
}

void net_wifi_disconnect(void) {
    if (core1_is_worker()) {
        _net_wifi_disconnect_impl();
        return;
    }
    _net_rpc_t rpc = { .op = NET_RPC_WIFI_DISCONNECT };
    core1_call(_net_rpc_dispatch, &rpc);
}

int net_wifi_scan(net_scan_cb_t cb, void *ctx) {
    if (core1_is_worker()) return _net_wifi_scan_impl(cb, ctx);
    _net_rpc_t rpc = { .op = NET_RPC_WIFI_SCAN, .scan_cb = cb, .p1 = ctx };
    core1_call(_net_rpc_dispatch, &rpc);
    return rpc.result_int;
}

int net_get_ifinfo(net_ifinfo_t *info) {
    if (core1_is_worker()) return _net_get_ifinfo_impl(info);
    _net_rpc_t rpc = { .op = NET_RPC_GET_IFINFO, .p1 = info };
    core1_call(_net_rpc_dispatch, &rpc);
    return rpc.result_int;
}

int net_dns_resolve(const char *hostname, uint32_t *ip_out, int timeout_ms) {
    if (core1_is_worker())
        return _net_dns_resolve_impl(hostname, ip_out, timeout_ms);
    _net_rpc_t rpc = {
        .op = NET_RPC_DNS_RESOLVE, .s1 = hostname, .p1 = ip_out,
        .i1 = timeout_ms
    };
    core1_call(_net_rpc_dispatch, &rpc);
    return rpc.result_int;
}

int net_ping(uint32_t ip, int count, int timeout_ms) {
    if (core1_is_worker()) return _net_ping_impl(ip, count, timeout_ms);
    _net_rpc_t rpc = {
        .op = NET_RPC_PING, .u32 = ip, .i1 = count, .i2 = timeout_ms
    };
    core1_call(_net_rpc_dispatch, &rpc);
    return rpc.result_int;
}

int net_ntp_sync(const char *server, int timeout_ms) {
    if (core1_is_worker()) return _net_ntp_sync_impl(server, timeout_ms);
    _net_rpc_t rpc = {
        .op = NET_RPC_NTP_SYNC, .s1 = server, .i1 = timeout_ms
    };
    core1_call(_net_rpc_dispatch, &rpc);
    return rpc.result_int;
}

bool net_ntp_valid(void) {
    if (core1_is_worker()) return _net_ntp_valid_impl();
    _net_rpc_t rpc = { .op = NET_RPC_NTP_VALID };
    core1_call(_net_rpc_dispatch, &rpc);
    return rpc.result_bool;
}

void net_ntp_time(int *hour, int *min, int *sec) {
    if (core1_is_worker()) {
        _net_ntp_time_impl(hour, min, sec);
        return;
    }
    _net_rpc_t rpc = {
        .op = NET_RPC_NTP_TIME, .p1 = hour, .p2 = min, .p3 = sec
    };
    core1_call(_net_rpc_dispatch, &rpc);
}

void net_ntp_date(int *year, int *month, int *day) {
    if (core1_is_worker()) {
        _net_ntp_date_impl(year, month, day);
        return;
    }
    _net_rpc_t rpc = {
        .op = NET_RPC_NTP_DATE, .p1 = year, .p2 = month, .p3 = day
    };
    core1_call(_net_rpc_dispatch, &rpc);
}

net_tcp_t *net_tcp_connect(uint32_t ip, uint16_t port, int timeout_ms) {
    if (core1_is_worker()) return _net_tcp_connect_impl(ip, port, timeout_ms);
    _net_rpc_t rpc = {
        .op = NET_RPC_TCP_CONNECT, .u32 = ip, .u16 = port, .i1 = timeout_ms
    };
    core1_call(_net_rpc_dispatch, &rpc);
    return rpc.result_conn;
}

int net_tcp_send(net_tcp_t *conn, const void *data, size_t len) {
    if (core1_is_worker()) return _net_tcp_send_impl(conn, data, len);
    _net_rpc_t rpc = {
        .op = NET_RPC_TCP_SEND, .p1 = conn, .const_p1 = data, .size1 = len
    };
    core1_call(_net_rpc_dispatch, &rpc);
    return rpc.result_int;
}

int net_tcp_recv(net_tcp_t *conn, void *buf, size_t cap, int timeout_ms) {
    if (core1_is_worker()) return _net_tcp_recv_impl(conn, buf, cap, timeout_ms);
    _net_rpc_t rpc = {
        .op = NET_RPC_TCP_RECV, .p1 = conn, .p2 = buf, .size1 = cap,
        .i1 = timeout_ms
    };
    core1_call(_net_rpc_dispatch, &rpc);
    return rpc.result_int;
}

void net_tcp_close(net_tcp_t *conn) {
    if (core1_is_worker()) {
        _net_tcp_close_impl(conn);
        return;
    }
    _net_rpc_t rpc = { .op = NET_RPC_TCP_CLOSE, .p1 = conn };
    core1_call(_net_rpc_dispatch, &rpc);
}

int net_http_get(const char *host, uint16_t port, const char *path,
                 char *buf, size_t cap, int timeout_ms) {
    if (core1_is_worker())
        return _net_http_get_impl(host, port, path, buf, cap, timeout_ms);
    _net_rpc_t rpc = {
        .op = NET_RPC_HTTP_GET, .s1 = host, .s2 = path, .p1 = buf,
        .u16 = port, .size1 = cap, .i1 = timeout_ms
    };
    core1_call(_net_rpc_dispatch, &rpc);
    return rpc.result_int;
}

int net_https_get(const char *host, uint16_t port, const char *path,
                  const char *ca_pem, size_t ca_len, char *buf, size_t cap,
                  int timeout_ms) {
    if (core1_is_worker())
        return _net_https_get_impl(host, port, path, ca_pem, ca_len, buf, cap,
                                   timeout_ms);
    _net_rpc_t rpc = {
        .op = NET_RPC_HTTPS_GET, .s1 = host, .s2 = path, .s3 = ca_pem,
        .p1 = buf, .u16 = port, .size1 = cap, .size2 = ca_len,
        .i1 = timeout_ms
    };
    core1_call(_net_rpc_dispatch, &rpc);
    return rpc.result_int;
}

int net_https_get_stream(const char *host, uint16_t port, const char *path,
                         const char *ca_pem, size_t ca_len,
                         net_sink_fn sink, void *sink_ctx, int timeout_ms) {
    if (!sink) return -1;
    if (core1_is_worker())
        return _net_https_get_stream_impl(host, port, path, ca_pem, ca_len,
                                          sink, sink_ctx, timeout_ms);
    _net_rpc_t rpc = {
        .op = NET_RPC_HTTPS_STREAM, .s1 = host, .s2 = path, .s3 = ca_pem,
        .p1 = sink_ctx, .sink = sink, .u16 = port, .size2 = ca_len,
        .i1 = timeout_ms
    };
    core1_call(_net_rpc_dispatch, &rpc);
    return rpc.result_int;
}

#endif /* PICO_CYW43_SUPPORTED */

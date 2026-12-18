/*
 * netapps.c — Network utilities and programs for Satchel/OS
 *
 * Only compiled when PICO_CYW43_SUPPORTED is defined (Pico 2W).
 * All commands are prefixed net_app_ and registered in the main dispatch.
 */

#ifdef PICO_CYW43_SUPPORTED

#include "net.h"
#include "syscall.h"
#include "lcd.h"
#include "kbd.h"
#include "credential_vault.h"
#include "core/sha256.h"
#include "core/hb_life.h"
#include "mbedtls/platform_util.h"
#include "hardware/watchdog.h"

#include "pico/stdlib.h"
#include "pico/error.h"
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <ctype.h>

/* Saved WiFi credentials for reconnect */
static char _wifi_ssid[33]  = "";


/* Multi-AP saved-network store. Each entry is "SSID\tPASS\n".
 * Persisted to /WIFI.CFG. Boot-time auto-connect tries each in order. */
#define WIFI_AP_MAX 4
typedef struct {
    char ssid[33];
    char pass[65];
    bool used;
} _wifi_ap_t;
static _wifi_ap_t _wifi_aps[WIFI_AP_MAX];

#define WIFI_CFG_FILE "/WIFI.CFG"

/* Forward — defined in fat.h */
#include "fat.h"

static bool _wifi_ap_save(void) {
    return credential_vault_save(_wifi_aps, sizeof _wifi_aps);
}

static void _wifi_ap_load(void) {
    int rc = credential_vault_load(_wifi_aps, sizeof _wifi_aps);
    if (rc < 0) { sys_print("WiFi vault unavailable or invalid.\n"); return; }
    if (rc == 0) {
        for (int i=0;i<WIFI_AP_MAX;i++) {
            _wifi_aps[i].ssid[32]=0; _wifi_aps[i].pass[64]=0;
        }
        fat_file_t old;
        if (fat_open(WIFI_CFG_FILE,&old)==FAT_OK && fat_unlink(WIFI_CFG_FILE)!=FAT_OK)
            sys_print("Warning: legacy WiFi file could not be removed.\n");
        return;
    }
    fat_file_t f;
    if (fat_open(WIFI_CFG_FILE, &f) != FAT_OK) return;
    char buf[(33 + 65 + 4) * WIFI_AP_MAX + 4] = {0};
    if(f.size >= sizeof buf) { sys_print("Invalid legacy WiFi file.\n"); return; }
    int32_t got = fat_read(&f, buf, sizeof buf - 1);
    if (got <= 0 || (uint32_t)got != f.size) goto cleanup;
    int idx = 0;
    char *line = buf;
    while (line && *line && idx < WIFI_AP_MAX) {
        char *nl = strchr(line, '\n');
        if (nl) *nl = 0;
        char *tab = strchr(line, '\t');
        if (tab) {
            *tab = 0;
            snprintf(_wifi_aps[idx].ssid, sizeof _wifi_aps[idx].ssid, "%.32s", line);
            snprintf(_wifi_aps[idx].pass, sizeof _wifi_aps[idx].pass, "%.64s", tab+1);
            _wifi_aps[idx++].used = true;
        }
        line = nl ? nl+1 : NULL;
    }
    if (idx && _wifi_ap_save()) {
        if (fat_unlink(WIFI_CFG_FILE)==FAT_OK)
            sys_print("WiFi credentials migrated to onboard vault.\n");
        else sys_print("Warning: legacy WiFi file could not be removed.\n");
    } else {
        mbedtls_platform_zeroize(_wifi_aps,sizeof _wifi_aps);
        sys_print("WiFi vault migration failed; legacy file retained.\n");
    }
cleanup:
    mbedtls_platform_zeroize(buf,sizeof buf);
}

static bool _wifi_ap_remember(const char *ssid, const char *pass) {
    if (!ssid || !*ssid) return false;
    /* If already present, move to front (LRU). */
    int found = -1;
    for (int i = 0; i < WIFI_AP_MAX; i++) {
        if (_wifi_aps[i].used && strcmp(_wifi_aps[i].ssid, ssid) == 0) {
            found = i; break;
        }
    }
    _wifi_ap_t entry;
    memset(&entry, 0, sizeof entry);
    snprintf(entry.ssid, sizeof entry.ssid, "%s", ssid);
    snprintf(entry.pass, sizeof entry.pass, "%s", pass ? pass : "");
    entry.used = true;

    if (found > 0) {
        /* Shift down */
        for (int i = found; i > 0; i--) _wifi_aps[i] = _wifi_aps[i-1];
        _wifi_aps[0] = entry;
    } else if (found < 0) {
        /* Push to front, drop oldest */
        for (int i = WIFI_AP_MAX - 1; i > 0; i--) _wifi_aps[i] = _wifi_aps[i-1];
        _wifi_aps[0] = entry;
    } else {
        _wifi_aps[0] = entry;
    }
    mbedtls_platform_zeroize(&entry,sizeof entry);
    return _wifi_ap_save();
}

/* Public: try to connect to any saved AP (returns 0 on success). */
int net_app_wifi_autoconnect(void) {
    static bool loaded = false;
    if (!loaded) { _wifi_ap_load(); loaded = true; }
    bool any = false;
    for (int i=0;i<WIFI_AP_MAX;i++) if (_wifi_aps[i].used) any=true;
    if (!any) return -1;
    if (net_is_connected()) return 0;
    if (net_init() < 0) { sys_print("WiFi: initialization failed.\n"); return -1; }
    bool rejected[WIFI_AP_MAX]={0};
    for (int attempt=0;attempt<3;attempt++) {
        bool tried=false;
        for (int i=0;i<WIFI_AP_MAX;i++) {
            if (!_wifi_aps[i].used || rejected[i]) continue;
            tried=true;
            char msg[96];
            snprintf(msg,sizeof msg,"WiFi: %.32s (attempt %d/3)\n",_wifi_aps[i].ssid,attempt+1);
            sys_print(msg);
            watchdog_update();
            int rc=net_wifi_connect(_wifi_aps[i].ssid,
                                    _wifi_aps[i].pass[0] ? _wifi_aps[i].pass : NULL,30000);
            if (rc==0 && net_is_connected()) {
                snprintf(_wifi_ssid,sizeof _wifi_ssid,"%.32s",_wifi_aps[i].ssid);
                return 0;
            }
            if (rc==PICO_ERROR_BADAUTH) rejected[i]=true;
            snprintf(msg,sizeof msg,"WiFi: %s (rc=%d)\n",
                     rc==PICO_ERROR_BADAUTH?"authentication rejected":
                     rc==PICO_ERROR_TIMEOUT?"association/DHCP timed out":"connection failed",rc);
            sys_print(msg);
            net_wifi_disconnect();
            for(int j=0;j<40;j++){watchdog_update();net_poll();sleep_ms(50);}
        }
        if(!tried) break;
    }
    return -1;
}

/* ============================================================
 * Helper: read a line from keyboard (blocking, with echo)
 * ============================================================ */
#include "net_readline_impl.h"

/* ============================================================
 * wifi — connect, disconnect, scan, status
 * ============================================================ */
static void _scan_print_cb(const char *ssid, int rssi, int auth, void *ctx) {
    (void)ctx;
    const char *astr = "OPEN";
    if (auth == 2) astr = "WPA";
    if (auth == 3) astr = "WPA2";
    char line[64];
    snprintf(line, sizeof line, "  %-24s %4d dBm  %s", ssid, rssi, astr);
    sys_print(line);
    sys_putchar('\n');
}

void net_app_wifi(const char *arg) {
    if (!arg || !*arg) {
        /* Show status */
        if (net_is_connected()) {
            net_ifinfo_t info;
            net_get_ifinfo(&info);
            char ip[16];
            net_ip_to_str(info.ip, ip, sizeof ip);
            char line[80];
            snprintf(line, sizeof line, "Connected to: %s  IP: %s", _wifi_ssid, ip);
            sys_print(line);
            sys_putchar('\n');
        } else {
            sys_print("WiFi: not connected\n");
        }
        sys_print("Usage: wifi connect|reconnect|once|disconnect|scan|status|saved|forget|vault-reset|diag\n");
        sys_print("  Credentials saved in onboard encrypted vault.\n");
        return;
    }

    if (!strcmp(arg, "diag") || !strncmp(arg, "diag ", 5)) {
        const char *rest = arg + 4;
        while (*rest == ' ') rest++;
        if (*rest) {
            if (!strcmp(rest, "on")) net_set_diag(true);
            else if (!strcmp(rest, "off")) net_set_diag(false);
            else {
                sys_print("Usage: wifi diag [on|off]\n");
                return;
            }
        }
        sys_print(net_diag_enabled() ? "WiFi diagnostic trace: on\n"
                                     : "WiFi diagnostic trace: off\n");
        return;
    }

    if (!strcmp(arg, "scan")) {
        sys_print("Scanning WiFi networks...\n");
        if (net_init() < 0) { sys_print("WiFi init failed\n"); return; }
        int rc = net_wifi_scan(_scan_print_cb, NULL);
        if (rc == PICO_ERROR_TIMEOUT) sys_print("WiFi scan timed out; results may be incomplete.\n");
        else if (rc == PICO_ERROR_RESOURCE_IN_USE) sys_print("Previous WiFi scan is still active.\n");
        else if (rc != 0) sys_print("WiFi scan failed.\n");
        return;
    }

    if (!strcmp(arg,"reconnect")) {
        if (net_app_wifi_autoconnect()==0) {
            net_ifinfo_t info;
            char ip[16];
            if(net_get_ifinfo(&info)==0) {
                net_ip_to_str(info.ip,ip,sizeof ip);
                sys_print("WiFi connected. IP: ");sys_print(ip);sys_putchar(10);
            } else sys_print("WiFi connected.\n");
        } else sys_print("WiFi: no saved network reachable.\n");
        return;
    }

    if (!strcmp(arg, "disconnect")) {
        net_wifi_disconnect();
        sys_print("WiFi disconnected\n");
        return;
    }

    if (!strncmp(arg, "forget", 6)) {
        const char *rest = arg + 6;
        while (*rest == ' ') rest++;
        if (!*rest) {
            sys_print("Usage: wifi forget <SSID>\n");
            return;
        }
        bool found = false;
        for (int i = 0; i < WIFI_AP_MAX; i++) {
            if (_wifi_aps[i].used && strcmp(_wifi_aps[i].ssid, rest) == 0) {
                mbedtls_platform_zeroize(&_wifi_aps[i],sizeof _wifi_aps[i]);
                found = true;
            }
        }
        if (found) { sys_print(_wifi_ap_save() ? "Forgotten.\n" : "Vault write failed; forget not persisted.\n"); }
        else sys_print("wifi: SSID not in saved list\n");
        return;
    }

    if (!strcmp(arg, "saved")) {
        bool any = false;
        for (int i = 0; i < WIFI_AP_MAX; i++) {
            if (!_wifi_aps[i].used) continue;
            char line[80];
            snprintf(line, sizeof line, "  %d. %.40s", i + 1, _wifi_aps[i].ssid);
            sys_print(line); sys_putchar('\n');
            any = true;
        }
        if (!any) sys_print("  (no saved networks)\n");
        return;
    }

    if (!strcmp(arg, "status")) {
        if (net_is_connected()) {
            net_ifinfo_t info;
            net_get_ifinfo(&info);
            char ip[16], gw[16], nm[16], dns[16];
            net_ip_to_str(info.ip, ip, sizeof ip);
            net_ip_to_str(info.gateway, gw, sizeof gw);
            net_ip_to_str(info.netmask, nm, sizeof nm);
            net_ip_to_str(info.dns, dns, sizeof dns);
            char line[80];
            snprintf(line, sizeof line, "SSID:    %s", _wifi_ssid);
            sys_print(line); sys_putchar('\n');
            snprintf(line, sizeof line, "IP:      %s", ip);
            sys_print(line); sys_putchar('\n');
            snprintf(line, sizeof line, "Netmask: %s", nm);
            sys_print(line); sys_putchar('\n');
            snprintf(line, sizeof line, "Gateway: %s", gw);
            sys_print(line); sys_putchar('\n');
            snprintf(line, sizeof line, "DNS:     %s", dns);
            sys_print(line); sys_putchar('\n');
        } else {
            sys_print("WiFi: not connected\n");
        }
        return;
    }

    if (!strcmp(arg,"vault-reset")) {
        char confirm[12]={0};
        if (_net_readline("Type ERASE to destroy saved WiFi credentials: ",confirm,sizeof confirm,false)<0 || strcmp(confirm,"ERASE")) return;
        if (credential_vault_reset()) {
            mbedtls_platform_zeroize(_wifi_aps,sizeof _wifi_aps);
            (void)fat_unlink(WIFI_CFG_FILE);
            sys_print("Onboard WiFi vault erased.\n");
        } else sys_print("Vault erase failed.\n");
        return;
    }
    if (!strcmp(arg,"connect") || !strcmp(arg,"once")) {
        bool remember = !strcmp(arg,"connect");
        char ssid[33] = "", pass[65] = "";
        if (_net_readline("SSID: ",ssid,sizeof ssid,false)<0 ||
            _net_readline("Password: ",pass,sizeof pass,true)<0) {
            mbedtls_platform_zeroize(pass,sizeof pass); return;
        }

        sys_print("Connecting to ");
        sys_print(ssid);
        sys_print("...\n");

        if (net_init() < 0) { sys_print("WiFi init failed\n"); mbedtls_platform_zeroize(pass,sizeof pass); return; }
        int rc = net_wifi_connect(ssid, pass[0] ? pass : NULL, 30000);
        if (rc == 0) {
            strncpy(_wifi_ssid, ssid, sizeof _wifi_ssid - 1);
            _wifi_ssid[sizeof _wifi_ssid - 1] = '\0';
            bool saved = remember && _wifi_ap_remember(ssid, pass);
            net_ifinfo_t info;
            net_get_ifinfo(&info);
            char ip[16], gw[16];
            net_ip_to_str(info.ip, ip, sizeof ip);
            net_ip_to_str(info.gateway, gw, sizeof gw);
            sys_print("Connected! IP: ");
            sys_print(ip);
            sys_print("  Gateway: ");
            sys_print(gw);
            sys_putchar('\n');
            sys_print(!remember ? "Credentials not saved.\n" : saved ? "Credentials saved to onboard vault.\n" : "Vault write failed; credentials not persisted.\n");
        } else {
            const char *why = "generic";
            if (rc == PICO_ERROR_BADAUTH)          why = "bad auth";
            else if (rc == PICO_ERROR_CONNECT_FAILED) why = "connect failed";
            else if (rc == PICO_ERROR_TIMEOUT)     why = "timeout";
            char detail[80];
            snprintf(detail, sizeof detail, "Connection failed: %s (SDK rc=%d)\n",
                     why, rc);
            sys_print(detail);
        }
        mbedtls_platform_zeroize(pass,sizeof pass);
        return;
    }

    sys_print("wifi: unknown subcommand\n");
    sys_print("Usage: wifi connect|reconnect|once|disconnect|scan|status|saved|forget|vault-reset|diag\n");
}

/* ============================================================
 * ping — ICMP echo
 * ============================================================ */
void net_app_ping(const char *arg) {
    if (!arg || !*arg) {
        sys_print("Usage: ping <host> [count]\n");
        return;
    }
    if (!net_is_connected()) {
        sys_print("ping: not connected to WiFi\n");
        return;
    }

    char host[128] = "";
    int count = 4;
    const char *sp = strchr(arg, ' ');
    if (sp) {
        size_t hlen = (size_t)(sp - arg);
        if (hlen > 127) hlen = 127;
        memcpy(host, arg, hlen);
        host[hlen] = '\0';
        count = atoi(sp + 1);
        if (count < 1) count = 1;
        if (count > 20) count = 20;
    } else {
        strncpy(host, arg, 127);
        host[127] = '\0';
    }

    sys_print("Resolving ");
    sys_print(host);
    sys_print("...\n");

    uint32_t ip;
    if (net_dns_resolve(host, &ip, 5000) < 0) {
        sys_print("ping: DNS resolution failed\n");
        return;
    }

    char ipstr[16];
    net_ip_to_str(ip, ipstr, sizeof ipstr);
    char line[80];
    snprintf(line, sizeof line, "PING %s (%s): %d packets", host, ipstr, count);
    sys_print(line);
    sys_putchar('\n');

    int ok = net_ping(ip, count, 3000);
    snprintf(line, sizeof line, "%d/%d packets received", ok, count);
    sys_print(line);
    sys_putchar('\n');
}

/* ============================================================
 * ifconfig — show network interface info
 * ============================================================ */
void net_app_ifconfig(const char *arg) {
    (void)arg;
    if (!net_is_connected()) {
        sys_print("wlan0: DOWN\n");
        return;
    }
    net_ifinfo_t info;
    net_get_ifinfo(&info);
    char ip[16], gw[16], nm[16], dns[16];
    net_ip_to_str(info.ip, ip, sizeof ip);
    net_ip_to_str(info.gateway, gw, sizeof gw);
    net_ip_to_str(info.netmask, nm, sizeof nm);
    net_ip_to_str(info.dns, dns, sizeof dns);

    char line[80];
    snprintf(line, sizeof line, "wlan0: UP  SSID: %s", _wifi_ssid);
    sys_print(line); sys_putchar('\n');
    snprintf(line, sizeof line, "  inet %s  netmask %s", ip, nm);
    sys_print(line); sys_putchar('\n');
    snprintf(line, sizeof line, "  gateway %s  dns %s", gw, dns);
    sys_print(line); sys_putchar('\n');
}

/* ============================================================
 * ntp — synchronize time from NTP server
 * ============================================================ */
void net_app_ntp(const char *arg) {
    if (!net_is_connected()) {
        sys_print("ntp: not connected to WiFi\n");
        return;
    }

    const char *server = (arg && *arg) ? arg : "pool.ntp.org";
    sys_print("Syncing time from ");
    sys_print(server);
    sys_print("...\n");

    if (net_ntp_sync(server, 5000) == 0) {
        int h, m, s, yr, mo, dy;
        net_ntp_time(&h, &m, &s);
        net_ntp_date(&yr, &mo, &dy);
        char line[64];
        snprintf(line, sizeof line, "Time: %04d-%02d-%02d %02d:%02d:%02d UTC",
                 yr, mo, dy, h, m, s);
        sys_print(line);
        sys_putchar('\n');

        /* Convert to epoch ms (UTC) using days-from-civil algorithm */
        int y = yr - (mo <= 2);
        int era = (y >= 0 ? y : y - 399) / 400;
        unsigned yoe = (unsigned)(y - era * 400);
        unsigned doy = (153u * (mo + (mo > 2 ? -3 : 9)) + 2) / 5 + dy - 1;
        unsigned doe = yoe * 365u + yoe/4 - yoe/100 + doy;
        int64_t days = (int64_t)era * 146097 + (int64_t)doe - 719468;
        int64_t secs = days * 86400 + (int64_t)h * 3600 + (int64_t)m * 60 + s;
        sys_set_epoch_ms(secs * 1000);
        sys_print("RTC set from NTP.\n");
    } else {
        sys_print("NTP sync failed\n");
    }
}

/* ============================================================
 * dns — resolve a hostname
 * ============================================================ */
void net_app_dns(const char *arg) {
    if (!arg || !*arg) {
        sys_print("Usage: dns <hostname>\n");
        return;
    }
    if (!net_is_connected()) {
        sys_print("dns: not connected to WiFi\n");
        return;
    }

    uint32_t ip;
    if (net_dns_resolve(arg, &ip, 5000) == 0) {
        char ipstr[16];
        net_ip_to_str(ip, ipstr, sizeof ipstr);
        sys_print(arg);
        sys_print(" -> ");
        sys_print(ipstr);
        sys_putchar('\n');
    } else {
        sys_print("dns: resolution failed\n");
    }
}

/* ============================================================
 * fetch — HTTP GET and display body
 * ============================================================ */
typedef struct {
    char host[128];
    char path[256];
    uint16_t port;
    bool tls;
} _http_url_t;

static bool _http_parse_url(const char *url, _http_url_t *out) {
    if (!url || !*url || !out) return false;
    memset(out, 0, sizeof *out);
    out->port = 80;
    out->path[0] = '/';
    out->path[1] = '\0';

    const char *p = url;
    if (strncmp(p, "https://", 8) == 0) {
        out->tls = true;
        out->port = 443;
        p += 8;
    } else if (strncmp(p, "http://", 7) == 0) {
        p += 7;
    } else if (strstr(p, "://")) {
        return false;
    }

    const char *space = strchr(p, ' ');
    const char *path = strchr(p, '/');
    if (space && (!path || space < path)) path = space;
    size_t host_len = path ? (size_t)(path - p) : strlen(p);
    if (host_len == 0 || host_len >= sizeof out->host) return false;
    memcpy(out->host, p, host_len);
    out->host[host_len] = '\0';
    if (path) {
        while (*path == ' ') path++;
        if (*path) {
            strncpy(out->path, path, sizeof out->path - 1);
            out->path[sizeof out->path - 1] = '\0';
        }
    }

    char *colon = strrchr(out->host, ':');
    if (colon) {
        if (strchr(out->host, ']')) return false;
        char *end = NULL;
        unsigned long parsed = strtoul(colon + 1, &end, 10);
        if (end == colon + 1 || *end != '\0' || parsed == 0 || parsed > 65535)
            return false;
        out->port = (uint16_t)parsed;
        *colon = '\0';
    }
    return out->host[0] != '\0' && out->path[0] == '/';
}

#define HTTPS_CA_FILE "/CA.CRT"
#define HTTPS_CA_MAX  4096
static char _https_ca_pem[HTTPS_CA_MAX + 1];

static int _http_get(const _http_url_t *url, char *response, size_t cap,
                     int timeout_ms) {
    if (!url->tls)
        return net_http_get(url->host, url->port, url->path,
                            response, cap, timeout_ms);
    if (!sys_rtc_is_set()) {
        sys_print("HTTPS: set the clock with date or sync time before connecting\n");
        return -1;
    }

    fat_file_t ca_file;
    if (fat_open(HTTPS_CA_FILE, &ca_file) != FAT_OK ||
        ca_file.size == 0 || ca_file.size > HTTPS_CA_MAX) {
        sys_print("HTTPS: install a PEM CA certificate at /CA.CRT\n");
        return -1;
    }
    int32_t ca_len = fat_read(&ca_file, _https_ca_pem, HTTPS_CA_MAX);
    if (ca_len < 0 || (uint32_t)ca_len != ca_file.size) {
        sys_print("HTTPS: could not read /CA.CRT\n");
        return -1;
    }
    _https_ca_pem[ca_len] = '\0';
    int n = net_https_get(url->host, url->port, url->path,
                          _https_ca_pem, (size_t)ca_len, response, cap,
                          timeout_ms);
    if (n < 0) sys_print("HTTPS: TLS connection or certificate validation failed\n");
    return n;
}

void net_app_fetch(const char *arg) {
    if (!arg || !*arg) {
        sys_print("Usage: fetch <url>\n");
        sys_print("  e.g. fetch http://example.com/\n");
        sys_print("  e.g. fetch https://example.com/ (requires /CA.CRT)\n");
        return;
    }
    if (!net_is_connected()) {
        sys_print("fetch: not connected to WiFi\n");
        return;
    }

    _http_url_t url;
    if (!_http_parse_url(arg, &url)) {
        sys_print("fetch: invalid URL; use http:// or https:// host/path\n");
        return;
    }

    char line[160];
    snprintf(line, sizeof line, "GET %.60s:%u%.80s ...", url.host,
             (unsigned)url.port, url.path);
    sys_print(line);
    sys_putchar('\n');

    static char response[8192];
    int n = _http_get(&url, response, sizeof response, 15000);
    if (n < 0) {
        sys_print("fetch: request failed\n");
        return;
    }

    /* Display response body */
    for (int i = 0; i < n; i++) {
        char c = response[i];
        if (c == '\n' || (c >= ' ' && c < 127) || c == '\t')
            sys_putchar(c);
    }
    sys_putchar('\n');

    snprintf(line, sizeof line, "(%d bytes received)", n);
    sys_print(line);
    sys_putchar('\n');
}

/* HB Link uses explicit private IPv4 rooms and no persistent config. */
static bool hb_room(const char *base, _http_url_t *url) {
    unsigned a,b,c,d,port;
    int at=0;
    if (sscanf(base,"%u.%u.%u.%u:%u/h/%n",&a,&b,&c,&d,&port,&at)!=5 ||
        at<=0 || a>255 || b>255 || c>255 || d>255 || !port || port>65535 ||
        !(a==10 || (a==172 && b>=16 && b<=31) || (a==192 && b==168)) ||
        strlen(base+at)!=16) return false;
    for (const char *p=base+at;*p;++p)
        if (!((*p>='0'&&*p<='9')||(*p>='a'&&*p<='f'))) return false;
    /* lwIP accepts octal and other noncanonical spellings. Reject them
     * before forwarding the URL, so the private-address check and connection
     * refer to exactly the same IPv4 address. */
    char prefix[32];
    int n=snprintf(prefix,sizeof prefix,"%u.%u.%u.%u:%u/h/",a,b,c,d,port);
    if (n!=at || n<0 || (size_t)n>=sizeof prefix || memcmp(base,prefix,(size_t)n))
        return false;
    char full[112];
    n=snprintf(full,sizeof full,"http://%s",base);
    return n>0 && (size_t)n<sizeof full && _http_parse_url(full,url);
}
static bool hb_path(const char *path) {
    if (!*path) return false;
    for (const char *p=path;*p;++p) {
        char ch=*p;
        if (!((ch>='a'&&ch<='z')||(ch>='A'&&ch<='Z')||
              (ch>='0'&&ch<='9')||ch=='/'||ch=='%'||ch=='.'||ch=='_'||ch=='-'||ch=='~')) return false;
    }
    return true;
}
static bool hb_peer(const char *peer) {
    return !strcmp(peer,"mac") || !strcmp(peer,"gizmo");
}
static bool hb_filename(const char *name) {
    size_t n=strlen(name);
    if (!n || n>12 || !isalnum((unsigned char)name[0])) return false;
    unsigned stem=0,ext=0;bool dot=false;
    for (const char *p=name;*p;++p) {
        if (*p=='.' && !dot) {dot=true;continue;}
        if (!(isalnum((unsigned char)*p)||*p=='_'||*p=='-')) return false;
        if(dot) ++ext;else ++stem;
    }
    return stem>0 && stem<=8 && ext<=3 && (!dot||ext>0);
}
static int hb_request(const _http_url_t *room,const char *path,char *buf,size_t cap) {
    _http_url_t url=*room;
    int n=snprintf(url.path,sizeof url.path,"%s/%s",room->path,path);
    if(n<0 || (size_t)n>=sizeof url.path)return -1;
    return _http_get(&url,buf,cap,15000);
}
static void hb_digest(const void *buf,size_t len,uint8_t digest[32]) {
    sha256_ctx_t ctx;
    sha256_init(&ctx);sha256_update(&ctx,buf,len);sha256_final(&ctx,digest);
}
#define HB_FILE_MAX 4096
/* HTTP helper buffers headers as well as body before removing headers. */
static uint8_t hb_file_data[HB_FILE_MAX+512];
void net_app_hblink(const char *arg) {
    char base[96],path[97],extra;
    _http_url_t room;
    if (!arg || sscanf(arg,"%95s %96s %c",base,path,&extra)!=2 ||
        !hb_room(base,&room) || !hb_path(path)) {
        sys_print("hblink HOST:PORT/h/ROOM PATH\n"
                  "pico | pico/mac/TEXT | pico/gizmo/TEXT\n"
                  "a/ttt/pico/gizmo | a/nim | a/life | a/tally | a/note/pico\n"
                  "Trusted LAN; non-sensitive text only.\n");return;
    }
    char full[208];
    int n=snprintf(full,sizeof full,"http://%s/%s",base,path);
    if(n>0 && (size_t)n<sizeof full)net_app_fetch(full);
}
/* Only enumerate offers explicitly addressed to this Pico. */
void net_app_hbdir(const char *arg) {
    char base[96], peer[8], extra, path[40], reply[768];
    _http_url_t room;
    if (!arg || sscanf(arg,"%95s %7s %c",base,peer,&extra)!=2 ||
        !hb_room(base,&room) || !hb_peer(peer) || !net_is_connected()) {
        sys_print("hbdir HOST:PORT/h/ROOM mac|gizmo (connect first)\n");
        return;
    }
    snprintf(path,sizeof path,"f/status/%s/pico",peer);
    int got=hb_request(&room,path,reply,sizeof reply);
    if (got<5 || (size_t)got>=sizeof reply || memcmp(reply,"FILE ",5)) {
        sys_print("hbdir: no valid reply. Check WiFi and retry.\n");return;
    }
    for (int i=0;i<got;++i) {
        unsigned char c=(unsigned char)reply[i];
        if (c>=32 && c<127) sys_putchar((char)c);
    }
    sys_putchar('\n');
}
void net_app_hbget(const char *arg) {
    char base[96],peer[8],name[13],expected[65],extra,path[96],local[16];
    unsigned id,size;
    _http_url_t room;
    if(!arg || sscanf(arg,"%95s %7s %u %u %64s %12s %c",base,peer,&id,&size,expected,name,&extra)!=6 ||
       !hb_room(base,&room) || !hb_peer(peer) || !id || !size || size>HB_FILE_MAX ||
       !hb_filename(name) || strlen(expected)!=64 || !net_is_connected()) {
        sys_print("hbget HOST:PORT/h/ROOM FROM ID SIZE SHA256 NEWNAME\n");return;
    }
    uint8_t parsed[32],digest[32];
    if(!sha256_parse_hex(expected,parsed)){sys_print("hbget: invalid digest\n");return;}
    snprintf(local,sizeof local,"/%s",name);
    fat_file_t probe;
    if(fat_open(local,&probe)!=FAT_ERR_NOTFOUND ||
       fat_is_dir(local)==FAT_OK){sys_print("hbget: destination must be a new root file\n");return;}
    snprintf(path,sizeof path,"f/raw/%s/pico/%u",peer,id);
    int got=hb_request(&room,path,(char *)hb_file_data,sizeof hb_file_data);
    if(got<0 || (unsigned)got!=size){sys_print("hbget: size mismatch; no write\n");return;}
    hb_digest(hb_file_data,size,digest);
    if(!sha256_hex_equal(expected,digest)){sys_print("hbget: SHA256 mismatch; no write\n");return;}
    if(fat_create(local,hb_file_data,size)!=FAT_OK){sys_print("hbget: create failed\n");return;}
    /* Verify the newly created file against the explicit expected digest. */
    if(fat_open(local,&probe)!=FAT_OK || probe.size!=size ||
       fat_read(&probe,hb_file_data,size)!=(int32_t)size){
        sys_print("hbget: saved file readback failed; inspect destination\n");return;
    }
    hb_digest(hb_file_data,size,digest);
    if(!sha256_hex_equal(expected,digest)){
        sys_print("hbget: saved file digest mismatch; inspect destination\n");return;
    }
    sys_print("HBGET PASS: saved and verified ");sys_print(local);sys_putchar('\n');
}

void net_app_hbput(const char *arg) {
    char base[96],peer[8],name[13],extra,path[128],local[16],hex[49],expected[65];
    /* The transport buffers headers before removing them. Preserve the same
     * header allowance used by the file-download buffer, off the shell stack. */
    static char reply[256+512];
    static const char digits[]="0123456789abcdef";
    _http_url_t room;
    if(!arg || sscanf(arg,"%95s %7s %12s %c",base,peer,name,&extra)!=3 ||
       !hb_room(base,&room) || !hb_peer(peer) || !hb_filename(name) || !net_is_connected()){
        sys_print("hbput HOST:PORT/h/ROOM TO ROOTFILE\n");return;
    }
    snprintf(local,sizeof local,"/%s",name);
    fat_file_t file;
    if(fat_open(local,&file)!=FAT_OK || !file.size || file.size>HB_FILE_MAX ||
       fat_read(&file,hb_file_data,file.size)!=(int32_t)file.size){
        sys_print("hbput: select an existing root file of 1..4096 bytes\n");return;
    }
    unsigned size=(unsigned)file.size,id=0,ack=0;
    uint8_t digest[32];
    hb_digest(hb_file_data,size,digest);sha256_hex(digest,expected);
    snprintf(path,sizeof path,"f/begin/pico/%s/%s/%u",peer,name,size);
    int got=hb_request(&room,path,reply,sizeof reply);
    if(got<=0 || sscanf(reply,"FILE id %u begin",&id)!=1 || !id){
        sys_print("hbput: offer not accepted; check relay status\n");return;
    }
    for(unsigned off=0;off<size;off+=24){
        unsigned n=size-off;if(n>24)n=24;
        for(unsigned i=0;i<n;++i){
            uint8_t v=hb_file_data[off+i];
            hex[2*i]=digits[v>>4];hex[2*i+1]=digits[v&15];
        }
        hex[2*n]=0;
        snprintf(path,sizeof path,"f/put/pico/%s/%u/%u/%s",peer,id,off,hex);
        got=hb_request(&room,path,reply,sizeof reply);
        if(got<=0 || sscanf(reply,"FILE received %u",&ack)!=1 || ack!=off+n)
            goto failed;
    }
    snprintf(path,sizeof path,"f/seal/pico/%s/%u",peer,id);
    got=hb_request(&room,path,reply,sizeof reply);
    if(got!=77 || memcmp(reply,"FILE SHA256 ",12) ||
       memcmp(reply+12,expected,64) || reply[76]!='\n')goto failed;
    sys_print("HBPUT PASS: sealed SHA256 ");sys_print(expected);sys_putchar('\n');
    return;
failed:
    sys_print("hbput: transfer not verified; inspect/discard explicit offer before retry\n");
}

/* Compute a stripe locally on Satchel/OS, rather than asking the relay. */
void net_app_hblife(const char *arg) {
    static const char hex[]="0123456789abcdef";
    uint8_t in[10],out[8];
    if(!arg){sys_print("hblife HEXROWS (3..10 bytes including two halos)\n");return;}
    size_t n=strlen(arg);
    if(n<6 || n>20 || n%2){sys_print("hblife: invalid length\n");return;}
    for(size_t i=0;i<n/2;++i){
        const char *hi=strchr(hex,tolower((unsigned char)arg[2*i]));
        const char *lo=strchr(hex,tolower((unsigned char)arg[2*i+1]));
        if(!hi||!lo){sys_print("hblife: invalid hex\n");return;}
        in[i]=(uint8_t)(((hi-hex)<<4)|(lo-hex));
    }
    n=hb_life_step(in,n/2,out);
    sys_print("HBLIFE ");
    for(size_t i=0;i<n;++i){
        sys_putchar(hex[out[i]>>4]);sys_putchar(hex[out[i]&15]);
    }
    sys_putchar('\n');
}

/* One explicitly requested Wi-Fi work unit. The relay supplies only
 * packed cells and a bounded token; never a command or executable. */
void net_app_hblifework(const char *arg) {
    _http_url_t room;
    char reply[256],token[9],rows[21],extra,path[80],result[17];
    static const char hex[]="0123456789abcdef";
    uint8_t in[10],out[8];
    if(!arg || !hb_room(arg,&room) || !net_is_connected()){
        sys_print("hblifework HOST:PORT/h/ROOM\n");return;
    }
    int got=hb_request(&room,"l/pico/work",reply,sizeof reply);
    if(got<=0){sys_print("hblifework: no response\n");return;}
    if(!strcmp(reply,"LIFE IDLE\n")){sys_print("LIFE IDLE\n");return;}
    if(sscanf(reply,"LIFE JOB %8s %20s %c",token,rows,&extra)!=2 ||
       strlen(token)!=8){sys_print("hblifework: invalid job\n");return;}
    for(size_t i=0;i<8;++i)if(!strchr(hex,token[i])){
        sys_print("hblifework: invalid token\n");return;
    }
    size_t n=strlen(rows);
    if(n<6 || n>20 || n%2){sys_print("hblifework: invalid rows\n");return;}
    for(size_t i=0;i<n/2;++i){
        const char *hi=strchr(hex,rows[2*i]),*lo=strchr(hex,rows[2*i+1]);
        if(!hi||!lo){sys_print("hblifework: invalid rows\n");return;}
        in[i]=(uint8_t)(((hi-hex)<<4)|(lo-hex));
    }
    n=hb_life_step(in,n/2,out);
    for(size_t i=0;i<n;++i){result[2*i]=hex[out[i]>>4];result[2*i+1]=hex[out[i]&15];}
    result[2*n]=0;
    snprintf(path,sizeof path,"l/pico/done/%s/%s",token,result);
    got=hb_request(&room,path,reply,sizeof reply);
    if(got!=14 || strcmp(reply,"LIFE ACCEPTED\n")){
        sys_print("hblifework: result not acknowledged\n");return;
    }
    sys_print("HBLIFE WIFI PASS\n");
}

/* ============================================================
 * wget — download a URL to a file on the SD card
 * ============================================================ */
void net_app_wget(const char *arg) {
    if (!arg || !*arg) {
        sys_print("Usage: wget <url> <file>\n");
        sys_print("  e.g. wget http://example.com/ /INDEX.HTM\n");
        sys_print("  e.g. wget https://example.com/ /INDEX.HTM (requires /CA.CRT)\n");
        return;
    }
    if (!net_is_connected()) {
        sys_print("wget: not connected to WiFi\n");
        return;
    }

    /* Split into URL and filename */
    char url_part[256] = "", file_part[128] = "";
    const char *sp = NULL;

    /* Find last space — everything after is the filename */
    for (const char *s = arg + strlen(arg) - 1; s > arg; s--) {
        if (*s == ' ') { sp = s; break; }
    }

    if (!sp) {
        sys_print("wget: missing output file\n");
        sys_print("Usage: wget <url> <file>\n");
        return;
    }

    size_t ulen = (size_t)(sp - arg);
    if (ulen > 255) ulen = 255;
    memcpy(url_part, arg, ulen);
    url_part[ulen] = '\0';
    sp++;
    while (*sp == ' ') sp++;
    strncpy(file_part, sp, 127);
    file_part[127] = '\0';

    _http_url_t url;
    if (!_http_parse_url(url_part, &url)) {
        sys_print("wget: invalid URL; use http:// or https:// host/path\n");
        return;
    }

    sys_print("Downloading ");
    sys_print(url.host);
    sys_print(url.path);
    sys_print(" -> ");
    sys_print(file_part);
    sys_putchar('\n');

    static char response[8192];
    int n = _http_get(&url, response, sizeof response, 20000);
    if (n <= 0) {
        sys_print("wget: download failed\n");
        return;
    }

    int rc = sys_fwrite(file_part, response, n);
    if (rc < 0) {
        sys_print("wget: file write failed\n");
        return;
    }

    char line[64];
    snprintf(line, sizeof line, "Saved %d bytes to %s", n, file_part);
    sys_print(line);
    sys_putchar('\n');
}

/* ============================================================
 * weather — fetch weather from wttr.in
 * ============================================================ */
void net_app_weather(const char *arg) {
    if (!net_is_connected()) {
        sys_print("weather: not connected to WiFi\n");
        return;
    }

    char path[128] = "/";
    if (arg && *arg) {
        snprintf(path, sizeof path, "/%s?format=3", arg);
    } else {
        strncpy(path, "/?format=3", sizeof path - 1);
        path[sizeof path - 1] = '\0';
    }

    sys_print("Fetching weather...\n");

    static char response[2048];
    int n = net_http_get("wttr.in", 80, path, response, sizeof response, 10000);
    if (n > 0) {
        for (int i = 0; i < n; i++) {
            char c = response[i];
            if (c == '\n' || (c >= ' ' && c < 127)) sys_putchar(c);
        }
        sys_putchar('\n');
    } else {
        sys_print("weather: request failed\n");
    }
}

/* ============================================================
 * irc — minimal IRC client
 * ============================================================ */
void net_app_irc(const char *arg) {
    if (!net_is_connected()) {
        sys_print("irc: not connected to WiFi\n");
        return;
    }

    char server[64] = "irc.libera.chat";
    uint16_t port = 6667;
    char nick[16] = "satchel";
    char channel[32] = "";

    /* Parse: irc [server [#channel [nick]]] */
    if (arg && *arg) {
        char buf[128];
        strncpy(buf, arg, 127);
        buf[127] = '\0';
        char *tok = strtok(buf, " ");
        if (tok) { strncpy(server, tok, 63); server[63] = '\0'; }
        tok = strtok(NULL, " ");
        if (tok) { strncpy(channel, tok, 31); channel[31] = '\0'; }
        tok = strtok(NULL, " ");
        if (tok) { strncpy(nick, tok, 15); nick[15] = '\0'; }
    }

    sys_print("Connecting to ");
    sys_print(server);
    sys_print("...\n");

    uint32_t ip;
    if (net_dns_resolve(server, &ip, 5000) < 0) {
        sys_print("irc: DNS failed\n");
        return;
    }

    net_tcp_t *conn = net_tcp_connect(ip, port, 10000);
    if (!conn) {
        sys_print("irc: connection failed\n");
        return;
    }

    /* Send NICK and USER. cmd is sized to safely hold a full incoming
       512-byte IRC line plus formatting prefix. */
    char cmd[640];
    snprintf(cmd, sizeof cmd, "NICK %s\r\n", nick);
    net_tcp_send(conn, cmd, strlen(cmd));
    snprintf(cmd, sizeof cmd, "USER %s 0 * :Satchel/OS IRC\r\n", nick);
    net_tcp_send(conn, cmd, strlen(cmd));

    /* Join channel if specified */
    if (channel[0]) {
        sleep_ms(1000);
        net_poll();
        snprintf(cmd, sizeof cmd, "JOIN %s\r\n", channel);
        net_tcp_send(conn, cmd, strlen(cmd));
    }

    sys_print("Connected. Type /quit to exit, /join #channel, /msg nick text\n");

    char line[256];
    int lidx = 0;

    for (;;) {
        /* Check for incoming data */
        char rxbuf[512];
        int n = net_tcp_recv(conn, rxbuf, sizeof rxbuf - 1, 100);
        if (n > 0) {
            rxbuf[n] = '\0';

            /* Handle PING. Sized to safely echo a full 512-byte IRC line. */
            if (!strncmp(rxbuf, "PING ", 5)) {
                char pong[520];
                snprintf(pong, sizeof pong, "PONG %s", rxbuf + 5);
                net_tcp_send(conn, pong, strlen(pong));
            }

            /* Display received lines (strip formatting) */
            for (int i = 0; i < n; i++) {
                char c = rxbuf[i];
                if (c == '\n') { sys_putchar('\n'); }
                else if (c >= ' ' && c < 127) sys_putchar(c);
            }
        }

        /* Check for keyboard input */
        int ch = kbd_getc();
        if (ch < 0) { watchdog_update(); net_poll(); continue; }

        if (ch == '\r' || ch == '\n') {
            sys_putchar('\n');
            line[lidx] = '\0';

            if (!strcmp(line, "/quit")) {
                net_tcp_send(conn, "QUIT :bye\r\n", 11);
                break;
            }
            if (!strncmp(line, "/join ", 6)) {
                snprintf(cmd, sizeof cmd, "JOIN %s\r\n", line + 6);
                net_tcp_send(conn, cmd, strlen(cmd));
                strncpy(channel, line + 6, sizeof channel - 1);
                channel[sizeof channel - 1] = '\0';
            } else if (!strncmp(line, "/msg ", 5)) {
                snprintf(cmd, sizeof cmd, "PRIVMSG %s\r\n", line + 5);
                net_tcp_send(conn, cmd, strlen(cmd));
            } else if (line[0] == '/') {
                /* Raw IRC command */
                snprintf(cmd, sizeof cmd, "%s\r\n", line + 1);
                net_tcp_send(conn, cmd, strlen(cmd));
            } else if (channel[0] && lidx > 0) {
                /* Send to current channel */
                snprintf(cmd, sizeof cmd, "PRIVMSG %s :%s\r\n", channel, line);
                net_tcp_send(conn, cmd, strlen(cmd));
            }
            lidx = 0;
        } else if (ch == 8 || ch == 127) {
            if (lidx > 0) { lidx--; sys_putchar(8); sys_putchar(' '); sys_putchar(8); }
        } else if (ch == 0x03) { /* Ctrl+C */
            net_tcp_send(conn, "QUIT :bye\r\n", 11);
            break;
        } else if (lidx < 255) {
            line[lidx++] = (char)ch;
            sys_putchar((char)ch);
        }
    }

    net_tcp_close(conn);
    sys_print("IRC disconnected\n");
}

/* ============================================================
 * netstat — show connection pool status
 * ============================================================ */
void net_app_netstat(const char *arg) {
    (void)arg;
    sys_print("Network status:\n");
    if (net_is_connected()) {
        net_ifinfo_t info;
        net_get_ifinfo(&info);
        char ip[16];
        net_ip_to_str(info.ip, ip, sizeof ip);
        /* sized to fit IP (15) + max SSID (32) + decoration */
        char line[96];
        snprintf(line, sizeof line, "  wlan0: UP  %s  SSID: %s", ip, _wifi_ssid);
        sys_print(line);
        sys_putchar('\n');
    } else {
        sys_print("  wlan0: DOWN\n");
    }
    if (net_ntp_valid()) {
        int h, m, s;
        net_ntp_time(&h, &m, &s);
        char line[32];
        snprintf(line, sizeof line, "  NTP:   %02d:%02d:%02d UTC", h, m, s);
        sys_print(line);
        sys_putchar('\n');
    } else {
        sys_print("  NTP:   not synced\n");
    }
}

/* ============================================================
 * telnet — minimal telnet client
 * ============================================================ */
void net_app_telnet(const char *arg) {
    if (!arg || !*arg) {
        sys_print("Usage: telnet <host> [port]\n");
        return;
    }
    if (!net_is_connected()) {
        sys_print("telnet: not connected to WiFi\n");
        return;
    }

    char host[128] = "";
    uint16_t port = 23;
    const char *sp = strchr(arg, ' ');
    if (sp) {
        size_t hlen = (size_t)(sp - arg);
        if (hlen > 127) hlen = 127;
        memcpy(host, arg, hlen);
        host[hlen] = '\0';
        port = (uint16_t)atoi(sp + 1);
        if (port == 0) port = 23;
    } else {
        strncpy(host, arg, 127);
        host[127] = '\0';
    }

    sys_print("Connecting to ");
    sys_print(host);
    sys_print("...\n");

    uint32_t ip;
    if (net_dns_resolve(host, &ip, 5000) < 0) {
        sys_print("telnet: DNS failed\n");
        return;
    }

    net_tcp_t *conn = net_tcp_connect(ip, port, 10000);
    if (!conn) {
        sys_print("telnet: connection failed\n");
        return;
    }

    sys_print("Connected. Ctrl+C to disconnect.\n");

    for (;;) {
        /* Receive */
        char rxbuf[512];
        int n = net_tcp_recv(conn, rxbuf, sizeof rxbuf - 1, 100);
        if (n > 0) {
            for (int i = 0; i < n; i++) {
                char c = rxbuf[i];
                /* Skip telnet negotiation bytes (IAC = 0xFF) */
                if ((uint8_t)c == 0xFF) { i += 2; continue; }
                if (c == '\n' || (c >= ' ' && c < 127) || c == '\t' || c == '\r')
                    sys_putchar(c);
            }
        }

        /* Send keyboard input */
        int ch = kbd_getc();
        if (ch < 0) { watchdog_update(); net_poll(); continue; }
        if (ch == 0x03) break; /* Ctrl+C */
        char c = (char)ch;
        if (ch == '\r') {
            net_tcp_send(conn, "\r\n", 2);
            sys_putchar('\n');
        } else {
            net_tcp_send(conn, &c, 1);
            sys_putchar(c);
        }
    }

    net_tcp_close(conn);
    sys_print("\nConnection closed\n");
}

#endif /* PICO_CYW43_SUPPORTED */

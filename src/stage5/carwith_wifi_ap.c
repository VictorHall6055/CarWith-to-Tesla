#define _GNU_SOURCE
#include "carwith_wifi_ap.h"
#include "iccoa_common.h"

#include <arpa/inet.h>
#include <errno.h>
#include <net/if.h>
#include <netinet/in.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <unistd.h>

#define TAG "WIFI_AP"
#define CW_AP_IFACE   "cw0"
#define CW_AP_IP      "192.168.77.1"
#define CW_AP_NETMASK "255.255.255.0"
#define CW_FW_CHAIN   "CARWITH_AP"
#define CW_FWD_CHAIN  "CARWITH_FWD"
#define CW_NAT_CHAIN  "CARWITH_NAT"

struct carwith_wifi_ap {
    carwith_wifi_ap_info_t info;
    pthread_mutex_t        lock;
    volatile bool          enabled;
    volatile bool          share_net;
    bool                   fw_installed;
    bool                   dhcp_running;
    volatile bool          stop_dhcp;
    int                    dhcp_fd;
    pthread_t              dhcp_thread;
};

static bool configure_cw0_ap_network(const char *ssid, const char *psk, uint16_t freq);
static void disable_cw0_ap_network(void);

static int run_sh(const char *cmd) {
    int rc = system(cmd);
    return (rc == 0) ? 0 : -1;
}

static bool read_cmd_line(const char *cmd, char *out, size_t cap) {
    out[0] = '\0';
    FILE *fp = popen(cmd, "r");
    if (!fp) return false;
    bool ok = (fgets(out, (int)cap, fp) != NULL);
    pclose(fp);
    if (ok) {
        size_t n = strlen(out);
        while (n > 0 && (out[n - 1] == '\n' || out[n - 1] == '\r' || out[n - 1] == ' ')) {
            out[--n] = '\0';
        }
    }
    return ok && out[0] != '\0';
}

/* Minimal, zero-dependency DHCPv4 server strictly bound to cw0 (SO_BINDTODEVICE).
 * Deliberately omits Router (opt 3) and DNS (opt 6) so the phone keeps its 5G cellular
 * internet for maps/music while talking directly to 192.168.77.1 over 5GHz Wi-Fi! */
static void *dhcp_worker_fn(void *arg) {
    carwith_wifi_ap_t *ap = (carwith_wifi_ap_t *)arg;
    int fd = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (fd < 0) return NULL;
    int yes = 1;
    (void)setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes));
    (void)setsockopt(fd, SOL_SOCKET, SO_BROADCAST, &yes, sizeof(yes));
    (void)setsockopt(fd, SOL_SOCKET, SO_BINDTODEVICE, ap->info.ifname, (socklen_t)strlen(ap->info.ifname) + 1u);

    struct timeval tv = { .tv_sec = 0, .tv_usec = 300000 };
    (void)setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));

    struct sockaddr_in bind_addr;
    memset(&bind_addr, 0, sizeof(bind_addr));
    bind_addr.sin_family = AF_INET;
    bind_addr.sin_port = htons(67);
    bind_addr.sin_addr.s_addr = htonl(INADDR_ANY);
    if (bind(fd, (struct sockaddr *)&bind_addr, sizeof(bind_addr)) < 0) {
        ICCOA_LOGW(TAG, "DHCPv4 bind(:67 on %s) failed: %s", ap->info.ifname, strerror(errno));
        close(fd);
        return NULL;
    }
    ap->dhcp_fd = fd;
    ICCOA_LOGI(TAG, "Built-in DHCPv4 server listening on %s (%s -> .10..50)", ap->info.ifname, CW_AP_IP);

    uint8_t rx[600];
    uint8_t tx[600];
    struct in_addr srv_ip;
    inet_aton(CW_AP_IP, &srv_ip);
    unsigned wd_ticks = 0u;

    while (!ap->stop_dhcp) {
        struct sockaddr_in src;
        socklen_t slen = sizeof(src);
        ssize_t n = recvfrom(fd, rx, sizeof(rx), 0, (struct sockaddr *)&src, &slen);
        if (n < 240) {
            /* Every ~3s (10 x 300ms timeout), verify cw0 AP did not drop when wlan0 lost upstream Wi-Fi */
            if (++wd_ticks >= 10u) {
                wd_ticks = 0u;
                if (ap->enabled && ap->info.using_dedicated_ap) {
                    bool ap_ok = (run_sh("iw dev " CW_AP_IFACE " info 2>/dev/null | grep -q 'type AP'") == 0) &&
                                 (run_sh("iw dev " CW_AP_IFACE " info 2>/dev/null | grep -q 'ssid '") == 0) &&
                                 (run_sh("ip -4 addr show " CW_AP_IFACE " 2>/dev/null | grep -q '" CW_AP_IP "'") == 0);
                    if (!ap_ok) {
                        char ssid_cp[64], psk_cp[64];
                        uint16_t freq_cp;
                        pthread_mutex_lock(&ap->lock);
                        snprintf(ssid_cp, sizeof(ssid_cp), "%s", ap->info.ssid);
                        snprintf(psk_cp, sizeof(psk_cp), "%s", ap->info.psk);
                        freq_cp = ap->info.freq_mhz ? ap->info.freq_mhz : 5745u;
                        pthread_mutex_unlock(&ap->lock);
                        ICCOA_LOGW(TAG, "AP watchdog detected cw0 drop (wlan0 state change?) -> self-healing '%s'...", ssid_cp);
                        if (configure_cw0_ap_network(ssid_cp, psk_cp, freq_cp)) {
                            ICCOA_LOGI(TAG, "AP watchdog restored '%s' on cw0 (%s)", ssid_cp, CW_AP_IP);
                        }
                    }
                }
            }
            continue;
        }
        if (!ap->enabled) continue;
        if (rx[0] != 1u) continue; /* BOOTREQUEST only */
        if (rx[236] != 99u || rx[237] != 130u || rx[238] != 83u || rx[239] != 99u) continue; /* magic cookie */

        uint8_t msg_type = 0u;
        char vendor_id[48] = {0};
        char host_name[48] = {0};
        for (ssize_t i = 240; i + 2 < n; ) {
            uint8_t opt = rx[i++];
            if (opt == 255u) break;
            if (opt == 0u) continue;
            uint8_t olen = rx[i++];
            if (i + olen > n) break;
            if (opt == 53u && olen >= 1u) {
                msg_type = rx[i];
            } else if (opt == 60u && olen > 0u) {
                size_t cp = (olen < sizeof(vendor_id) - 1u) ? olen : (sizeof(vendor_id) - 1u);
                memcpy(vendor_id, rx + i, cp);
                vendor_id[cp] = '\0';
            } else if (opt == 12u && olen > 0u) {
                size_t cp = (olen < sizeof(host_name) - 1u) ? olen : (sizeof(host_name) - 1u);
                memcpy(host_name, rx + i, cp);
                host_name[cp] = '\0';
            }
            i += olen;
        }
        if (msg_type != 1u && msg_type != 3u) continue; /* DISCOVER or REQUEST */

        /* When ap->share_net is enabled, send Router (opt 3), DNS (opt 6), and MTU 1430 (opt 26)
         * to ALL clients (phones, laptops, tablets) so they share Tesla 4G LTE (eth0.2).
         * When ap->share_net is disabled, omit them so phones keep 5G cellular data. */
        bool send_gateway = ap->share_net;

        /* Deterministic IP from client MAC last byte into 192.168.77.10..50 */
        uint8_t host_oct = (uint8_t)(10u + (rx[33] % 40u));
        uint8_t yiaddr[4] = {192u, 168u, 77u, host_oct};

        memset(tx, 0, sizeof(tx));
        tx[0] = 2u;     /* BOOTREPLY */
        tx[1] = rx[1];  /* htype */
        tx[2] = rx[2];  /* hlen */
        memcpy(tx + 4, rx + 4, 4);    /* xid */
        memcpy(tx + 10, rx + 10, 2);  /* flags */
        memcpy(tx + 16, yiaddr, 4);   /* yiaddr */
        memcpy(tx + 20, &srv_ip, 4);  /* siaddr */
        memcpy(tx + 28, rx + 28, 16); /* chaddr */
        tx[236] = 99u; tx[237] = 130u; tx[238] = 83u; tx[239] = 99u;

        size_t pos = 240u;
        tx[pos++] = 53u; tx[pos++] = 1u; tx[pos++] = (msg_type == 1u) ? 2u : 5u; /* OFFER or ACK */
        tx[pos++] = 54u; tx[pos++] = 4u; memcpy(tx + pos, &srv_ip, 4); pos += 4u; /* Server ID */
        tx[pos++] = 51u; tx[pos++] = 4u; tx[pos++] = 0; tx[pos++] = 0; tx[pos++] = 0x0e; tx[pos++] = 0x10; /* 3600s */
        tx[pos++] = 1u;  tx[pos++] = 4u; tx[pos++] = 255; tx[pos++] = 255; tx[pos++] = 255; tx[pos++] = 0;
        /* Option 3: Router + Option 6: DNS + Option 26: MTU 1430 (only for non-Android clients when share_net=1) */
        if (send_gateway) {
            tx[pos++] = 3u;  tx[pos++] = 4u; memcpy(tx + pos, &srv_ip, 4); pos += 4u;
            tx[pos++] = 6u;  tx[pos++] = 8u;
            tx[pos++] = 223u; tx[pos++] = 5u;   tx[pos++] = 5u;   tx[pos++] = 5u;
            tx[pos++] = 114u; tx[pos++] = 114u; tx[pos++] = 114u; tx[pos++] = 114u;
            /* Option 26: Interface MTU = 1430 (0x0596) matching Tesla eth0.2 LTE MTU to prevent HTTPS/Nav PMTU blackhole! */
            tx[pos++] = 26u; tx[pos++] = 2u; tx[pos++] = 0x05u; tx[pos++] = 0x96u;
        }
        tx[pos++] = 255u;

        struct sockaddr_in dst;
        memset(&dst, 0, sizeof(dst));
        dst.sin_family = AF_INET;
        dst.sin_port = htons(68);
        dst.sin_addr.s_addr = htonl(INADDR_BROADCAST);
        (void)sendto(fd, tx, pos, 0, (struct sockaddr *)&dst, sizeof(dst));
        ICCOA_LOGI(TAG, "DHCPv4 %s -> 192.168.77.%u (mac=%02x:%02x:%02x:%02x:%02x:%02x vendor='%s' host='%s' gw=%d)",
                   (msg_type == 1u) ? "OFFER" : "ACK", (unsigned)host_oct,
                   rx[28], rx[29], rx[30], rx[31], rx[32], rx[33],
                   vendor_id, host_name, send_gateway ? 1 : 0);
    }

    close(fd);
    ap->dhcp_fd = -1;
    return NULL;
}

static void install_firewall_chain(carwith_wifi_ap_t *ap) {
    char cmd[2048];
    snprintf(cmd, sizeof(cmd),
             "iptables -N " CW_FW_CHAIN " 2>/dev/null || iptables -F " CW_FW_CHAIN "; "
             "iptables -A " CW_FW_CHAIN " -p udp --dport 67:68 -j ACCEPT; "
             "iptables -A " CW_FW_CHAIN " -s 192.168.77.0/24 -j ACCEPT; "
             "iptables -A " CW_FW_CHAIN " -p tcp -m multiport --dports 57209,57219,57229,57239,57249,57259,7236,4321,15550 -j ACCEPT; "
             "iptables -A " CW_FW_CHAIN " -p udp --dport 15550:15551 -j ACCEPT; "
             "iptables -C INPUT -i %s -j " CW_FW_CHAIN " 2>/dev/null || iptables -I INPUT 1 -i %s -j " CW_FW_CHAIN "; "
             /* Dedicated reversible FORWARD & NAT chains for TeslaCW-5G internet sharing (strictly blocks 192.168.90.0/24 vehicle bus!) */
             "iptables -N " CW_FWD_CHAIN " 2>/dev/null || iptables -F " CW_FWD_CHAIN "; "
             "iptables -A " CW_FWD_CHAIN " -d 192.168.90.0/24 -j DROP; "
             "iptables -A " CW_FWD_CHAIN " -s 192.168.90.0/24 -j DROP; "
             "iptables -A " CW_FWD_CHAIN " -i %s -o eth0.2 -s 192.168.77.0/24 -j ACCEPT; "
             "iptables -A " CW_FWD_CHAIN " -i %s -o wlan0 -s 192.168.77.0/24 -j ACCEPT; "
             "iptables -A " CW_FWD_CHAIN " -o %s -m conntrack --ctstate ESTABLISHED,RELATED -j ACCEPT; "
             "iptables -C FORWARD -j " CW_FWD_CHAIN " 2>/dev/null || iptables -I FORWARD 1 -j " CW_FWD_CHAIN "; "
             "iptables -t nat -N " CW_NAT_CHAIN " 2>/dev/null || iptables -t nat -F " CW_NAT_CHAIN "; "
             "iptables -t nat -A " CW_NAT_CHAIN " -s 192.168.77.0/24 -o eth0.2 -j MASQUERADE; "
             "iptables -t nat -A " CW_NAT_CHAIN " -s 192.168.77.0/24 -o wlan0 -j MASQUERADE; "
             "iptables -t nat -C POSTROUTING -j " CW_NAT_CHAIN " 2>/dev/null || iptables -t nat -I POSTROUTING 1 -j " CW_NAT_CHAIN,
             ap->info.ifname, ap->info.ifname,
             ap->info.ifname, ap->info.ifname, ap->info.ifname);
    if (run_sh(cmd) == 0) {
        ap->fw_installed = true;
        FILE *sf = fopen("/tmp/carwith-0.1.0/state", "a");
        if (sf) {
            fprintf(sf, "FW_RULE|filter|INPUT|-i %s -j " CW_FW_CHAIN "\n", ap->info.ifname);
            fprintf(sf, "FW_CHAIN|filter|" CW_FW_CHAIN "\n");
            fprintf(sf, "FW_RULE|filter|FORWARD|-j " CW_FWD_CHAIN "\n");
            fprintf(sf, "FW_CHAIN|filter|" CW_FWD_CHAIN "\n");
            fprintf(sf, "FW_RULE|nat|POSTROUTING|-j " CW_NAT_CHAIN "\n");
            fprintf(sf, "FW_CHAIN|nat|" CW_NAT_CHAIN "\n");
            fclose(sf);
        }
        ICCOA_LOGI(TAG, "Dedicated iptables chains " CW_FW_CHAIN "/" CW_FWD_CHAIN "/" CW_NAT_CHAIN " installed on %s", ap->info.ifname);
    }
}

static void remove_firewall_chain(carwith_wifi_ap_t *ap) {
    if (!ap || !ap->fw_installed) return;
    char cmd[512];
    snprintf(cmd, sizeof(cmd),
             "iptables -D INPUT -i %s -j " CW_FW_CHAIN " 2>/dev/null || true; "
             "iptables -F " CW_FW_CHAIN " 2>/dev/null || true; "
             "iptables -X " CW_FW_CHAIN " 2>/dev/null || true; "
             "iptables -D FORWARD -j " CW_FWD_CHAIN " 2>/dev/null || true; "
             "iptables -F " CW_FWD_CHAIN " 2>/dev/null || true; "
             "iptables -X " CW_FWD_CHAIN " 2>/dev/null || true; "
             "iptables -t nat -D POSTROUTING -j " CW_NAT_CHAIN " 2>/dev/null || true; "
             "iptables -t nat -F " CW_NAT_CHAIN " 2>/dev/null || true; "
             "iptables -t nat -X " CW_NAT_CHAIN " 2>/dev/null || true",
             ap->info.ifname);
    (void)run_sh(cmd);
    ap->fw_installed = false;
}

static void disable_cw0_ap_network(void) {
    (void)run_sh(
        "for p in $(gdbus call --system --dest fi.w1.wpa_supplicant1 --object-path /fi/w1/wpa_supplicant1 "
        "--method org.freedesktop.DBus.Properties.Get fi.w1.wpa_supplicant1 Interfaces 2>/dev/null | "
        "grep -o '/fi/w1/wpa_supplicant1/Interfaces/[0-9]*'); do "
        "n=$(gdbus call --system --dest fi.w1.wpa_supplicant1 --object-path \"$p\" "
        "--method org.freedesktop.DBus.Properties.Get fi.w1.wpa_supplicant1.Interface Ifname 2>/dev/null); "
        "case \"$n\" in *cw0*) gdbus call --system --dest fi.w1.wpa_supplicant1 --object-path \"$p\" "
        "--method fi.w1.wpa_supplicant1.Interface.RemoveAllNetworks >/dev/null 2>&1 || true; break;; esac; done");
}

static bool configure_cw0_ap_network(const char *ssid, const char *psk, uint16_t freq) {
    char phy[32] = {0};
    if (!read_cmd_line("iw dev | awk '/^phy#/ { gsub(\"#\",\"\"); p=$1 } /Interface wlan0/ { print p; exit }'", phy, sizeof(phy))) {
        if (!read_cmd_line("iw dev | awk '/^phy#/ { gsub(\"#\",\"\"); print $1; exit }'", phy, sizeof(phy))) {
            return false;
        }
    }
    char cmd[1024];
    /* Reuse cw0 if already created on this boot to avoid bcmdhd del_iface quirk */
    if (run_sh("ip link show " CW_AP_IFACE " >/dev/null 2>&1") != 0) {
        snprintf(cmd, sizeof(cmd), "iw phy %s interface add " CW_AP_IFACE " type __ap 2>/dev/null", phy);
        if (run_sh(cmd) != 0) {
            ICCOA_LOGW(TAG, "iw phy %s interface add cw0 failed (bcmdhd slot busy)", phy);
            return false;
        }
    } else if (run_sh("iw dev " CW_AP_IFACE " info 2>/dev/null | grep -q 'type AP'") != 0) {
        /* If wpa_supplicant restarted and reset cw0 to managed, switch it back to __ap */
        (void)run_sh("ip link set " CW_AP_IFACE " down 2>/dev/null || true");
        (void)run_sh("iw dev " CW_AP_IFACE " set type __ap 2>/dev/null || true");
    }
    (void)run_sh("ip addr replace " CW_AP_IP "/24 dev " CW_AP_IFACE " 2>/dev/null || true");
    (void)run_sh("ip link set dev " CW_AP_IFACE " mtu 1430 2>/dev/null || true");
    (void)run_sh("ip link set " CW_AP_IFACE " up 2>/dev/null || true");
    usleep(600000);

    /* Configure 5GHz WPA2-PSK AP via factory wpa_supplicant D-Bus (zero AppArmor changes!) */
    char if_path[128] = {0};
    if (!read_cmd_line(
            "for p in $(gdbus call --system --dest fi.w1.wpa_supplicant1 --object-path /fi/w1/wpa_supplicant1 "
            "--method org.freedesktop.DBus.Properties.Get fi.w1.wpa_supplicant1 Interfaces 2>/dev/null | "
            "grep -o '/fi/w1/wpa_supplicant1/Interfaces/[0-9]*'); do "
            "n=$(gdbus call --system --dest fi.w1.wpa_supplicant1 --object-path \"$p\" "
            "--method org.freedesktop.DBus.Properties.Get fi.w1.wpa_supplicant1.Interface Ifname 2>/dev/null); "
            "case \"$n\" in *cw0*) echo \"$p\"; break;; esac; done",
            if_path, sizeof(if_path))) {
        (void)run_sh(
            "gdbus call --system --dest fi.w1.wpa_supplicant1 --object-path /fi/w1/wpa_supplicant1 "
            "--method fi.w1.wpa_supplicant1.CreateInterface \"{'Ifname': <'cw0'>, 'Driver': <'nl80211'>}\" >/dev/null 2>&1 || true");
        usleep(400000);
        (void)read_cmd_line(
            "for p in $(gdbus call --system --dest fi.w1.wpa_supplicant1 --object-path /fi/w1/wpa_supplicant1 "
            "--method org.freedesktop.DBus.Properties.Get fi.w1.wpa_supplicant1 Interfaces 2>/dev/null | "
            "grep -o '/fi/w1/wpa_supplicant1/Interfaces/[0-9]*'); do "
            "n=$(gdbus call --system --dest fi.w1.wpa_supplicant1 --object-path \"$p\" "
            "--method org.freedesktop.DBus.Properties.Get fi.w1.wpa_supplicant1.Interface Ifname 2>/dev/null); "
            "case \"$n\" in *cw0*) echo \"$p\"; break;; esac; done",
            if_path, sizeof(if_path));
    }
    if (!if_path[0]) {
        ICCOA_LOGW(TAG, "Factory wpa_supplicant did not expose cw0 on D-Bus");
        return false;
    }

    char net_path[160] = {0};
    snprintf(cmd, sizeof(cmd),
             "gdbus call --system --dest fi.w1.wpa_supplicant1 --object-path %s "
             "--method fi.w1.wpa_supplicant1.Interface.RemoveAllNetworks >/dev/null 2>&1 || true; "
             "gdbus call --system --dest fi.w1.wpa_supplicant1 --object-path %s "
             "--method fi.w1.wpa_supplicant1.Interface.AddNetwork "
             "\"{'ssid': <'%s'>, 'psk': <'%s'>, 'mode': <uint32 2>, 'frequency': <uint32 %u>, "
             "'key_mgmt': <'WPA-PSK'>, 'proto': <'RSN'>, 'pairwise': <'CCMP'>}\" 2>/dev/null | "
             "grep -o '/fi/w1/wpa_supplicant1/Interfaces/[0-9]*/Networks/[0-9]*'",
             if_path, if_path, ssid, psk, (unsigned)freq);
    if (!read_cmd_line(cmd, net_path, sizeof(net_path))) {
        ICCOA_LOGW(TAG, "wpa_supplicant AddNetwork(mode=2 freq=%u) failed on %s", (unsigned)freq, if_path);
        return false;
    }

    snprintf(cmd, sizeof(cmd),
             "gdbus call --system --dest fi.w1.wpa_supplicant1 --object-path %s "
             "--method fi.w1.wpa_supplicant1.Interface.SelectNetwork \"objectpath '%s'\" >/dev/null 2>&1",
             if_path, net_path);
    return (run_sh(cmd) == 0);
}

static bool try_setup_dedicated_cw0(carwith_wifi_ap_t *ap, const char *ssid, const char *psk, uint16_t freq) {
    if (!configure_cw0_ap_network(ssid, psk, freq)) {
        return false;
    }

    snprintf(ap->info.ifname, sizeof(ap->info.ifname), "%s", CW_AP_IFACE);
    snprintf(ap->info.ssid, sizeof(ap->info.ssid), "%s", ssid);
    snprintf(ap->info.psk, sizeof(ap->info.psk), "%s", psk);
    snprintf(ap->info.ip, sizeof(ap->info.ip), "%s", CW_AP_IP);
    ap->info.freq_mhz = freq;
    ap->info.using_dedicated_ap = true;
    ap->enabled = true;
    (void)read_cmd_line("cat /sys/class/net/cw0/address 2>/dev/null", ap->info.bssid, sizeof(ap->info.bssid));

    install_firewall_chain(ap);
    ap->stop_dhcp = false;
    if (pthread_create(&ap->dhcp_thread, NULL, dhcp_worker_fn, ap) == 0) {
        ap->dhcp_running = true;
    }
    ICCOA_LOGI(TAG, "5GHz Concurrent SoftAP ready: if=%s ssid='%s' ip=%s freq=%u bssid=%s",
               ap->info.ifname, ap->info.ssid, ap->info.ip, (unsigned)ap->info.freq_mhz, ap->info.bssid);
    return true;
}

carwith_wifi_ap_t *carwith_wifi_ap_start(const char *ssid, const char *psk, uint16_t freq_mhz) {
    carwith_wifi_ap_t *ap = (carwith_wifi_ap_t *)calloc(1, sizeof(*ap));
    if (!ap) return NULL;
    pthread_mutex_init(&ap->lock, NULL);
    ap->dhcp_fd = -1;
    ap->enabled = true;
    ap->share_net = true;
    const char *use_ssid = (ssid && ssid[0]) ? ssid : "TeslaCW-5G";
    const char *use_psk  = (psk && strlen(psk) >= 8u) ? psk : "246813579";
    uint16_t use_freq    = freq_mhz ? freq_mhz : 5745u;

    if (try_setup_dedicated_cw0(ap, use_ssid, use_psk, use_freq)) {
        return ap;
    }

    /* Fallback: advertise existing wlan0 IP & open CARWITH_AP chain on wlan0 */
    snprintf(ap->info.ifname, sizeof(ap->info.ifname), "wlan0");
    snprintf(ap->info.ssid, sizeof(ap->info.ssid), "%s", use_ssid);
    snprintf(ap->info.psk, sizeof(ap->info.psk), "%s", use_psk);
    (void)read_cmd_line("ip -4 addr show wlan0 | awk '/inet / { split($2,a,\"/\"); print a[1]; exit }'",
                        ap->info.ip, sizeof(ap->info.ip));
    (void)read_cmd_line("cat /sys/class/net/wlan0/address 2>/dev/null", ap->info.bssid, sizeof(ap->info.bssid));
    ap->info.freq_mhz = use_freq;
    ap->info.using_dedicated_ap = false;
    if (ap->info.ip[0]) {
        install_firewall_chain(ap);
        ICCOA_LOGI(TAG, "Wireless fallback active on wlan0 ip=%s (connect phone & car to same 5GHz Wi-Fi)",
                   ap->info.ip);
    }
    return ap;
}

static void apply_share_net_chains(const char *ifname, bool share_net) {
    char cmd[1024];
    if (share_net) {
        snprintf(cmd, sizeof(cmd),
                 "iptables -N " CW_FWD_CHAIN " 2>/dev/null || iptables -F " CW_FWD_CHAIN "; "
                 "iptables -A " CW_FWD_CHAIN " -d 192.168.90.0/24 -j DROP; "
                 "iptables -A " CW_FWD_CHAIN " -s 192.168.90.0/24 -j DROP; "
                 "iptables -A " CW_FWD_CHAIN " -i %s -o eth0.2 -s 192.168.77.0/24 -j ACCEPT; "
                 "iptables -A " CW_FWD_CHAIN " -i %s -o wlan0 -s 192.168.77.0/24 -j ACCEPT; "
                 "iptables -A " CW_FWD_CHAIN " -o %s -m conntrack --ctstate ESTABLISHED,RELATED -j ACCEPT; "
                 "iptables -C FORWARD -j " CW_FWD_CHAIN " 2>/dev/null || iptables -I FORWARD 1 -j " CW_FWD_CHAIN "; "
                 "iptables -t nat -N " CW_NAT_CHAIN " 2>/dev/null || iptables -t nat -F " CW_NAT_CHAIN "; "
                 "iptables -t nat -A " CW_NAT_CHAIN " -s 192.168.77.0/24 -o eth0.2 -j MASQUERADE; "
                 "iptables -t nat -A " CW_NAT_CHAIN " -s 192.168.77.0/24 -o wlan0 -j MASQUERADE; "
                 "iptables -t nat -C POSTROUTING -j " CW_NAT_CHAIN " 2>/dev/null || iptables -t nat -I POSTROUTING 1 -j " CW_NAT_CHAIN,
                 ifname, ifname, ifname);
    } else {
        snprintf(cmd, sizeof(cmd),
                 "iptables -D FORWARD -j " CW_FWD_CHAIN " 2>/dev/null || true; "
                 "iptables -F " CW_FWD_CHAIN " 2>/dev/null || true; "
                 "iptables -X " CW_FWD_CHAIN " 2>/dev/null || true; "
                 "iptables -t nat -D POSTROUTING -j " CW_NAT_CHAIN " 2>/dev/null || true; "
                 "iptables -t nat -F " CW_NAT_CHAIN " 2>/dev/null || true; "
                 "iptables -t nat -X " CW_NAT_CHAIN " 2>/dev/null || true");
    }
    (void)run_sh(cmd);
}

bool carwith_wifi_ap_reconfigure(carwith_wifi_ap_t *ap, bool enabled, const char *psk, bool share_net) {
    if (!ap) return false;
    char ssid_cp[64], psk_cp[64], if_cp[32];
    uint16_t freq_cp;
    pthread_mutex_lock(&ap->lock);
    if (psk && strlen(psk) >= 8u && strlen(psk) < sizeof(ap->info.psk)) {
        snprintf(ap->info.psk, sizeof(ap->info.psk), "%s", psk);
    }
    snprintf(ssid_cp, sizeof(ssid_cp), "%s", ap->info.ssid);
    snprintf(psk_cp, sizeof(psk_cp), "%s", ap->info.psk);
    snprintf(if_cp, sizeof(if_cp), "%s", ap->info.ifname);
    freq_cp = ap->info.freq_mhz ? ap->info.freq_mhz : 5745u;
    ap->enabled = enabled;
    ap->share_net = share_net;
    pthread_mutex_unlock(&ap->lock);

    if (!ap->info.using_dedicated_ap) return true;
    apply_share_net_chains(if_cp, enabled && share_net);
    if (!enabled) {
        disable_cw0_ap_network();
        ICCOA_LOGI(TAG, "Hotspot '%s' turned OFF by user setting", ssid_cp);
        return true;
    }
    bool ok = configure_cw0_ap_network(ssid_cp, psk_cp, freq_cp);
    ICCOA_LOGI(TAG, "Hotspot '%s' reconfigured ON (ok=%d share_net=%d)", ssid_cp, ok ? 1 : 0, share_net ? 1 : 0);
    return ok;
}

bool carwith_wifi_ap_get_info(const carwith_wifi_ap_t *ap, carwith_wifi_ap_info_t *out) {
    if (!ap || !out) return false;
    *out = ap->info;
    return ap->info.ip[0] != '\0';
}

void carwith_wifi_ap_stop(carwith_wifi_ap_t *ap) {
    if (!ap) return;
    ap->enabled = false;
    if (ap->dhcp_running) {
        ap->stop_dhcp = true;
        (void)pthread_join(ap->dhcp_thread, NULL);
        ap->dhcp_running = false;
    }
    remove_firewall_chain(ap);
    if (ap->info.using_dedicated_ap) {
        disable_cw0_ap_network();
    }
    pthread_mutex_destroy(&ap->lock);
    free(ap);
}
